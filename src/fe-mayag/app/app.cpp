// app.cpp: the program: start, update, and what each window shows

#include "app.hpp"

#include "tray.h"

namespace nx::gui {

Windows& w() { static Windows x; return x; }

std::string take(const char* s) { return s ? s : ""; }

std::vector<std::string> split_lines(const char* s) {
    std::vector<std::string> out;
    std::string_view r = s ? s : "";
    while (!r.empty()) {
        const auto nl = r.find('\n');
        if (nl != 0) out.emplace_back(r.substr(0, nl));
        if (nl == std::string_view::npos) break;
        r.remove_prefix(nl + 1);
    }
    return out;
}

std::string join_lines(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& l : v) if (!l.empty()) s += (s.empty() ? "" : "\n") + l;
    return s;
}

Look look() {
    const State& s = state();
    Look L = Look::of(s.theme, s.dark);
    L.prefs = s.prefs;
    L.text_size = s.prefs.text_size;
    if (s.prefs.ui_size > 0) L.ui_size = s.prefs.ui_size;
    const auto& trying = color_preview();
    for (int i = 0; i < NX_COLORS; ++i)
        if (const int c = trying && trying->first == i ? trying->second : nx_color_get(i); c >= 0) L.pal.c[static_cast<std::size_t>(i)] = hex(static_cast<std::uint32_t>(c));
    L.settle();
    return L;
}
Palette look_palette() { return look().pal; }

void set_pref(const char* name, int v) {
    nx_core_pref_set_int(name, v);
    nx_core_prefs_save();
    state().read_prefs();
}

Cmd App::init(Model&) {
    State& s = state();
    s.system_dark = nx_system_dark() != 0;
    s.read_prefs();
    nx_core_keybinds_default();
#ifdef __APPLE__
    s.win.menu.mac = true;
    if (w().native) {
        // once: the menus are in the Mac's menu bar, and a closed window doesn't end
        // the program. A settings file from before has HexChat's defaults for both.
        if (const char* done = nx_core_tui_get("mac_ways"); done == nullptr || *done == 0) {
            nx_core_tui_set("mac_ways", "1");
            set_pref("gui_hide_menu", 1);
            set_pref("gui_tray_close", 1);
        }
        nx_mac_install();
    }
#endif
    s.win.sess.input.focused = true;
    load_menus();
    s.sync();
    return Cmd::batch(Cmd{logo_upload()}, Cmd{FocusNode{node_id("input")}});
}

/// "nick @ Network / #channel (+nt)", with the parts Preferences asks for.
std::string App::title() {
    const State& s = state();
    const SessionView& v = s.win.sess;
    const auto b = s.bufs.find(s.cur);
    if (b == s.bufs.end()) return "nexchat";
#ifdef __APPLE__
    // what it's about comes first, and the program's name is in the menu bar
    std::string s_ = v.type == SessionView::server && !v.network.empty() ? v.network : b->second->name;
    if (pref("gui_win_modes") != 0 && !v.modes.empty()) s_ += " (" + v.modes + ")";
    if (pref("gui_win_ucount") != 0 && v.type == SessionView::channel) s_ += " (" + std::to_string(v.users.size()) + ")";
    const std::string who = pref("gui_win_nick") != 0 ? v.input.nick : "";
    const std::string where = v.type == SessionView::server ? "" : v.network;
    if (!who.empty() || !where.empty()) s_ += " \u2014 " + who + (who.empty() || where.empty() ? "" : " @ ") + where;
    return s_;
#else
    std::string t = pref("gui_win_nick") != 0 && !v.input.nick.empty() ? v.input.nick + " @ " : "";
    t += v.network.empty() ? b->second->name : v.network;
    if (v.type != SessionView::server) t += " / " + b->second->name;
    if (pref("gui_win_modes") != 0 && !v.modes.empty()) t += " (" + v.modes + ")";
    if (pref("gui_win_ucount") != 0 && v.type == SessionView::channel) t += " (" + std::to_string(v.users.size()) + ")";
    return t + " - nexchat";
#endif
}

Node App::view(const Model&) {
    // osx/check-app.sh: a window came up
    static const bool said = std::getenv("NEXCHAT_WINDOWS_DUMP") != nullptr && std::fprintf(stderr, "window 0: visible=1\n") > 0;
    (void)said;
    const Look L = look();
    Ui u{L, ctx()};
    return main_window(u, state().win);
}

std::vector<WindowSpec> App::windows(const Model&) {
    std::vector<WindowSpec> out;
    const State& s = state();
    if (w().netlist)
        out.push_back({.id = netlist_window, .title = "Network List - nexchat", .size = window_size("network-list"), .min_size = window_min_size("network-list")});
    if (w().netedit)
        out.push_back({.id = netedit_window, .title = "Edit " + w().ne.name + " - nexchat", .size = window_size("network-edit"), .min_size = window_min_size("network-edit")});
    tool_windows(out);
    if (!s.questions.empty()) {
        const Question& q = s.questions.front();
        out.push_back({.id = question_window, .title = "nexchat", .size = {440, std::min(alert_height(q.text, 440, q.kind == Question::line), 520.0f)}});
    }
    return out;
}

Node App::window_view(const Model&, std::uint64_t id) {
    Look L = look();
    // glass is for the chat: a form over someone's bright desktop has to read
    if (L.fx.see_through()) {
        L.ui.bg.a = std::max(L.ui.bg.a, 0.94f);
        L.ui.base.a = std::max(L.ui.base.a, 0.94f);
        L.pal.c[COL_BG].a = std::max(L.pal.c[COL_BG].a, 0.94f);
    }
    Ui u{L, ctx()};
    if (id == netlist_window) return networks_window(u, w().nl);
    if (id == netedit_window) return with_pickers(u, netedit_window, network_editor(u, w().ne));
    if (const auto t = tool_of(id)) return tool_view(u, *t);
    if (id == question_window && !state().questions.empty()) {
        const Question& q = state().questions.front();
        if (q.kind == Question::message) return alert_dialog(u, "q", q.text, {{"_OK", true}});
        if (q.kind == Question::yes_no) return alert_dialog(u, "q", q.text, {{"_No"}, {"_Yes", true}});
        const InputState& in = w().entry.in;
        EntryOpts o{.focused = true};
        o.caret = in.caret;
        if (in.has_selection()) { o.sel_from = in.sel_anchor; o.sel_to = in.caret_at(); }
        return alert_dialog(u, "q", q.text, {{"_Cancel"}, {"_OK", true}}, (h(node(entry(u, "q", q.value, o, 100)) | grow(1, 1)) | fill_width()).build());
    }
    return (box() | fill_both() | bg(L.ui.bg)).build();
}

App::Sub App::subscribe(const Model&) {
    std::vector<Sub> subs;
    subs.push_back(core_stream<Sub, Msg>());
    if (state().focused && w().blinks > 0 && state().prefs.caret_blink) subs.push_back(Sub::every(600ms, msg::Blink{}));
    if (tray_blinks()) subs.push_back(Sub::every(500ms, msg::TrayBlink{}));
    if (state().sending_since.time_since_epoch().count() != 0) subs.push_back(Sub::every(250ms, msg::Sending{}));
    if (w().drag_past) subs.push_back(Sub::every(30ms, msg::Scroll{}));
    return Sub::batch(std::move(subs));
}

Cmd App::handle(msg::Blink) {
    InputState& in = state().win.sess.input;
    // it stops, lit, after ten seconds without a key
    in.caret_on = --w().blinks <= 0 || !in.caret_on;
    return {};
}

/// "Sending…", once it takes long enough to wonder.
Cmd App::handle(msg::Sending) {
    ChatState& c = state().win.sess.chat;
    const auto took = std::chrono::steady_clock::now() - state().sending_since;
    c.sending.clear();
    if (took < 500ms || (c.ghosts == 0 && c.queued == 0)) return {};
    static constexpr const char* turning[] = {"\u25d0", "\u25d3", "\u25d1", "\u25d2"};
    c.sending = turning[std::chrono::duration_cast<std::chrono::milliseconds>(took).count() / 250 % 4];
    c.sending += c.queued > 1 ? " Sending, " + std::to_string(c.queued) + " to go" : std::string{" Sending\u2026"};
    return {};
}

Cmd App::handle(msg::TrayBlink) { tray_blink(); return {}; }

Cmd App::handle(msg::Focus f) {
    state().focused = f.on;
    if (f.on) nx_core_window_focused();
    if (Buffer* b = state().front()) { b->marked = false; if (f.on) b->missed = b->missed_mentions = 0; }
    if (const bool d = nx_system_dark() != 0; f.on && d != state().system_dark) { state().system_dark = d; state().read_prefs(); }
    state().win.sess.input.caret_on = true;
    w().blinks = 16;
    return {};
}

Cmd App::handle(msg::Close c) {
    switch (c.window) {
        // the window goes, nexchat stays: in the tray, or the Dock
        case 0: if (pref("gui_tray_close") != 0 && w().native && nx_window_can_hide() != 0) window_show(false); else nx_core_quit(); break;
        case question_window: answer(false); break;
        case netlist_window: entry_commit(); w().netlist = false; break;
        case netedit_window: entry_commit(); pickers_close(netedit_window); netedit_store(); w().netedit = false; netlist_fill(); break;
        default: if (const auto t = tool_of(c.window)) { entry_commit(); tool_close(*t); }
    }
    return {};
}

std::shared_ptr<typo::FontStack> fonts() { return ircpp::app::app_fonts(); }

extern "C" {

void nx_ui_run(void) {
    if (const char* png = std::getenv("NEXCHAT_SHOT")) { (void)shot(png); return; }
    mayag::AppConfig cfg;
    cfg.title = "nexchat";
    cfg.app_id = "io.github.nexchat";      // data/misc/io.github.nexchat.desktop: its icon and name in the taskbar
    const int width = pref("gui_win_width"), height = pref("gui_win_height");
    cfg.size = {static_cast<float>(width > 200 ? width : 800), static_cast<float>(height > 150 ? height : 500)};
    cfg.min_size = window_min_size("main");
    cfg.fonts = fonts();
    cfg.log_renderer = false;
    cfg.catch_exceptions = false;
    if (std::getenv("NEXCHAT_SELFTEST")) {
        // passed: leave the way the program does, saying QUIT
        if (const int failed = self_test(std::move(cfg))) std::exit(failed);
        return;
    }
    w().native = true;
    (void)mayag::run<App>(std::move(cfg));
}

}  // extern "C"

}  // namespace nx::gui
