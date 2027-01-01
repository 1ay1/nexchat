// SPDX-License-Identifier: MIT
#pragma once
// testing.hpp: the program without a screen: NEXCHAT_SHOT draws a window into
// a file; NEXCHAT_SELFTEST drives the real program, core and all, with clicks
// and keys (tests/gui-smoke.sh). P is the program: ../../next/window.hpp's.

#include "app.hpp"
#include "fonts.hpp"
#include "image/decode.hpp"

#include <filesystem>
#include <fstream>
#include <set>

namespace nx::gui {

namespace {

/// The program, with one of its other windows in the main one's place.
std::uint64_t g_shot_window = 0;
struct ShotApp : App {
    static Node view(const Model& m) { return g_shot_window ? App::window_view(m, g_shot_window) : App::view(m); }
};

/// The first words in `n`.
std::string words_of(const Node& n) {
    if (n.kind() == NodeKind::text) return std::string{n.text()};
    for (const Node& k : n.children()) if (std::string s = words_of(k); !s.empty()) return s;
    return {};
}
/// Rows of `n` whose parts run into each other or out of the row, by their
/// words. A row that clips (a list's, a tab strip) may be cut off, not overlap.
void crowded(const Node& n, std::vector<std::string>& out) {
    if (n.kind() == NodeKind::box && n.style().layout.axis == Axis::horizontal) {
        const float edge = n.style().clip ? 1e9f : n.frame().origin.x + n.frame().size.x + 0.6f;
        const float start = n.frame().origin.x - 0.6f;
        float end = start, bottom = 1e9f;       // of the row so far, in a box that wraps
        for (const Node& k : n.children()) {
            if (k.style().layout.position != Positioning::flow || k.frame().size.x <= 0) continue;
            const float x = k.frame().origin.x, w = k.frame().size.x, y = k.frame().origin.y, h = k.frame().size.y;
            if (n.style().layout.wrap && y >= bottom - 0.6f) { end = start; bottom = y + h; }
            else bottom = bottom > 1e8f ? y + h : std::max(bottom, y + h);
            if (x < end - 0.6f || x + w > edge) out.push_back(words_of(n) + " / " + words_of(k));
            end = x + w;
        }
    }
    for (const Node& k : n.children()) crowded(k, out);
}

/// What a theme draws that can't be read, as "what contrast" (skin.hpp's make_legible).
std::string unreadable(const Look& L) {
    std::string out;
    const auto need = [&](const char* what, Rgb ink, Rgb on, float least) {
        if (const float r = contrast_ratio(ink, on); r < least - 0.06f) out += std::string{" "} + what + " " + std::to_string(r).substr(0, 4);
    };
    const Chrome& k = L.ui;
    need("text", k.fg, L.solid_bg, ink_contrast);
    need("list", k.text, k.base, ink_contrast);
    need("disabled", k.dim, L.solid_bg, quiet_contrast);
    need("accent", k.accent_ink, L.solid_bg, ink_contrast);
    need("selected", k.selected_fg, k.selected_bg, fill_contrast);
    need("tooltip", k.tooltip_fg, k.tooltip_bg, ink_contrast);
    need("danger", hex(0xffffff), k.destructive, ink_contrast);
    need("chat", L.pal.fg(), L.pal.bg(), ink_contrast);
    need("marked", L.pal.mark_fg(), L.pal.mark_bg(), ink_contrast);
    need("faint", mix(L.pal.bg(), L.pal.fg(), L.faint(0.0f)), L.pal.bg(), quiet_contrast);
    for (int i = 18; i < 32; ++i) need(("color " + std::to_string(i)).c_str(), L.pal[i], L.pal.bg(), hue_contrast);
    // and where what's behind the glass is brightest
    if (L.fx.see_through())
        for (const Rgb c : L.fx.behind()) {
            const Rgb on = mix(L.pal.bg().with_alpha(1.0f), c.with_alpha(1.0f), (1.0f - L.fx.glass) * c.a);
            need("chat on the backdrop", L.pal.fg(), on, ink_contrast);
            for (int i = 18; i < 32; ++i) need(("color " + std::to_string(i) + " on the backdrop").c_str(), L.pal[i], on, hue_contrast);
        }
    return out;
}

}  // namespace

/// The window as it is after a while, in a file. NEXCHAT_SHOT_*: what's open in it.
template <class P>
int shot_program(const char* png, mayag::AppConfig cfg) {
    return run_headless<P>(std::move(cfg), [png](auto& app) {
    App::Model m;
    // what was asked of the core is done
    const auto answered = [&] {
        app.send(msg::Line{});
        for (int n = 0; n < 8; ++n) app.tick();
    };
    const char* ms = std::getenv("NEXCHAT_SHOT_MS");
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds{ms ? std::atoi(ms) : 1500};
    const bool trace = std::getenv("NEXCHAT_SHOT_TRACE") != nullptr;      // tests/perf/flood.py: each new longest time away from the window
    double longest = 0;
    while (std::chrono::steady_clock::now() < end && !nx_core_done()) {
        const auto from = std::chrono::steady_clock::now();
        app.tick();
        if (trace) {
            if (const double held = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count(); held > longest) std::fprintf(stderr, "held %.1f\n", longest = held);
        }
        else std::this_thread::sleep_for(5ms);
    }
    if (const char* t = std::getenv("NEXCHAT_SHOT_TYPE")) (void)App::update(m, msg::Typed{0, t});
    if (const char* i = std::getenv("NEXCHAT_SHOT_MENU")) state().win.menu_open = std::atoi(i);
    if (const char* i = std::getenv("NEXCHAT_SHOT_LINE"); i && *i) state().win.sess.chat.hover_line = std::atoi(i);
    if (const char* i = std::getenv("NEXCHAT_SHOT_MARK"); i && *i) state().win.sess.chat.marker_after = std::atoi(i);
    if (const char* i = std::getenv("NEXCHAT_SHOT_SEARCH")) {        // Find, with this in it
        ask_find();
        state().win.sess.search.in.text = i;
        state().win.sess.search.in.sel_anchor = -1;
        find_sync();
    }
    if (const char* i = std::getenv("NEXCHAT_SHOT_GOTO")) { goto_open(); goto_type(i); find_sync(); }
    if (const char* i = std::getenv("NEXCHAT_SHOT_VIEW")) {           // a picture's link
        viewer_open(i);
        app.send(msg::Line{});
        (void)app.settle([](const auto&) { return !state().win.viewer.loading; }, 10s);
        for (const char* k = std::getenv("NEXCHAT_SHOT_ZOOM"); k && *k; ++k) {      // keys: "1" is its own size, "10" there and back
            app.tick();
            app.send(msg::Typed{0, std::string{*k}});
            const auto until = std::chrono::steady_clock::now() + 1s;
            (void)app.settle([&](const auto&) { return std::chrono::steady_clock::now() > until; }, 2s);
        }
    }
    if (const char* i = std::getenv("NEXCHAT_SHOT_PASTE")) paste(i);
    if (const char* i = std::getenv("NEXCHAT_SHOT_SENDING")) {        // said, and the server hasn't answered
        nx_core_command(state().cur, "recv :srv CAP me ACK :echo-message");
        nx_core_input(state().cur, i);
        answered();
        state().sending_since -= 2s;
        (void)App::handle(msg::Sending{});
    }
    if (std::getenv("NEXCHAT_SHOT_REPLY")) state().win.sess.chat.can_reply = true;
    if (std::getenv("NEXCHAT_SHOT_UNREAD")) state().win.sess.chat.unread = true;
    if (std::getenv("NEXCHAT_SHOT_UP")) { state().win.sess.chat.scroll.offset.y = 0; state().win.sess.chat.new_lines = 3; }
    std::optional<Tool> window;
    if (const char* n = std::getenv("NEXCHAT_SHOT_TOOL")) { window = static_cast<Tool>(std::atoi(n)); tool_open(*window); answered(); }
    if (const char* n = std::getenv("NEXCHAT_SHOT_PAGE")) prefs_page(n);
    if (const char* n = std::getenv("NEXCHAT_SHOT_FIND")) prefs_find(n);
    if (const char* n = std::getenv("NEXCHAT_SHOT_CLICK")) {        // nodes: "swatch 4" or "bnc-list 1;bnc-do 6", at the right of the window
        std::string all = std::string{n} + ';';
        for (std::size_t end_ = 0; (end_ = all.find(';')) != std::string::npos; all.erase(0, end_ + 1)) {
            const std::string id = all.substr(0, end_);
            const auto sp = id.find(' ');
            child_pointer() = {560, 200};
            std::string copy;
            tools_sync();
            (void)tool_click({.node = sp == std::string::npos ? node_id(id) : node_id(id.substr(0, sp), static_cast<std::size_t>(std::atoi(id.c_str() + sp + 1))), .count = 1}, copy);
        }
    }
    if (const char* n = std::getenv("NEXCHAT_SHOT_ASK")) state().questions.push_back({.kind = static_cast<decltype(Question::kind)>(std::atoi(n)), .text = std::getenv("NEXCHAT_SHOT_TEXT") ? std::getenv("NEXCHAT_SHOT_TEXT") : "Really?"});
    if (std::getenv("NEXCHAT_SHOT_DARK")) state().dark = true;
    const bool netlist = std::getenv("NEXCHAT_SHOT_NETLIST") != nullptr;
    const char* edit = std::getenv("NEXCHAT_SHOT_NETEDIT");         // a row of the Network List
    if (netlist || edit) netlist_open();
    if (edit) netedit_open(std::atoi(edit));
    tools_sync();
    state().sync();
    Vec2 size{800, 500};
    if (window) { std::vector<WindowSpec> all; tool_windows(all); for (const WindowSpec& x : all) if (x.id == window_of(*window)) size = x.size; }
    if (netlist) size = window_size("network-list");
    if (edit) size = window_size("network-edit");
    if (!state().questions.empty() && std::getenv("NEXCHAT_SHOT_ASK")) for (const WindowSpec& x : App::windows(m)) if (x.id == question_window) size = x.size;
    typo::StackMeasurer sm{*fonts()};
    g_shot_window = std::getenv("NEXCHAT_SHOT_ASK") ? question_window : window ? window_of(*window) : edit ? netedit_window : netlist ? netlist_window : 0;
    const auto draw = [&](const std::string& file, float scale) {
        const Theme t = App::theme(m);
        Ctx c{size, scale, 0.0, t, nullptr};
        c.text_measurer = &sm;
        Node root = settled_view<ShotApp>(m, c, size, sm);
        RenderOptions ro;
        ro.background = t.background;
        ro.theme = t;
        ro.dpi_scale = scale;
        ro.fonts = fonts()->fork();         // the window draws with its own
        ro.images.emplace_back(logo_texture, std::make_shared<const ImageData>(logo_pixels()));
        if (const auto shown = viewer_frame()) ro.images.emplace_back(shown->id, std::make_shared<const ImageData>(shown->image.get()));
        return render_to_png(root, size, file, ro);
    };
    if (std::getenv("NEXCHAT_SHOT_THEMES") == nullptr) return draw(png, 2.0f) ? 0 : 1;
    // every theme, light and dark: PNG is a directory
    bool all = true;
    for (const Skin& k : skins())
        for (const bool dark : {false, true}) {
            state().theme = k.id;
            state().dark = dark;
            all &= draw(std::string{png} + "/" + std::string{k.id} + (dark ? "-dark.png" : "-light.png"), 1.0f);
        }
    return all ? 0 : 1;
    });
}

template <class P>
int test_program(mayag::AppConfig cfg) {
    return run_headless<P>(std::move(cfg), [](auto& app) {
        int fails = 0;
        std::string failed;   // again at the end: CI shows the last lines of a long log
        const auto ok = [&](bool c, const std::string& what) {
            std::printf("%s %s\n", c ? "ok  " : "FAIL", what.c_str());
            std::fflush(stdout);
            if (!c) ++fails, failed += "FAIL " + what + "\n";
        };
        State& s = state();
        const Mods ctrl{.ctrl = true};
        const auto until = [&](auto&& f, int ms = 5000) {
            if (f()) return true;
            app.send(msg::Line{});      // what was asked of the core just now, not by a message, goes out with one
            return app.settle([&](const auto&) { return f(); }, std::chrono::milliseconds{ms});
        };
        // what was asked of the core is done: it can take a few messages
        const auto answered = [&] {
            app.send(msg::Line{});
            for (int n = 0; n < 8; ++n) app.tick();
        };
        const auto child = [&](std::uint64_t win, std::uint64_t node, int count = 1, bool right = false) {
            auto* c = app.host().child_window(win);
            const auto r = app.host().child_node_rect(win, node);
            if (c == nullptr || !r) return false;
            c->click(r->center(), right ? MouseButton::right : MouseButton::left, count);
            app.tick();
            app.tick();
            return true;
        };
        const auto last = [&] { const auto& l = s.win.sess.chat.lines; return l.empty() ? std::string{} : strip_irc(l.back().text); };
        const auto has_line = [&](std::string_view t) {
            return std::ranges::any_of(s.win.sess.chat.lines, [&](const ChatLine& l) { return strip_irc(l.text).find(t) != std::string::npos; });
        };
        // state changed from here, not by a message: an update makes it known
        const auto drain = [&] { app.send(msg::Blink{}); for (int n = 0; n < 3; ++n) app.tick(); };

        // ── the core, through the two loops ──
        ok(s.theme == "clearlooks" && find_skin("no such theme").id == "clearlooks", "a new user starts in Clearlooks");
        ok(find_skin("ircpp").id == "frost", "Frost chosen under its old name is still Frost");
        ok(until([&] { return s.win.sess.type == SessionView::channel && s.win.sess.users.size() > 10; }), "connects, joins, and lists the users");
        ok(s.win.chans.size() >= 2 && s.win.chans[0].kind == ChanKind::server, "the tree has the network and the channel");
        // the last of what the server says by itself: people come and go before it
        ok(until([&] { return std::ranges::any_of(s.win.chans, [](const ChanItem& c) { return c.kind == ChanKind::dialog && c.name == "heidi"; }); }), "a private message opens a tab of its own");
        const std::size_t users = s.win.sess.users.size();

        // ── typing ──
        app.type("hello from the gui");
        ok(s.win.sess.input.text == "hello from the gui", "typing goes in the input box");
        app.press_key(Key::enter);
        ok(until([&] { return has_line("hello from the gui"); }), "Return sends the line and shows it");
        ok(s.win.sess.input.text.empty(), "and empties the box");
        app.press_key(Key::up);
        ok(s.win.sess.input.text == "hello from the gui", "Up brings it back");
        app.press_key(Key::a, ctrl);
        app.press_key(Key::backspace);
        ok(s.win.sess.input.text.empty(), "Ctrl+A, Backspace clears it");
        app.type("ali");
        app.press_key(Key::tab);
        ok(s.win.sess.input.text.starts_with("alice"), "Tab completes a nick: \"" + s.win.sess.input.text + "\"");
        app.press_key(Key::a, ctrl);
        app.press_key(Key::backspace);
        app.press_key(Key::b, ctrl);
        ok(s.win.sess.input.text == "\002", "Ctrl+B is bold, from the default key bindings");
        app.press_key(Key::a, ctrl);
        app.press_key(Key::backspace);
        app.type("/jo");
        drain();
        ok(s.win.sess.cmd_open && !s.win.sess.cmd.items.empty(), "\"/jo\" offers commands");
        // Enter takes the one that's lit, and doesn't send half a command
        app.press_key(Key::enter);
        drain();
        ok(s.win.sess.input.text == "/join ", "Enter on \"/jo\" makes it \"/join \": \"" + s.win.sess.input.text + "\"");
        app.press_key(Key::a, ctrl);
        app.press_key(Key::backspace);
        app.type("/jo");
        drain();
        app.press_key(Key::tab);
        drain();
        ok(s.win.sess.input.text == "/join ", "and so does Tab, slash and all: \"" + s.win.sess.input.text + "\"");
        app.press_key(Key::a, ctrl);
        app.press_key(Key::backspace);
        app.type("/a");
        drain();
        if (s.win.sess.cmd.items.size() > 2) {
            app.press_key(Key::down);
            app.press_key(Key::down);
            const std::string third = w().cmd_inserts[2] + " ";
            app.press_key(Key::enter);
            drain();
            ok(s.win.sess.input.text == third, "the arrows choose another, and Enter takes that one: \"" + s.win.sess.input.text + "\"");
        }
        app.press_key(Key::a, ctrl);
        app.press_key(Key::backspace);
        // a command typed out is sent, also one that only the server knows and ours begin with
        app.type("/who");
        drain();
        ok(s.win.sess.cmd_open && !cmd_enter_takes(), "\"/who\" is the server's: Enter sends it, it isn't made /whois");
        app.press_key(Key::a, ctrl);
        app.press_key(Key::backspace);
        app.type("/away");
        drain();
        ok(!cmd_enter_takes(), "and so is one of ours typed in full");
        app.press_key(Key::escape);
        app.press_key(Key::a, ctrl);
        app.press_key(Key::backspace);
        app.send(msg::Pasted{0, "one\ntwo\n"});
        app.press_key(Key::enter);
        ok(until([&] { return has_line("two"); }), "a paste of two lines, sent, is two messages");

        // ── spelling ──
        if (w().spell->available() && pref("gui_input_spell") != 0) {
            app.type("alice I think teh build is fine ");
            const auto& bad = s.win.sess.input.misspelled;
            ok(bad.size() == 1 && s.win.sess.input.text.substr(static_cast<std::size_t>(bad[0].first), 3) == "teh", "a misspelled word is underlined, a nick isn't");
            app.press_key(Key::a, ctrl);
            app.press_key(Key::backspace);
        }

        // ── tabs ──
        const int front = s.win.current;
        app.click(node_id("tree-row", 0));
        ok(s.win.current == 0 && s.win.sess.type == SessionView::server, "a click in the tree shows that tab");
        app.press_key(Key::page_down, ctrl);
        ok(s.win.current == 1, "Ctrl+Page Down goes to the next");
        while (s.win.current != front) app.press_key(Key::page_down, ctrl);
        ok(s.win.sess.users.size() == users && has_line("hello from the gui"), "and going back, its text and users are there");

        // ── the menu bar ──
        const bool list = s.win.menu.userlist;
        app.click(node_id("menubar", 1));
        ok(s.win.menu_open == 1, "a click opens the View menu");
        app.click(node_id("menu", 2));
        ok(s.win.menu.userlist != list && s.win.menu_open < 0, "View > User List hides the user list");
        app.press_key(Key::f7, ctrl);
        ok(s.win.menu.userlist == list, "Ctrl+F7 brings it back");
        app.click(node_id("menubar", 6));
        app.press_key(Key::escape);
        ok(s.win.menu_open < 0, "Escape closes a menu");

        // every other entry: opened by its label, drawn, and closed
        for (const char* l : {"Preferences", "Auto Replace", "CTCP Replies", "Dialog Buttons", "Keyboard Shortcuts", "Text Events", "URL Handlers",
                              "User Commands", "User List Popup", "Usermenu", "Ban List", "Character Chart", "Direct Chat", "File Transfers",
                              "Friends List", "Ignore List", "Mentions", "Plugins and Scripts", "Raw Log", "URL Grabber", "About"}) {
            const auto t = App::menu_tool(l);
            tool_open(*t);
            drain();
            auto* w = app.host().child_window(window_of(*t));
            const bool drawn = w != nullptr && w->frames_presented() > 0;
            app.send(msg::Close{window_of(*t)});
            drain();
            ok(drawn && !tool(*t).open && app.host().child_window(window_of(*t)) == nullptr, std::string{l} + " opens, draws and closes");
        }

        // ── Preferences ──
        tool_open(Tool::prefs);
        drain();
        const int nicks = pref("text_color_nicks");
        prefs_page("Appearance");
        drain();
        child(window_of(Tool::prefs), node_id("pref", static_cast<std::size_t>(pref_index("text_color_nicks"))));
        ok(pref("text_color_nicks") == !nicks && s.prefs.color_nicks == !nicks, "a Preferences toggle applies at once");
        set_pref("text_color_nicks", nicks);
        prefs_page("Input box");
        drain();
        {
            const std::uint64_t win = window_of(Tool::prefs);
            const auto paste_max = static_cast<std::size_t>(pref_index("gui_input_paste_max"));
            entry_focus("pref", paste_max, true);
            app.send(msg::Typed{win, "7"});
            ok(pref("gui_input_paste_max") == 7, "a number typed in Preferences is set");
            app.send(msg::Typed{win, "x"});
            ok(pref("gui_input_paste_max") == 7, "and nonsense isn't");
            app.send(msg::Click{spin_arrow("pref", true, paste_max), 1, false, {}});
            ok(pref("gui_input_paste_max") == 8, "its + adds one");

            // the search goes over every page
            app.send(msg::KeyDown{win, Key::f, ctrl});
            app.send(msg::Typed{win, "marker line"});
            drain();
            const int marker = pref("text_show_marker");
            ok(child(win, node_id("pref", static_cast<std::size_t>(pref_index("text_show_marker")))) && pref("text_show_marker") == !marker, "the search finds an option of another page, and it works there");
            set_pref("text_show_marker", marker);
            app.send(msg::KeyDown{win, Key::escape, {}});
            ok(tool(Tool::prefs).open, "Escape empties the search first");

            // the dropdown, with the keys
            prefs_page("User list");
            drain();
            const int sort = pref("gui_ulist_sort");
            child(win, node_id("pref", static_cast<std::size_t>(pref_index("gui_ulist_sort"))));
            ok(drop().has_value(), "a dropdown opens");
            app.send(msg::KeyDown{win, Key::down, {}});
            app.send(msg::KeyDown{win, Key::enter, {}});
            ok(!drop() && pref("gui_ulist_sort") == sort + 1, "Down and Return choose the next");
            set_pref("gui_ulist_sort", sort);

            // a theme, from its picture
            prefs_page("Theme");
            drain();
            const std::string was = s.theme;
            std::size_t nord = 0;
            while (nord < skins().size() && skins()[nord].id != "nord") ++nord;
            app.send(msg::Click{node_id("theme", nord), 1, false, {}});
            ok(s.theme == "nord", "a click on a theme's picture is that theme");
            app.send(msg::Click{node_id("theme-do", 1), 1, false, {}});
            ok(s.theme == was, "Undo goes back to the one before");
            app.send(msg::KeyDown{win, Key::f, ctrl});
            app.send(msg::Typed{win, "arctic"});
            app.send(msg::KeyDown{win, Key::enter, {}});
            ok(s.theme == "nord", "Ctrl+F finds a theme by what's said of it, and Return uses it");
            app.send(msg::KeyDown{win, Key::escape, {}});
            ok(tool(Tool::prefs).open, "Escape empties that search too");
            drain();
            const auto in_sight = [&] {
                const auto area = app.host().child_node_rect(win, node_id("pref-area"));
                for (std::size_t i = 0; i < skins().size(); ++i)
                    if (skins()[i].id == s.theme)
                        if (const auto r = app.host().child_node_rect(win, node_id("theme", i)); r && area) return r->top() >= area->top() - 1 && r->bottom() <= area->bottom() + 1;
                return false;
            };
            bool seen = true, moved = true;
            for (const Key k : {Key::down, Key::down, Key::right, Key::down, Key::down, Key::left, Key::up, Key::down, Key::down, Key::down}) {
                const std::string from = s.theme;
                app.send(msg::KeyDown{win, k, {}});
                drain();
                moved &= s.theme != from;
                seen &= in_sight();
            }
            ok(moved, "the arrows go from theme to theme");
            ok(seen, "and the page follows them");
            app.send(msg::Click{node_id("theme-kind", 3), 1, false, {}});
            app.send(msg::Click{node_id("theme-do", 0), 1, false, {}});
            drain();
            ok(find_skin(s.theme).kind == theme_kinds[2] && in_sight(), "Surprise Me stays on the shelf that's open, and shows it");
            app.send(msg::Click{node_id("theme-kind", 0), 1, false, {}});
            {
                std::set<std::string_view> ids;
                bool shelved = true;
                for (const Skin& k : skins()) shelved &= ids.insert(k.id).second && std::ranges::contains(theme_kinds, k.kind) && !k.about.empty();
                ok(shelved, "every theme has a name of its own, a shelf and a word on it");
            }
            nx_core_tui_set("gui_theme", was.c_str());
            s.read_prefs();

            // the colour picker: seen at once, kept by Done, dropped by Escape
            prefs_page("Colors");
            drain();
            const int blue = nx_color_get(2);
            app.send(msg::Click{node_id("swatch", 2), 1, false, {}});
            entry_focus("col-hex", 0, true);
            app.send(msg::Typed{win, "#ff8800"});
            ok(color_preview() && color_preview()->second == 0xff8800 && nx_color_get(2) == blue, "a color typed is shown, not kept yet");
            app.send(msg::KeyDown{win, Key::escape, {}});
            ok(!color_preview() && nx_color_get(2) == blue, "Escape puts it back");
            app.send(msg::Click{node_id("swatch", 2), 1, false, {}});
            app.send(msg::Press{node_id("col-area"), 1, false, {color_area_size.x, 0}});
            app.send(msg::Click{node_id("col-btn", 2), 1, false, {}});
            ok(nx_color_get(2) >= 0 && nx_color_get(2) != blue, "a color picked by hand and Done is kept");
            nx_color_set(2, blue);
        }
        app.send(msg::Close{window_of(Tool::prefs)});

        // ── an editor: add a row, type in its cells, save ──
        tool_open(Tool::replace);
        drain();
        const std::size_t rows = tool(Tool::replace).ls.rows.size();
        ok(child(window_of(Tool::replace), node_id(tool_id(Tool::replace, "btn"), 0)), "Auto Replace has an Add button");
        app.send(msg::Typed{window_of(Tool::replace), "tehh"});
        app.send(msg::KeyDown{window_of(Tool::replace), Key::enter, {}});
        ok(tool(Tool::replace).ls.rows.size() == rows + 1 && tool(Tool::replace).ls.rows.back()[0] == "tehh", "Add makes a row and its name is typed in place");
        tool(Tool::replace).ls.rows.back()[1] = "the";
        child(window_of(Tool::replace), node_id(tool_id(Tool::replace, "btn"), 5));
        ok(!tool(Tool::replace).open && nx_list_count(NX_LIST_REPLACE) == static_cast<int>(rows) + 1, "Save writes the list and closes");
        app.type("fix tehh");
        app.press_key(Key::enter);
        ok(until([&] { return has_line("fix the"); }), "and the replacement works in the input box");

        // ── the other lists keep what they're given ──
        nx_core_ignore_set("troll!*@*", NX_IG_CHAN);
        tool_open(Tool::ignores);
        drain();
        child(window_of(Tool::ignores), node_id(tool_id(Tool::ignores, "list") + "-tog", 0 * 16 + 2));
        int bits = 0;
        (void)nx_core_ignore_get(0, &bits);
        ok(bits == (NX_IG_CHAN | NX_IG_PRIV), "a click on Private in the Ignore List sets it");
        app.send(msg::Close{window_of(Tool::ignores)});
        nx_core_ignore_remove("troll!*@*");
        ok(!s.raw.empty() && !s.raw.begin()->second.empty(), "the raw log records the connection");

        // ── the Bouncer window: a list, its buttons, a page to add one ──
        const auto bnc = window_of(Tool::bouncers);
        const auto shows = [&](std::uint64_t node) { return app.host().child_window(bnc) != nullptr && app.host().child_node_rect(bnc, node).has_value(); };
        bouncers_open(-1);
        drain();
        ok(shows(node_id("bnc-list-area")) && shows(node_id("bnc-do", 12)), "the Bouncer window has its list and Add Bouncer");
        child(bnc, node_id("bnc-do", 12));
        drain();
        ok(shows(node_id("bnc", 0)) && w().entry.is("bnc", 0), "Add Bouncer asks for an address, with the caret in it");
        app.send(msg::Typed{bnc, "irc.example.org"});
        app.send(msg::KeyDown{bnc, Key::tab, {}});
        ok(w().entry.is("bnc", 1) && *tool_entry_text("bnc", 0) == "irc.example.org", "Tab goes to its user name");
        app.send(msg::KeyDown{bnc, Key::escape, {}});
        drain();
        ok(tool(Tool::bouncers).open && shows(node_id("bnc-list-area")), "Escape goes back to the list");
        app.send(msg::KeyDown{bnc, Key::escape, {}});
        ok(!tool(Tool::bouncers).open, "and then closes the window");

        // ── the Network List ──
        app.press_key(Key::s, ctrl);
        drain();
        ok(app.host().child_window(netlist_window) != nullptr, "Ctrl+S opens the Network List");
        app.send(msg::Typed{netlist_window, "libera"});
        ok(w().nl.filter == "libera" && !w().nl.networks.empty() && w().nl.networks.front().find("Libera") != std::string::npos, "typing there looks for a network");
        app.send(msg::Close{netlist_window});
        netlist_open();
        drain();
        ok(w().nl.filter.empty() && static_cast<int>(w().nl.networks.size()) == nx_core_net_count(), "and opened again it lists them all");
        const int nets = nx_core_net_count();
        child(netlist_window, node_id("nl-btn", 0));
        app.send(msg::Typed{netlist_window, "TestNet"});
        app.send(msg::KeyDown{netlist_window, Key::enter, {}});
        bool named = false;
        for (int i = 0; i < nx_core_net_count(); ++i) { nx_net n; nx_core_net_get(i, &n); named |= take(n.name) == "TestNet"; nx_core_net_free(&n); }
        ok(nx_core_net_count() == nets + 1 && named, "Add makes a network and its name is typed in place");
        for (std::size_t i = 0; i < w().nl.networks.size(); ++i) if (w().nl.networks[i] == "TestNet") w().nl.selected = static_cast<int>(i);
        child(netlist_window, node_id("nl-btn", 2));
        drain();
        ok(app.host().child_window(netedit_window) != nullptr && w().ne.name == "TestNet", "Edit... opens its page");
        const bool ssl = w().ne.ssl;
        child(netedit_window, node_id("ne-check", 3));
        nx_net n;
        nx_core_net_get(w().ne_net, &n);
        ok((n.ssl != 0) == !ssl, "a check box there is saved");
        nx_core_net_free(&n);
        app.send(msg::Close{netedit_window});
        app.send(msg::Close{netlist_window});

        // ── questions ──
        bool said = false;
        confirm("Really?", [&] { said = true; });
        app.send(msg::Blink{});
        drain();
        child(question_window, node_id("q", 1));
        ok(said && s.questions.empty(), "a yes/no question is answered by its button");
        nx_core_command(s.cur, "dcc send alice");
        answered();
        ok(!s.questions.empty() && s.questions.front().text == "Send file to alice", "sending a file asks which");
        app.send(msg::Close{question_window});
        drain();
        ok(s.questions.empty(), "and closing that sends nothing");

        // ── right-click ──
        {
            const auto r = app.node_rect(node_id("ulist", 2));
            if (r) { app.window().click(r->center(), MouseButton::right); app.tick(); }
            ok(r && s.win.popup_at && s.win.popup.size() > 3, "a right click on a nick opens its menu");
            app.press_key(Key::escape);
        }

        // ── the chat: names once, the line under the pointer, right-clicks ──
        {
            ok(left_nick("@alice") == "alice" && left_nick("<bob>") == "bob" && left_nick("-carol-") == "carol" && left_nick("*").empty() && left_nick("-->").empty(),
               "the left of a line says who, or nobody");
            const auto at_line = [&](std::string_view t) {
                const auto& l = s.win.sess.chat.lines;
                for (std::size_t i = 0; i < l.size(); ++i) if (l[i].text.find(t) != std::string::npos) return static_cast<int>(i);
                return -1;
            };
            const int one = at_line("\tone"), two = at_line("\ttwo"), alice = at_line("morning everyone");
            const auto shapes = nx::kit::ui::detail::row_shapes(look(), s.win.sess.chat, -1);
            const auto shape = [&](int i) { return shapes[static_cast<std::size_t>(i)]; };
            ok(one >= 0 && two == one + 1 && shape(alice).name && !shape(two).name && shape(two).gap < shape(alice).gap, "two messages in a row name their sender once");
            nx_core_pref_set_int("text_group", 0);
            drain();
            ok(nx::kit::ui::detail::row_shapes(look(), s.win.sess.chat, -1)[static_cast<std::size_t>(two)].name, "text_group off names every line");
            nx_core_pref_set_int("text_group", 1);
            s.win.sess.chat.scroll.offset.y = 0;
            drain();
            const auto box = app.node_rect(node_id("chat"));
            const auto spot = [&](int i, float x) {
                const ChatState& ch = s.win.sess.chat;
                const auto k = static_cast<std::size_t>(i);
                return Vec2{box->min().x + x, box->min().y + ch.tops[k] + ch.body_dy[k] + ch.line_h / 2 - ch.scroll.offset.y};
            };
            app.window().move_to(spot(alice, s.win.sess.chat.text_x + 20));
            app.tick();
            app.tick();
            ok(s.win.sess.chat.hover_line == alice, "the line under the pointer is known");
            app.window().click(spot(alice, s.win.sess.chat.text_x - 20), MouseButton::right);
            app.tick();
            ok(s.win.popup_at && w().popup_for == Windows::nick && w().popup_text == "alice", "a right click on a name in the chat opens that person's menu");
            app.press_key(Key::escape);
            // a name in the chat is someone: it's a link, pointed at and clicked like one
            {
                using nx::kit::ui::link_nick;
                using nx::kit::ui::link_channel;
                const auto has = [&](int line, std::string what) {
                    return std::ranges::any_of(s.win.sess.chat.urls, [&](const auto& x) { return x.line == line && x.what == what; });
                };
                app.tick();
                ok(has(alice, std::string(1, link_nick) + "alice"), "the name beside a message is that person's");
                const Vec2 name = spot(alice, s.win.sess.chat.text_x - 20);
                app.window().move_to(name);
                app.tick();
                app.tick();
                ok(s.win.sess.chat.link_at(app.input().hovered()) != nullptr, "the pointer on it is on a link (a hand, and it's underlined)");
                app.window().click(name, MouseButton::left);
                app.tick();
                const auto& sel = s.win.sess.user_sel;
                ok(s.win.popup_at && w().popup_for == Windows::nick && w().popup_text == "alice" && sel.size() == 1
                   && s.win.sess.users[static_cast<std::size_t>(sel[0])].nick == "alice", "a click opens their menu and picks them in the user list");
                app.press_key(Key::escape);
                const std::size_t people = s.win.sess.users.size();
                const int row_was = sel.empty() ? -1 : sel[0];
                nx_core_command(s.cur, "recv :[aa]!a@h JOIN #nexchat");
                nx_core_command(s.cur, "recv :Aaron!a@h JOIN #nexchat");
                nx_core_command(s.cur, "recv :irc.test MODE #nexchat +oo [aa] Aaron");
                (void)until([&] { return s.win.sess.users.size() == people + 2 && !sel.empty() && sel[0] != row_was; });
                ok(sel.size() == 1 && sel[0] != row_was && s.win.sess.users[static_cast<std::size_t>(sel[0])].nick == "alice",
                   "who's picked stays so when others come in above them");
                nx_core_command(s.cur, "recv :[aa]!a@h PART #nexchat");
                nx_core_command(s.cur, "recv :Aaron!a@h PART #nexchat");
                (void)until([&] { return s.win.sess.users.size() == people; });
                const std::size_t had_ = s.win.sess.chat.lines.size();
                // (the view is where the lines above are: down to the new line and back, so they stay where they were)
                const float view_was = s.win.sess.chat.scroll.offset.y;
                nx_core_command(s.cur, "recv :bob!b@h PRIVMSG #nexchat :Carol: see #nexchat-dev, fixes #42 (ask @alice)");
                (void)until([&] { return at_line("fixes #42") >= 0; });
                s.win.sess.chat.scroll.offset.y = 1.0e9f;
                app.tick();
                app.tick();
                const int said = at_line("fixes #42");
                ok(said >= 0 && has(said, std::string(1, link_nick) + "Carol") && has(said, std::string(1, link_nick) + "alice"),
                   "someone named in what's said is too, whatever is around the name");
                ok(said >= 0 && has(said, std::string(1, link_channel) + "#nexchat-dev") && !has(said, std::string(1, link_channel) + "#42"),
                   "a channel named is a link to it; \"#42\" is a number");
                if (s.win.sess.chat.lines.size() > had_) nx_ui_clear(s.cur, -static_cast<int>(s.win.sess.chat.lines.size() - had_));
                app.tick();
                s.win.sess.chat.scroll.offset.y = view_was;
                app.tick();
                app.tick();
            }
            app.window().click(spot(alice, s.win.sess.chat.text_x + 20), MouseButton::right);
            app.tick();
            ok(s.win.popup_at && w().popup_for == Windows::chat && w().popup_text.ends_with("alice morning everyone"), "and one on a message can copy that line");
            app.press_key(Key::escape);

            // ── where rows end ──
            using nx::kit::ui::text_rows;
            const float cell = nx::kit::ui::chat_font().cell;
            const auto whole = [&](const std::string& t, float width) {        // nothing lost, nothing past the edge, no character cut
                const auto r = text_rows(t, width);
                std::string all;
                bool good = true;
                for (int k = 0; k < r.rows(); ++k) {
                    const int from = r.starts[static_cast<std::size_t>(k)];
                    std::string row{r.text(from, r.row_end(k))};
                    all += row;
                    int ink = r.row_end(k);
                    while (ink > from && r.text(ink - 1, ink) == " ") --ink;
                    good &= r.at(ink) - r.at(from) <= width + 0.1f && r.head[static_cast<std::size_t>(from)] != 0;
                }
                return good && all == t;
            };
            bool fits = true;
            for (const float cols : {10.0f, 17.0f, 33.0f, 80.0f})
                for (const char* t : {"plain words of several lengths and averyveryverylongone indeed", "\u3053\u3093\u306b\u3061\u306f\u3001\u4eca\u65e5\u306f\u65b0\u3057\u3044\u3002\u3068\u3066\u3082\u901f\u304f\u3066 mixed",
                                      "party \U0001F389\U0001F389\U0001F389\U0001F389\U0001F389\U0001F389 and \U0001F468\u200d\U0001F469\u200d\U0001F467 cafe\u0301", "\u0928\u092e\u0938\u094d\u0924\u0947 \u0926\u0941\u0928\u093f\u092f\u093e \u043f\u0440\u0438\u0432\u0435\u0442", "https://example.org/a/very/long/link/that/goes/on?and=on&on"})
                    fits &= whole(t, cols * cell);
            ok(fits, "kanji, emoji, accents and links wrap inside the column, and nothing is lost");
            const auto link = text_rows("https://example.org/first/second/third", 30 * cell);
            ok(link.rows() == 2 && link.text(0, link.row_end(0)).ends_with("/"), "a long link breaks after a slash");

            // ── Find ──
            ChatState& chat = s.win.sess.chat;
            app.press_key(Key::f, ctrl);
            app.type("MORNING");
            drain();
            ok(s.win.sess.search_open && chat.hits.size() >= 1 && chat.hits.back().from >= 0 && s.win.sess.input.text.empty(), "Ctrl+F finds as you type, in the bar under the chat");
            s.win.sess.search.match_case = true;
            drain();
            ok(chat.hits.empty() && s.win.sess.search.found == 0, "Match case is minded");
            s.win.sess.search.match_case = false;
            app.press_key(Key::enter);
            ok(chat.hit >= 0, "Return goes to one");
            app.press_key(Key::escape);
            drain();
            ok(!s.win.sess.search_open && chat.hits.empty(), "Escape closes it");
            app.type("x");
            ok(s.win.sess.input.text == "x", "and typing is for the channel again");
            app.press_key(Key::backspace);

            // ── Go To ──
            {
                const GotoState& go = s.win.go;
                const nx_key here = s.cur;
                const auto name = [&] { const Buffer* b = s.front(); return b != nullptr ? b->name : std::string{}; };
                app.press_key(Key::p, ctrl);
                ok(go.open && go.list.items.size() == s.rows.size() && go.list.items[static_cast<std::size_t>(go.list.selected)].name == name(), "Ctrl+P lists the tabs, on the one in front");
                app.press_key(Key::down);
                app.press_key(Key::up);
                app.press_key(Key::enter);
                ok(!go.open && s.cur == here, "Return there stays there");
                app.press_key(Key::p, ctrl);
                {   // as with many tabs, and the one in front far down
                    GotoList& l = s.win.go.list;
                    for (int i = 0; i < 40; ++i) l.items.push_back({.name = "#more" + std::to_string(i)});
                    l.selected = 30, l.center = true;
                    const auto seen = [&] {
                        app.tick();
                        app.tick();
                        const auto row = app.node_rect(node_id("go", static_cast<std::size_t>(l.selected))), area = app.node_rect(node_id("go-area"));
                        const float y = row ? row->min().y - l.scroll.offset.y : -1.0f;      // where it's laid out, less the scrolling
                        return row && area && ((row->min().y >= area->min().y - 1 && row->max().y <= area->max().y + 1)
                                               || (y >= area->min().y - 1 && y < area->max().y));
                    };
                    ok(seen() && l.scroll.offset.y > 0, "far down a long list, it's in view");
                    app.press_key(Key::page_down);
                    ok(l.selected > 31 && seen(), "Page Down goes on from there");
                    app.press_key(Key::up);
                    ok(seen(), "and so does Up");
                    app.press_key(Key::escape);
                }
                app.press_key(Key::p, ctrl);
                app.type("heid");
                app.tick();
                ok(!go.list.items.empty() && go.list.items[0].name == "heidi" && s.win.sess.input.text.empty(), "a few letters find one, and don't go in the input box");
                ok(app.node_rect(node_id("go", 0)).has_value() && app.node_rect(node_id("go-in")).has_value(), "it's drawn");
                app.press_key(Key::enter);
                ok(!go.open && name() == "heidi", "Return goes there");
                app.press_key(Key::p, ctrl);
                app.type("nexchat");
                app.tick();
                app.tick();
                if (const auto r = app.node_rect(node_id("go", 0))) app.window().click(r->center());
                app.tick();
                ok(!go.open && s.cur == here, "so does a click");
                ok(w().over_chat, "and the pointer is on the chat again");
                app.press_key(Key::p, ctrl);
                app.type("friends");
                ok(!go.list.items.empty() && go.list.items[0].name == "Friends List" && go.list.items[0].desc.starts_with("Window"), "menu items are found too");
                app.press_key(Key::enter);
                app.tick();
                ok(!go.open && tool(Tool::friends).open, "and done");
                tool_close(Tool::friends);
                app.press_key(Key::p, ctrl);
                app.type("/topic");
                ok(!go.list.items.empty() && go.list.items[0].name == "/topic", "and commands");
                app.press_key(Key::enter);
                ok(s.win.sess.input.text == "/topic " && s.win.sess.input.focused, "which wait in the input box for the rest");
                app.press_key(Key::a, ctrl);
                app.press_key(Key::backspace);
                app.press_key(Key::p, ctrl);
                app.type("qqzzqq");
                app.press_key(Key::enter);
                ok(go.open && go.list.items.empty() && s.cur == here, "Return on nothing found does nothing");
                app.press_key(Key::escape);
                drain();
                ok(!go.open && s.cur == here && s.win.sess.input.text.empty(), "Escape closes it");
            }

            // ── pictures linked to ──
            if (const char* site = std::getenv("NEXCHAT_TEST_PICTURES")) {
                const std::string base = site;
                const ViewerState& v = s.win.viewer;
                for (const char* n : {"still.webp", "moving.gif", "gone.png"})
                    nx_core_command(s.cur, ("recv :alice!a@h PRIVMSG #nexchat :look (" + base + n + ").").c_str());
                ok(until([&] { return has_line("gone.png"); }), "links to pictures come");
                const auto menu = nx::kit::ui::url_menu(base + "moving.gif", {}, is_picture(base + "moving.gif"));
                ok(std::ranges::any_of(menu, [](const MenuEntry& e) { return e.label == "View Image"; }) && !is_picture(base + "notes.txt"), "their menu has View Image, and only theirs");
                w().popup_for = Windows::link;
                w().popup_text = base + "moving.gif";
                (void)App::popup_action(MenuEntry{MenuEntry::item, "View Image"});
                ok(v.open && v.loading && v.count == 3 && v.at == 1, "it opens, among the others of the chat");
                ok(until([&] { return !v.loading; }) && v.trouble.empty() && v.w == 8 && v.h == 4 && v.frames == 2, "the picture is there: " + v.trouble);
                app.tick();
                ok(app.node_rect(node_id("view")).has_value() && app.node_rect(node_id("view-step", 1)).has_value(), "it's drawn");
                ok(viewer_wait() == std::chrono::milliseconds{200}, "and moves, as fast as it says");
                app.press_key(Key::space);
                ok(!viewer_wait(), "Space stops it");
                {   // what's on the screen: all red, then blue on its left half
                    const auto colour = [&](float x) {
                        const auto r = app.node_rect(node_id("view", 1));
                        const auto p = r ? app.window().pixel({r->min().x + x, r->center().y}) : Color<Srgb>{};
                        return p.c0 > 0.8f && p.c2 < 0.2f ? 'r' : p.c2 > 0.8f && p.c0 < 0.2f ? 'b' : '?';
                    };
                    const auto next = [&] { app.send(msg::Film{}); app.tick(); app.tick(); };
                    for (int n = 0; n < 2 && colour(2) != 'r'; ++n) next();
                    ok(colour(2) == 'r' && colour(6) == 'r', "its first frame is on the screen");
                    next();
                    ok(colour(2) == 'b' && colour(6) == 'r', "and then its second");
                }
                app.type("abc");
                ok(s.win.sess.input.text.empty(), "what's typed doesn't go in the input box behind it");
                app.press_key(Key::right);
                ok(v.at == 2 && until([&] { return !v.loading; }) && v.w == 0 && !v.trouble.empty(), "Right goes to the next, which says why there's none");
                app.press_key(Key::right);
                ok(v.at == 2, "and is the last");
                app.press_key(Key::left);
                app.press_key(Key::left);
                ok(v.at == 0 && until([&] { return !v.loading; }) && v.at == 0 && v.url.ends_with("still.webp") && !viewer_wait(), "two quick steps back end on the first");
                app.press_key(Key::escape);
                ok(!v.open && s.win.sess.input.text.empty(), "Escape closes it");
                viewer_open(base + "moving.gif");
                viewer_close();
                answered();
                ok(!v.open && !viewer_wait(), "one that's closed before it comes stays closed");

                // a click on the link itself
                nx_core_command(s.cur, ("recv :alice!a@h PRIVMSG #nexchat :and " + base + "page.png").c_str());
                ok(until([&] { return has_line("page.png"); }), "another link comes");
                s.win.sess.chat.scroll.offset.y = 1.0e9f;
                drain();
                const auto link = [&](const std::string& name) {
                    const auto& urls = s.win.sess.chat.urls;
                    const auto it = std::ranges::find(urls, base + name, &ChatLink::what);
                    return it == urls.end() ? std::uint64_t{0} : it->node;
                };
                const auto click_on = [&](std::uint64_t node) {
                    const auto r = app.node_rect(node);
                    if (!r) return false;
                    app.window().move_to(r->center());
                    app.tick();
                    app.window().click(r->center());
                    app.tick();
                    return true;
                };
                const auto browser = [&](const std::string& name) {
                    const char* to = std::getenv("NEXCHAT_TEST_OPENED");
                    std::ifstream in{to ? to : ""};
                    const std::string all{std::istreambuf_iterator<char>{in}, {}};
                    return all.find(base + name + "\n") != all.npos;
                };
                ok(click_on(link("moving.gif")) && v.open && v.url == base + "moving.gif", "a click on a picture's link shows it");
                app.send(msg::Click{node_id("view"), 2, false, {}});
                ok(v.open, "a second click right after it doesn't close it");
                ok(until([&] { return !v.loading; }) && v.w == 8 && !browser("moving.gif"), "here, not in the browser");
                app.tick();
                ok(click_on(node_id("view-do", 0)) && v.paused && click_on(node_id("view-do", 0)) && !v.paused, "Pause and Play");
                ok(click_on(node_id("view", 1)) && v.open && v.zoom == 2, "a click on the picture is a closer look");
                app.tick();
                ok(click_on(node_id("view", 1)) && v.open && v.zoom == 0, "and another goes back");
                app.send(msg::Wheel{node_id("view", 1), {0, 50}});
                ok(v.zoom > 1.1f && v.zoom < 1.4f, "the wheel zooms");
                app.type("0");
                app.tick();
                {
                    const auto r = app.node_rect(node_id("view", 1));
                    const Vec2 at = r ? r->center() : Vec2{};
                    app.window().move_to(at);
                    for (int i = 0; i < 100; ++i) { app.window().scroll(at, {0, 1}, true); app.tick(); }
                    ok(v.zoom > 1.4f && v.zoom < 1.6f, "a trackpad zooms, however slowly");
                }
                app.type("0");
                ok(v.zoom == 0, "0 has all of it again");
                app.type("+");
                ok(v.zoom == 1.25f, "+ zooms, whatever key it's on");
                app.type("-");
                ok(v.zoom == 0, "and - goes back");
                ok(click_on(node_id("view-do", 2)) && v.copied, "Copy Link says it did");
                {
                    const std::string to = std::string{std::getenv("NEXCHAT_TEST_OPENED") ? std::getenv("NEXCHAT_TEST_OPENED") : ""} + ".gif";
                    ok(nx::media::saver(v.url)(to) && std::filesystem::file_size(to) == 96, "what's saved is the file as it came");
                }
                app.window().click({4, 4});
                app.tick();
                ok(!v.open, "a click beside it closes it");
#if !defined(_WIN32) && !defined(__APPLE__)       // they'd open their real one
                app.send(msg::Click{link("moving.gif"), 1, false, {}, ctrl});
                ok(!v.open && until([&] { return browser("moving.gif"); }), "Ctrl+click is the browser");
                drain();
                ok(click_on(link("page.png")) && until([&] { return !v.open; }) && until([&] { return browser("page.png"); }), "and so is what turns out to be a page");
#endif
                {   // one that's bigger than the window, with the wheel itself: what's drawn is what counts
                    viewer_open(base + "big.gif");
                    app.send(msg::Line{});
                    ok(until([&] { return !v.loading; }) && v.w == 3000 && v.h == 2000, "a big picture comes");
                    app.tick();
                    const auto drawn = [&] { app.tick(); app.tick(); return app.node_rect(node_id("view", 1)).value_or(Rect{}); };
                    const auto sharp = [&](const Rect& r) { const auto f = viewer_frame(); return f && static_cast<float>(f->image.get().width) > r.size.x * 0.97f && static_cast<float>(f->image.get().width) < r.size.x * 2.1f; };
                    const Rect all = drawn();
                    ok(all.size.x > 300 && all.size.x < 3000 && sharp(all), "all of it is in the window");
                    const Vec2 at{all.min().x + all.size.x * 0.25f, all.min().y + all.size.y * 0.3f};
                    const auto share = [&](const Rect& r) { return Vec2{(at.x - r.min().x) / r.size.x, (at.y - r.min().y) / r.size.y}; };
                    const auto wheel = [&](int n, float by) { for (int i = 0; i < n; ++i) { app.window().scroll(at, {0, by}); app.tick(); } return drawn(); };
                    app.window().move_to(at);
                    app.tick();
                    const Rect one = wheel(1, 53);
                    ok(one.size.x > all.size.x * 1.2f && one.size.x < all.size.x * 1.3f, "a notch of the wheel makes it a quarter bigger");
                    const Rect more = wheel(5, 53);
                    ok(more.size.x > all.size.x * 3 && std::abs(share(more).x - 0.25f) * more.size.x < 4 && std::abs(share(more).y - 0.3f) * more.size.y < 4, "and more of them, at the pointer");
                    ok(until([&] { return sharp(drawn()); }), "with all the pixels there are");
                    const Rect back = wheel(8, -53);
                    ok(v.zoom == 0 && back == all && sharp(back), "back out it's as it was, and as sharp");
                    app.type("1");
                    const Rect own = drawn();
                    ok(own.size.x == 3000 && std::abs(own.center().x - w().size.x / 2) <= 1 && std::abs(own.center().y - all.center().y) <= 1, "1 is its own size, from the middle");
                    app.type("0");
                    ok(drawn() == all && click_on(node_id("view", 1)) && drawn().size.x == 3000, "and so is a click");
                    viewer_close();
                    ok(w().over_chat, "closed, the pointer is on the chat again");
                }
                {   // zooming: what's under the pointer stays there, and the edge stays outside
                    ViewerState big{.w = 4000, .h = 3000};
                    const Vec2 win{1000, 800}, at{300, 200};
                    const auto under = [&] { const ViewerPlace p = viewer_place(big, win, 15); return Vec2{(at.x - p.x) / p.k, (at.y - p.y) / p.k}; };
                    const Vec2 was = under();
                    viewer_zoom(big, 1, at, win, 15);
                    ok(std::abs(under().x - was.x) < 3 && std::abs(under().y - was.y) < 3, "what's under the pointer stays there");
                    big.spot = {1.0e6f, -1.0e6f};
                    const ViewerPlace p = viewer_place(big, win, 15);
                    ok(p.x == 0 && std::abs(p.y + p.h - (win.y - viewer_foot(15))) <= 1, "and it can't be dragged away");
                    viewer_zoom(big, 0, at, win, 15);
                    ok(big.zoom == 0 && viewer_place(big, win, 15).w < win.x, "all the way out is all of it");
                    // a tall one, from near its side: notch by notch, where it has to be in the middle first
                    big = {.w = 3000, .h = 4000};
                    const Vec2 side{380, 300};
                    const auto there = [&] { const ViewerPlace p = viewer_place(big, win, 15); return Vec2{(side.x - p.x) / p.k, (side.y - p.y) / p.k}; };
                    const Vec2 began = there();
                    const auto notches = [&](int n, float by) { for (int i = 0; i < n; ++i) viewer_zoom(big, viewer_place(big, win, 15).k * by, side, win, 15); };
                    notches(12, 1.25f);
                    const Vec2 near = there();
                    ok(big.zoom > 2 && std::abs(near.x - began.x) * big.zoom < 1 && std::abs(near.y - began.y) * big.zoom < 1, "notch by notch, it ends at what the pointer is on");
                    notches(6, 0.8f);
                    notches(6, 1.25f);
                    ok(std::abs(there().x - near.x) * big.zoom < 1 && std::abs(there().y - near.y) * big.zoom < 1, "and out and in again is the same place");
                }
                drain();
            }

            // ── Reply, from the line itself ──
            nx_core_command(s.cur, "recv @msgid=zz9 :alice!a@h PRIVMSG #nexchat :answer me from here");
            ok(until([&] { return at_line("answer me from here") >= 0; }), "a message with an id comes");
            app.tick();
            const int ask_line = at_line("answer me from here");
            chat.show_line = ask_line;
            app.tick();
            app.tick();
            app.window().move_to({spot(ask_line, 0).x + chat.text_x + 20, box->min().y + chat.tops[static_cast<std::size_t>(ask_line)] + chat.body_dy[static_cast<std::size_t>(ask_line)] + 4 - std::min(chat.scroll.offset.y, chat.scroll.max_offset.y)});
            app.tick();
            app.tick();
            ok(chat.hover_line == ask_line && chat.can_reply, "the line under the pointer can be answered");
            const auto button_ = app.node_rect(node_id("chat", 3));
            if (button_) { app.window().move_to(button_->center()); app.tick(); app.window().click(button_->center()); app.tick(); }
            ok(button_ && s.front()->reply_to == "zz9" && s.win.sess.reply_open, "its Reply button begins the answer");
            app.press_key(Key::escape);
            ok(s.front()->reply_to.empty(), "Escape gives that up");

            // ── reactions: on the message they're for ──
            const auto asked = [&] { const int i = at_line("answer me from here"); return i >= 0 ? chat.lines[static_cast<std::size_t>(i)] : ChatLine{}; };
            nx_core_command(s.cur, "recv @+draft/react=\xF0\x9F\x91\x8D;+draft/reply=zz9 :bob!b@h TAGMSG #nexchat");
            answered();
            ok(asked().react_at != std::string::npos && asked().text.ends_with("\xF0\x9F\x91\x8D bob\x0f"), "a reaction is shown after its message, with who");
            ok(line_msgid(at_line("answer me from here")) == "zz9", "which can still be answered");
            nx_core_react(s.cur, "zz9", "\xF0\x9F\x8E\x89");
            answered();
            ok(asked().text.find("\xF0\x9F\x8E\x89 tester") != std::string::npos && asked().text.find("\xF0\x9F\x91\x8D bob") != std::string::npos, "React puts yours next to it");
            nx_core_react(s.cur, "zz9", "\xF0\x9F\x8E\x89");
            nx_core_command(s.cur, "recv @+draft/unreact=\xF0\x9F\x91\x8D;+draft/reply=zz9 :bob!b@h TAGMSG #nexchat");
            answered();
            ok(asked().react_at == std::string::npos && asked().text.ends_with("answer me from here"), "taken back, the line is as it was");

            // ── who says it's a bot is one in the user list ──
            {
                const auto bots = [&] { std::string who; for (const User& u : s.win.sess.users) if (u.bot) who += u.nick + ' '; return who; };
                const std::size_t had = chat.lines.size();
                nx_core_command(s.cur, "recv @bot :oscar!o@h PRIVMSG #nexchat :beep, build 42 passed");
                ok(until([&] { return bots() == "oscar "; }), "a sender with the bot tag is marked a bot in the user list");
                {
                    app.tick();
                    const int beep = at_line("beep, build 42 passed");
                    const ChatLine* l = beep >= 0 ? &chat.lines[static_cast<std::size_t>(beep)] : nullptr;
                    ok(l != nullptr && l->who == "oscar" && strip_irc(split_tab(l->text).left).ends_with("oscar bot"),
                       "and next to what it says: \"oscar bot\", still oscar's line");
                }
                // the name someone gave themselves follows their nick in the list (draft/metadata-2)
                {
                    const auto shown = [&] { for (const User& u : s.win.sess.users) if (u.nick == "bob") return u.display; return std::string{"?"}; };
                    nx_core_command(s.cur, "recv :fake METADATA bob display-name * :\x02" "Bob\x02 the Builder");
                    ok(until([&] { return shown() == "Bob the Builder"; }), "a display name is in the user list, without its codes");
                    ok(std::string_view{nx_core_user_meta(s.cur, "BOB", "display-name")} == "Bob the Builder", "and known under the nick in any case");
                    nx_core_command(s.cur, "recv :fake METADATA bob display-name * :");
                    ok(until([&] { return shown().empty(); }), "taken back, it's gone");
                }
                // its flag in WHO says so too, where the server names one (BOT=B)
                nx_core_command(s.cur, "recv :fake 005 tester BOT=B :are supported by this server");
                nx_core_command(s.cur, "recv :fake 352 tester #nexchat j h fake judy HB :0 Judy");
                nx_core_command(s.cur, "recv :fake 352 tester #nexchat e h fake erin H :0 Erin");
                nx_core_command(s.cur, "recv :fake 315 tester #nexchat :End of /WHO list.");
                ok(until([&] { return bots().find("judy ") != std::string::npos; }) && bots().find("erin") == std::string::npos, "and one WHO flags as a bot");
                // the line it took goes again: what follows counts lines
                app.tick();
                if (chat.lines.size() > had) nx_ui_clear(s.cur, -static_cast<int>(chat.lines.size() - had));
                app.tick();
            }

            // ── history with what happened in it (draft/event-playback) ──
            {
                const auto here = [&](std::string_view n) { return std::ranges::any_of(s.win.sess.users, [&](const User& u) { return u.nick == n; }); };
                const std::size_t had = chat.lines.size(), people = s.win.sess.users.size();
                // what's asked of the server here isn't what the end of the test waits for
                nx_core_pref_set_int("net_throttle", 0);
                nx_core_command(s.cur, "recv :srv CAP me ACK :batch draft/chathistory");
                nx_core_command(s.cur, "recv :srv BATCH +ev chathistory #nexchat");
                nx_core_command(s.cur, "recv @batch=ev;time=2026-01-03T10:00:00.000Z :ghost!g@h JOIN #nexchat");
                nx_core_command(s.cur, "recv @batch=ev;time=2026-01-03T10:01:00.000Z;msgid=ev1 :ghost!g@h PRIVMSG #nexchat :said back then");
                nx_core_command(s.cur, "recv @batch=ev;time=2026-01-03T10:02:00.000Z;+draft/react=\xF0\x9F\x91\x8D;+draft/reply=ev1 :bob!b@h TAGMSG #nexchat");
                nx_core_command(s.cur, "recv @batch=ev;time=2026-01-03T10:03:00.000Z :alice!a@h KICK #nexchat bob :then");
                nx_core_command(s.cur, "recv :srv BATCH -ev");
                answered();
                const int then = at_line("said back then");
                ok(then >= 0 && chat.lines[static_cast<std::size_t>(then)].text.ends_with("\xF0\x9F\x91\x8D bob\x0f"), "a reaction that comes with the history is on its message");
                ok(has_line("ghost") && has_line("kicked") && s.win.sess.users.size() == people && !here("ghost") && here("bob"),
                   "who joined and was kicked back then is said, and isn't who's here now");
                app.tick();
                if (chat.lines.size() > had) nx_ui_clear(s.cur, -static_cast<int>(chat.lines.size() - had));

                // a page of older lines goes on top when it's all here: so does what's on them
                Buffer& b = *s.front();
                const bool asked_older = nx_core_history_older(s.cur, 1000) != 0;
                nx_core_command(s.cur, "recv :srv BATCH +od chathistory #nexchat");
                nx_core_command(s.cur, "recv @batch=od;time=2001-01-03T10:00:10.000Z :walker!w@h JOIN #nexchat");
                nx_core_command(s.cur, "recv @batch=od;time=2001-01-03T10:00:20.000Z :runner!r@h JOIN #nexchat");
                nx_core_command(s.cur, "recv @batch=od;time=2001-01-03T10:00:30.000Z :sitter!s@h PART #nexchat :off");
                nx_core_command(s.cur, "recv @batch=od;time=2001-01-03T10:01:00.000Z;msgid=od1 :ghost!g@h PRIVMSG #nexchat :older and liked");
                nx_core_command(s.cur, "recv @batch=od;time=2001-01-03T10:02:00.000Z;+draft/react=\xF0\x9F\x8E\x89;+draft/reply=od1 :bob!b@h TAGMSG #nexchat");
                nx_core_command(s.cur, "recv @batch=od;time=2001-01-03T10:03:00.000Z :loner!l@h JOIN #nexchat");
                nx_core_command(s.cur, "recv :srv BATCH -od");
                answered();
                const int liked = at_line("older and liked");
                ok(asked_older && liked >= 0 && liked < 3 && chat.lines[static_cast<std::size_t>(liked)].text.ends_with("\xF0\x9F\x8E\x89 bob\x0f"),
                   "a reaction to a line of an older page is on it once the page is in");
                {
                    const int run = at_line("walker, runner joined");
                    ok(run >= 0 && run < liked && strip_irc(chat.lines[static_cast<std::size_t>(run)].text).find("sitter left") != std::string::npos
                       && !has_line("walker (") && !has_line("runner ("),
                       "joins and parts one after another in an older page are one line there too");
                    const int alone = at_line("loner");
                    ok(alone > liked && strip_irc(chat.lines[static_cast<std::size_t>(alone)].text).find("has joined") != std::string::npos,
                       "and one alone is said in full, in its place");
                }
                if (chat.lines.size() > had) nx_ui_clear(s.cur, static_cast<int>(chat.lines.size() - had));

                // the server says no: nothing is waited for
                b.older_none = false;
                b.older_asked = nx_core_history_older(s.cur, 900) != 0;
                nx_core_command(s.cur, "recv :srv FAIL CHATHISTORY INVALID_TARGET BEFORE #nexchat :not for you");
                answered();
                ok(!b.older_asked && b.older_none, "history the server refuses isn't waited for");
                b.older_none = false;
                nx_core_command(s.cur, "recv :srv CAP me ACK :-batch -draft/chathistory");
                nx_core_pref_set_int("net_throttle", 1);
                app.tick();
                if (chat.lines.size() > had) nx_ui_clear(s.cur, -static_cast<int>(chat.lines.size() - had));
                app.tick();
            }

            // ── while you're in another program ──
            app.send(msg::Focus{false});
            chat.marker_after = -1;
            s.print(*s.front(), "bob\tsaid while you were away", std::time(nullptr), NX_LINE_MSG);
            s.print(*s.front(), "bob\tand more", std::time(nullptr), NX_LINE_MSG);
            const int gone = static_cast<int>(chat.lines.size()) - 3;
            app.send(msg::Focus{true});
            app.tick();
            ok(chat.marker_after == gone, "the marker line is where you left, and what follows doesn't move it");

            // ── a paste waits for Return ──
            InputState& box_ = s.win.sess.input;
            const auto pasted = [&](const char* t) { app.send(msg::Pasted{0, t}); app.tick(); };
            pasted("paste one\r\n/quit two\npaste three\n");
            ok(box_.text == "paste one\n/quit two\npaste three" && !has_line("paste one"), "a paste of several lines waits in the input box");
            ok(box_.rows.size() == 3 && box_.row_h > 0 && app.node_rect(node_id("input"))->size.y > 2.5f * box_.row_h, "each on a row of its own");
            app.press_key(Key::up);
            ok(box_.row_of(box_.caret_at()) == 1, "Up goes to the row above");
            app.press_key(Key::enter, Mods{.shift = true});
            ok(box_.rows.size() == 4 && std::ranges::count(box_.text, '\n') == 3, "Shift+Return adds a line");
            app.press_key(Key::z, ctrl);
            ok(std::ranges::count(box_.text, '\n') == 2, "Undo takes it back");
            app.press_key(Key::enter);
            ok(until([&] { return has_line("paste three"); }) && has_line("paste one") && has_line("/quit two") && box_.text.empty(), "Return sends them, and a later line isn't a command");
            pasted("m1\nm2\nm3\nm4\nm5\nm6\nm7\nm8\nm9\nm10");
            app.press_key(Key::enter);
            app.tick();
            ok(!s.questions.empty() && !has_line("m1") && !box_.text.empty(), "many lines are asked about first");
            answer(false);
            ok(box_.text.starts_with("m1\n") && !has_line("m1"), "and No leaves them where they are");
            app.press_key(Key::a, ctrl);
            app.press_key(Key::backspace);

            // ── an input method ──
            app.type("a");
            app.window().compose("\u3053\u3093");
            app.tick();
            ok(box_.text == "a" && box_.compose == "\u3053\u3093", "what an input method is working on is shown, but isn't text yet");
            app.window().commit("\u4eca");
            app.tick();
            ok(box_.text == "a\u4eca" && box_.compose.empty(), "and what it settles on is");
            ok(app.window().text_input_active() && app.window().text_input_caret().origin.x > app.node_rect(node_id("input"))->origin.x + 8, "it knows where the caret is, for its list of candidates");
            app.press_key(Key::a, ctrl);
            app.press_key(Key::backspace);

            // ── on its way ──
            nx_core_command(s.cur, "recv :srv CAP me ACK :echo-message");
            app.type("is this thing on");
            app.press_key(Key::enter);
            app.tick();
            ok(chat.ghosts == 1 && chat.lines.back().sending && last().find("is this thing on") != std::string::npos, "what you said shows at once, as being sent");
            nx_core_command(s.cur, "recv :alice!a@h PRIVMSG #nexchat :something else");
            drain();
            ok(chat.ghosts == 1 && last().find("is this thing on") != std::string::npos, "and stays last until the server has it");
            nx_core_command(s.cur, ("recv :" + s.win.sess.input.nick + "!u@h PRIVMSG #nexchat :is this thing on").c_str());
            drain();
            ok(chat.ghosts == 0 && !chat.lines.back().sending && last().find("is this thing on") != std::string::npos
               && std::ranges::count_if(chat.lines, [](const ChatLine& l) { return l.text.find("is this thing on") != std::string::npos; }) == 1, "then it's an ordinary line, once");
            nx_core_command(s.cur, "recv :srv CAP me ACK :-echo-message");

            // ── a long scrollback ──
            Buffer& home = *s.front();
            for (int i = 0; i < 4000; ++i) s.print(home, "\00319who" + std::to_string(i % 7) + "\017\tline " + std::to_string(i) + " with enough words in it to need a second row in a window as wide as this one is, https://example.org/" + std::to_string(i), std::time(nullptr), NX_LINE_MSG);
            drain();
            app.tick();
            const auto top_line = [&] { return chat.lines[static_cast<std::size_t>(chat.line_at(chat.scroll.offset.y))].text; };
            chat.scroll.offset.y = chat.scroll.max_offset.y / 2;
            app.tick();
            const std::string reading = top_line();
            for (int i = 0; i < 50; ++i) nx_ui_print_older(s.cur, "old\tan older line, long enough to be on two rows when the window isn't very wide, as this one isn't", 1000 + i, 0);
            nx_ui_older_done(s.cur, 50);
            app.tick();
            app.tick();
            ok(top_line() == reading, "history loaded above leaves the line being read where it is");
            {
                const auto olds = [&] { return std::ranges::count_if(chat.lines, [](const ChatLine& l) { return l.text.starts_with("old\tan older"); }); };
                ok(chat.lines.front().day && olds() == 50, "older history begins with its day");
                for (int i = 0; i < 5; ++i) nx_ui_print_older(s.cur, "old\tan older one still", 900 + i, 0);
                nx_ui_older_done(s.cur, 5);
                ok(chat.lines[0].day && !chat.lines[1].day && std::ranges::count_if(chat.lines, [](const ChatLine& l) { return l.day; }) == 2,
                   "a second page of the same day says it once");
                ok(home.stamps.size() == chat.lines.size(), "every line has its time");
                const int max = nx_core_pref_int("text_max_lines");
                // just past the limit, but for the lines that were asked for
                nx_core_pref_set_int("text_max_lines", static_cast<int>(chat.lines.size() * 10 / 11) - 10);
                s.print(home, "new\tone more", std::time(nullptr), NX_LINE_MSG);
                ok(olds() == 55, "and a new message doesn't push it out again");
                nx_core_pref_set_int("text_max_lines", max);
                app.tick();
                app.tick();
                ok(top_line() == reading, "nor move the line being read");
            }
            nx_core_pref_set_int("text_zoom", 130);
            drain();
            app.tick();
            ok(top_line() == reading, "so does a larger font");
            nx_core_pref_set_int("text_zoom", 100);
            drain();
            app.tick();
            const float was = chat.scroll.offset.y;
            for (int i = 0; i < 1500; ++i) s.print(home, "new\tcoming in below", std::time(nullptr), NX_LINE_MSG);
            app.tick();
            ok(top_line() == reading && chat.scroll.offset.y != was, "and old lines dropped at the top");
            // unread lines that begin above the view
            chat.marker_after = static_cast<int>(chat.lines.size()) - 400;
            chat.unread = true;
            chat.scroll = {};                // as in a tab that hasn't been drawn yet
            chat.scroll.offset.y = 1.0e9f;
            app.tick();
            app.tick();
            const auto up = app.node_rect(node_id("chat", 2));
            ok(up.has_value(), "unread lines above the view are pointed to");
            if (up) { app.window().click(up->center()); app.tick(); app.tick(); }
            const float mark = chat.tops[static_cast<std::size_t>(chat.marker_after)] - chat.scroll.offset.y;
            ok(mark >= 0 && mark < chat.scroll.viewport.y && !chat.unread, "and a click goes to the first of them");
            chat.scroll.offset.y = chat.scroll.max_offset.y / 2;
            app.tick();
            // held past the edge, the selection scrolls by itself
            app.window().move_to({box->min().x + 300, box->min().y + 60});
            app.send(msg::Press{node_id("chat"), 1, false, {300, 60}});
            app.send(msg::Drag{node_id("chat"), {300, -40}, {}});
            const float held = chat.scroll.offset.y;
            for (int i = 0; i < 5; ++i) app.send(msg::Scroll{});
            ok(chat.scroll.offset.y < held - 50 && chat.has_selection(), "a selection held past the edge goes on scrolling");
            app.send(msg::Released{});
            ok(!w().drag_past, "until it's let go");
            chat_select::clear(chat);
            const auto from = std::chrono::steady_clock::now();
            for (int i = 0; i < 20; ++i) { chat.scroll.scroll_by({0, 30}); app.send(msg::Line{}); app.tick(); }
            const double frame = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count() / 20;
            std::printf("     (a frame while scrolling %zu lines: %.1f ms)\n", chat.lines.size(), frame);
            ok(frame < 100, "scrolling a full scrollback is quick");
            nx_core_command(s.cur, "clear");
            drain();
        }

        // ── tabs along the bottom ──
        {
            const int layout_was = pref("gui_tab_layout"), pos_was = pref("gui_tab_pos");
            const nx_key home = s.cur;
            nx_core_pref_set_int("gui_tab_layout", 0);
            nx_core_pref_set_int("gui_tab_pos", 6);
            constexpr int many = 24;
            for (int i = 0; i < many; ++i) nx_core_command(home, ("query -nofocus somebody" + std::to_string(i)).c_str());
            drain();
            const auto press = [&](std::uint64_t node) {
                const auto r = app.node_rect(node);
                if (!r) return false;
                app.window().click(r->center(), MouseButton::left);
                app.tick();
                drain();
                return true;
            };
            const std::size_t tabs = s.win.chans.size();
            ok(tabs > many && app.node_rect(node_id("tabctl", 1)).has_value(), "more tabs than fit get arrows");
            show_row(static_cast<int>(tabs) - 1);
            drain();
            const auto strip = app.node_rect(node_id("tab-area")), tab = app.node_rect(node_id("tab", tabs - 1));
            ok(strip && tab && tab->center().x > strip->min().x && tab->center().x < strip->max().x, "the tab you go to is in view");
            const float at = s.win.tab_scroll.offset.x;
            ok(press(node_id("tabctl", 0)) && s.win.tab_scroll.offset.x < at, "the arrow goes back along the tabs");
            ok(press(node_id("tabctl", 2)) && s.win.chans.size() == tabs - 1, "the strip's X closes the tab you're in");
            std::vector<nx_key> extra;
            for (const auto& [k, b] : s.bufs) if (b->name.starts_with("somebody")) extra.push_back(k);
            for (const nx_key k : extra) nx_core_close(k);
            nx_core_pref_set_int("gui_tab_layout", layout_was);
            nx_core_pref_set_int("gui_tab_pos", pos_was);
            s.show(home, true);
            drain();
        }

        // ── Preferences > Channel switcher and User list: each choice puts it where it says ──
        {
            const int layout_was = pref("gui_tab_layout"), pos_was = pref("gui_tab_pos"), ul_was = pref("gui_ulist_pos");
            const auto choose = [&](const char* conf, const char* choice) {
                const int v = prefs_menu_value(conf, choice);
                if (v >= 0) nx_core_pref_set_int(conf, v);
                app.tick();
                drain();
                return v;
            };
            const auto mid = [&] { const auto r = app.node_rect(node_id("input")); return r ? r->center() : Vec2{-1, -1}; };
            const auto where = [&](std::uint64_t node) { return app.node_rect(node); };
            ok(choose("gui_tab_layout", "Tree") == 2 && s.win.menu.tree, "Switcher type: Tree");
            ok(choose("gui_tab_pos", "Left (upper)") == 1, "\"Left (upper)\" is 1, as hexchat.conf has it");
            auto row = where(node_id("tree-row", 0));
            ok(mid().x > 0 && row && row->center().x < mid().x, "the tree on the left is left of the chat");
            ok(choose("gui_tab_pos", "Right (lower)") == 4, "\"Right (lower)\" is 4");
            row = where(node_id("tree-row", 0));
            ok(row && row->center().x > mid().x, "on the right it's right of it");
            ok(choose("gui_tab_pos", "Top") == 5, "\"Top\" is 5");
            auto tab = where(node_id("tab", 0));
            ok(tab && !where(node_id("tree-row", 0)) && tab->center().y < mid().y, "at the top the channels are tabs above the chat");
            ok(choose("gui_tab_pos", "Bottom") == 6, "\"Bottom\" is 6");
            tab = where(node_id("tab", 0));
            ok(tab && tab->center().y > mid().y - 60 && tab->center().y > 200, "at the bottom they're under it");
            ok(choose("gui_tab_pos", "Hidden") == 7 && !where(node_id("tab", 0)) && !where(node_id("tree-row", 0)), "Hidden: no switcher");
            choose("gui_tab_pos", "Left (upper)");
            ok(choose("gui_tab_layout", "Tabs") == 0 && !s.win.menu.tree && where(node_id("tab", 0)) && !where(node_id("tree-row", 0)),
               "Switcher type: Tabs, down the left");
            // the user list
            ok(choose("gui_ulist_pos", "Left (lower)") == 2, "User list at \"Left (lower)\" is 2");
            auto who = where(node_id("ulist", 0));
            ok(who && who->center().x < mid().x, "and it is on the left");
            ok(choose("gui_ulist_pos", "Right (upper)") == 3, "\"Right (upper)\" is 3");
            who = where(node_id("ulist", 0));
            ok(who && who->center().x > mid().x, "and it is on the right");
            // typed, as /set does it
            nx_core_command(s.cur, "set -quiet gui_tab_pos 6");
            app.tick();
            drain();
            ok(s.prefs.tab_pos == 6, "/set gui_tab_pos moves it at once too");
            // F9's command
            const bool bar = s.win.menu.menubar;
            nx_core_command(s.cur, "gui menu toggle");
            answered();
            drain();
            const bool gone = s.win.menu.menubar != bar;
            nx_core_command(s.cur, "gui menu toggle");
            answered();
            drain();
            ok(gone && s.win.menu.menubar == bar, "/gui menu toggle (F9) hides the menu bar and brings it back");
            // View > Channel Switcher, with tabs along the bottom (they stayed tabs, and the menu said Tree)
            const auto pick = [&](const char* l) { (void)App::action(l, 1); answered(); drain(); };
            pick("Tree");
            row = where(node_id("tree-row", 0));
            ok(s.win.menu.tree && row && row->center().x < mid().x && !where(node_id("tab", 0)) && pref("gui_tab_pos") == 2,
               "View > Channel Switcher > Tree, from tabs at the bottom: a tree on the left");
            pick("Tabs");
            tab = where(node_id("tab", 0));
            ok(!s.win.menu.tree && tab && tab->center().y > mid().y - 60 && !where(node_id("tree-row", 0)) && pref("gui_tab_pos") == 6,
               "and Tabs: back along the bottom");
            pick("Tree");
            ok(choose("gui_tab_pos", "Top") == 5 && !s.win.menu.tree && pref("gui_tab_layout") == 0, "Top for a tree makes it tabs, and the menu says so");
            nx_core_pref_set_int("gui_tab_layout", layout_was);
            nx_core_pref_set_int("gui_tab_pos", pos_was);
            nx_core_pref_set_int("gui_ulist_pos", ul_was);
            app.tick();
            drain();
        }

        // ── the window's font and the chat's are two ──
        {
            const std::string chat_was = pref_str("text_font");
            const float ui_was = look().ui_size, text_was = look().text_size;
            const std::string own = nx::kit::app::default_ui_font();
            std::string other;
            for (const std::string& f : nx::kit::app::ui_font_families()) if (f != own && f != nx::kit::app::default_chat_font()) { other = f; break; }
            if (!other.empty()) {
                nx_core_pref_set_str("gui_font", (other + " 12").c_str());
                app.tick();
                drain();
                ok(nx::kit::app::ui_font_now() == other && look().ui_size == 16.0f, "gui_font \"" + other + " 12\" is the window's font, 16px");
                ok(look().text_size == text_was && pref_str("text_font") == chat_was, "and the chat keeps its own");
                ok(fonts()->family_name(FontFamily::ui) == other && fonts()->family_name(FontFamily::mono) != other, "two families in the stack");
                nx_core_pref_set_str("gui_font", "No Such Family 11");
                app.tick();
                drain();
                ok(nx::kit::app::ui_font_now().empty() && look().ui_size == 15.0f, "a family that isn't installed: the system's, at the size asked");
                nx_core_pref_set_str("gui_font", "");
                app.tick();
                drain();
                ok(nx::kit::app::ui_font_now().empty() && look().ui_size == ui_was, "none chosen: the system's again");
            }
            // who's here and the channels are in the window's font, unless they're to look like the chat
            ok(pref("gui_ulist_chatfont") == 0 && look().list_family() == FontFamily::ui && look().list_font() == look().ui_size,
               "the lists are in the window's font");
            nx_core_pref_set_int("gui_ulist_chatfont", 1);
            drain();
            ok(look().list_family() == FontFamily::mono && look().list_font() == look().text_size, "or, asked to, in the chat's");
            nx_core_pref_set_int("gui_ulist_chatfont", 0);
            drain();
        }

        // ── looks: every theme, light and dark ──
        for (const Skin& k : skins())
            for (const bool dark : {false, true}) {
                s.theme = k.id;
                s.dark = dark;
                app.send(msg::Blink{});
                if (const std::string bad = unreadable(Look::of(k.id, dark)); !bad.empty()) ok(false, std::string{k.name} + (dark ? " dark" : " light") + " can be read:" + bad);
            }
        ok(true, "every theme draws");

        // ── every window, at its smallest and its usual size: nothing runs into its neighbour ──
        {
            typo::StackMeasurer sm{*fonts()};
            const App::Model m;
            const auto roomy = [&](std::uint64_t win, Vec2 size, const std::string& what) {
                g_shot_window = win;
                const Theme t = App::theme(m);
                Ctx c{size, 2.0f, 0.0, t, nullptr};
                c.text_measurer = &sm;
                std::vector<std::string> bad;
                crowded(settled_view<ShotApp>(m, c, size, sm), bad);
                // drawn once more it must come out the same, or the window would redraw forever
                Node again = view_of<ShotApp>(m, c);
                cascade_static(again, c.theme, size);
                layout::layout_tree(again, size, sm);
                if (take_scroll_geometry_changed()) ok(false, what + " at " + std::to_string(static_cast<int>(size.x)) + " in " + s.theme + " holds still");
                g_shot_window = 0;
                if (!bad.empty()) ok(false, what + " at " + std::to_string(static_cast<int>(size.x)) + " in " + s.theme + " has room: " + bad.front() + " (" + std::to_string(bad.size()) + ")");
            };
            for (int t = 0; t < static_cast<int>(Tool::count); ++t) tool_open(static_cast<Tool>(t));
            netlist_open();
            netedit_open(0);
            drain();
            std::vector<WindowSpec> all;
            tool_windows(all);
            ok(all.size() == static_cast<std::size_t>(Tool::count), "every window opens at once");
            const auto& keys = tool(Tool::keys).ls.rows;
            ok(!keys.empty() && keys.front().front() == "Ctrl+Page Up", "shortcuts are written as people write them");
            for (const char* id : {"clearlooks", "frost", "adwaita", "phosphor"}) {
                s.theme = id;
                for (const WindowSpec& x : all)
                    for (const Vec2 size : {x.size, x.min_size}) {
                        if (x.id != window_of(Tool::prefs)) { roomy(x.id, size, x.title); continue; }
                        for (const char* page : {"Theme", "Appearance", "Input box", "User list", "Channel switcher", "Colors", "Alerts", "Sounds", "Logging", "Network setup", "File transfers", "Identd"}) {
                            prefs_page(page);
                            roomy(x.id, size, std::string{"Preferences, "} + page);
                        }
                    }
                for (const auto& [win, name] : {std::pair{netlist_window, "network-list"}, std::pair{netedit_window, "network-edit"}})
                    for (const Vec2 size : {window_size(name), window_min_size(name)}) roomy(win, size, name);
                for (const Vec2 size : {window_size("main"), window_min_size("main")}) roomy(0, size, "the main window");
            }
            for (const WindowSpec& x : all) app.send(msg::Close{x.id});
            app.send(msg::Close{netedit_window});
            app.send(msg::Close{netlist_window});
            ok(true, "every window is laid out");
        }

        ok(s.questions.empty(), "nothing complained: " + (s.questions.empty() ? std::string{"no messages"} : s.questions.front().text));
        ok(!app.busy_loop_detected(), "it's idle when nothing happens");
        (void)last;
        // the core sends no faster than servers allow: let it finish
        const auto sent = [&](std::string_view t) {
            for (const auto& [net, log] : s.raw) for (const RawLine& r : log) if (r.out && r.text.find(t) != std::string::npos) return true;
            return false;
        };
        ok(until([&] { return sent("PRIVMSG #nexchat :fix the"); }, 20000), "everything typed goes out");
        // and quitting right after: the QUIT goes out though the throttle is full
        nx_core_quit();
        ok(until([&] { return nx_core_done(); }), "quits cleanly");
        std::printf("%s%d failed\n", failed.c_str(), fails);
        return fails;
    });
}

}  // namespace nx::gui
