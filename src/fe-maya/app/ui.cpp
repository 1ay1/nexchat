// SPDX-License-Identifier: MIT
// ui.cpp: buffers, preferences and dialogs

#include "ui.hpp"

namespace nx::tui {

static std::unique_ptr<Ui> g_ui;

Ui& ui() {
    if (!g_ui) g_ui = std::make_unique<Ui>();
    return *g_ui;
}

Ui::Ui() {
    input.set_completer([this](std::string_view l, std::size_t c, int s) { return completer(l, c, s); });
    // in columns: gui_pane_left_size and _right_size are the window's, in pixels
    const auto width = [](const char* key, int& to) {
        const char* v = nx_core_tui_get(key);
        if (const int n = v ? std::atoi(v) : 0; n >= 8) to = std::min(n, 200);
    };
    width("tree_width", layout.tree_width);
    width("users_width", layout.users_width);
    chat_style.show_stamp = nx_core_pref_int("stamp_text") != 0;
    if (const char* f = nx_core_pref_str("stamp_text_format"); f && *f) chat_style.stamp_format = f;
    chat_style.indent = nx_core_pref_int("text_indent") != 0;
    chat_style.show_marker = nx_core_pref_int("text_show_marker") != 0;
    if (const char* t = nx_core_tui_get("theme"); t && *t) set_theme(t, false);
    apply_switcher_prefs();
    build_menubar();
}

// The GUI's switcher prefs: gui_tab_layout (0 Tabs, 2 Tree) and
// gui_tab_pos (1/2 left, 3/4 right, 5 top, 6 bottom, 7 hidden).
void Ui::apply_switcher_prefs() {
    const int lay = nx_core_pref_int("gui_tab_layout");
    const int pos = nx_core_pref_int("gui_tab_pos");
    using S = MainLayout::Switcher;
    if (lay == 0) layout.switcher = pos == 5 ? S::TabsTop : S::TabsBottom;   // the GUI's tabs: top or bottom
    else layout.switcher = pos == 3 || pos == 4 ? S::TreeRight : S::TreeLeft;
    if (pos == 7) layout.show_tree = false;
    layout.tab_trunc = std::max(0, nx_core_pref_int("gui_tab_trunc"));
}

// Display order: each network's server buffer, then its channels and
// queries in creation order (the GUI's tree).
std::vector<nx_key> Ui::ordered() const {
    std::vector<nx_key> out;
    std::vector<nx_key> nets_seen;
    for (nx_key k : buf_order) {
        const Buffer& b = *bufs.at(k);
        if (std::find(nets_seen.begin(), nets_seen.end(), b.net) == nets_seen.end()) nets_seen.push_back(b.net);
    }
    for (nx_key n : nets_seen) {
        for (nx_key k : buf_order) if (bufs.at(k)->net == n && bufs.at(k)->kind == ChanKind::Server) out.push_back(k);
        for (nx_key k : buf_order) if (bufs.at(k)->net == n && bufs.at(k)->kind != ChanKind::Server) out.push_back(k);
    }
    return out;
}

std::vector<ChanEntry> Ui::entries() const {
    std::vector<ChanEntry> e;
    for (nx_key k : ordered()) {
        const Buffer& b = *bufs.at(k);
        bool connected = b.joined;
        if (b.kind == ChanKind::Server) {
            auto n = nets.find(b.net);
            connected = n != nets.end() && n->second.connected;
        }
        e.push_back({k, b.name, b.kind, b.activity, b.unread, connected});
    }
    return e;
}

void Ui::sync_tree() {
    std::vector<ChanEntry> e = entries();
    // keep the collapse state the user set
    for (auto& x : e)
        for (const auto& old : tree.entries())
            if (old.key == x.key) x.collapsed = old.collapsed;
    tree.set(std::move(e));
    if (cur) tree.select_key(cur);
}

void Ui::sync_users() {
    users_stale = false;
    if (Buffer* b = current()) users.set(b->users, b->ops);
    else users.set({});
}

void Ui::switch_to(nx_key k, bool tell_core) {
    Buffer* nb = buf(k);
    if (!nb) return;
    if (Buffer* ob = current(); ob && ob != nb) {
        ob->draft = input.text();
        ob->draft_cursor = input.cursor();
        ob->chat.mark_read();
        ob->view.select_clear();
    }
    cur = k;
    nb->activity = Activity::None;
    nb->unread = 0;
    input.set(nb->draft, nb->draft_cursor);
    sync_tree();
    sync_users();
    if (find_open && find_buf != cur) find_run(0);   // the find bar follows you
    if (tell_core && !is_own(k)) nx_core_focus(k);
    effects.push_back(Cmd{maya::SetTitle{"nexchat: " + harmless(nb->name)}});
    dirty = true;
}

void Ui::step_buffer(int d) {
    auto o = ordered();
    if (o.empty()) return;
    auto it = std::find(o.begin(), o.end(), cur);
    long i = it == o.end() ? 0 : it - o.begin();
    const long n = static_cast<long>(o.size());
    switch_to(o[static_cast<std::size_t>(((i + d) % n + n) % n)]);
}

void Ui::next_active() {
    tree.select_key(cur);
    if (tree.next_active()) switch_to(*tree.selected());
}

std::vector<std::string> Ui::complete(std::string_view w, bool at_start) {
    std::string out(8192, '\0');
    const int n = nx_core_complete(core_key(cur), std::string(w).c_str(), at_start, out.data(), static_cast<int>(out.size()));
    std::vector<std::string> r;
    const char* p = out.data();
    for (int i = 0; i < n && *p; ++i) { r.emplace_back(p); p += std::strlen(p) + 1; }
    return r;
}

// Close a buffer: ours we drop here; the core's it closes (part, …),
// and it tells us with nx_ui_buffer_free.
void Ui::close_buffer(nx_key k) {
    if (!is_own(k)) { nx_core_close(k); return; }
    for (auto it = rawlog_of.begin(); it != rawlog_of.end(); ++it)
        if (it->second == k) { rawlog_of.erase(it); break; }
    nx_ui_buffer_free(k);
}

// Where a command typed in buffer k runs: ours belong to their
// network, so its server tab (or any tab on it).
nx_key Ui::core_key(nx_key k) const {
    if (!is_own(k)) return k;
    auto b = bufs.find(k);
    if (b == bufs.end()) return 0;
    for (nx_key o : buf_order) {
        const Buffer& x = *bufs.at(o);
        if (!is_own(o) && x.net == b->second->net && x.kind == ChanKind::Server) return o;
    }
    for (nx_key o : buf_order) if (!is_own(o) && bufs.at(o)->net == b->second->net) return o;
    return 0;
}

void Ui::open_rawlog(nx_key net) {
    auto it = rawlog_of.find(net);
    if (it == rawlog_of.end()) {
        const nx_key k = (next_own_key += 2);
        auto b = std::make_unique<Buffer>();
        b->key = k; b->net = net; b->kind = ChanKind::Other; b->name = "Raw Log";
        b->chat.set_max_lines(5000);
        bufs[k] = std::move(b);
        buf_order.push_back(k);
        it = rawlog_of.emplace(net, k).first;
    }
    switch_to(it->second, false);
}

void Ui::rawlog(nx_key net, const char* line, bool out) {
    auto it = rawlog_of.find(net);
    if (it == rawlog_of.end()) return;          // only once it's been opened (the GUI's too)
    if (Buffer* b = buf(it->second)) {
        std::string l = out ? "\00304<<\t" : "\00303>>\t";
        l += line;
        b->chat.add(l, std::time(nullptr));
        dirty = true;
    }
}

// The Network List index of the current buffer's network (-1 none):
// the Bouncer window starts from it, as the GUI's does.
int Ui::cur_net_index() {
    return nx_core_buffer_netlist_index(core_key(cur));
}

// A pref the window shows changed in Preferences: show it now.
void Ui::after_prefs() {
    if (!prefs.changed) return;
    prefs.changed = false;
    prefs_seen = nx_core_prefs_version();
    apply_prefs();
}

void Ui::check_prefs() {
    const unsigned int v = nx_core_prefs_version();
    if (v == prefs_seen) return;
    prefs_seen = v;
    apply_prefs();
}

// Every pref the window draws from, read again: at start and after any
// change, so Preferences (and /set) take effect at once.
void Ui::apply_prefs() {
    chat_style.show_stamp = nx_core_pref_int("stamp_text") != 0;
    if (const char* f = nx_core_pref_str("stamp_text_format"); f && *f) chat_style.stamp_format = f;
    chat_style.indent = nx_core_pref_int("text_indent") != 0;
    chat_style.show_marker = nx_core_pref_int("text_show_marker") != 0;
    {
        const char* sr = nx_core_tui_get("stamp_repeat");
        chat_style.stamp_repeat = sr && (sr[0] == '1' || sr[0] == 't' || sr[0] == 'y');
        const char* br = nx_core_tui_get("brackets");
        chat_style.brackets = br && (br[0] == '1' || br[0] == 't' || br[0] == 'y');
        // on unless set off (links=0)
        auto on = [](const char* key) {
            const char* v = nx_core_tui_get(key);
            return !(v && (v[0] == '0' || v[0] == 'f' || v[0] == 'n'));
        };
        chat_style.links = on("links");
        chat_style.quiet_status = on("quiet_status");
        chat_style.quiet_own = on("quiet_own");
        chat_style.markup = on("markup");
        chat_style.my_nick = on("my_nick");
        // a blank row after pause_minutes (20) of quiet; pause_gap=0 turns it off
        const char* pm = nx_core_tui_get("pause_minutes");
        const long mins = pm && *pm ? std::max(1L, std::atol(pm)) : 20;
        chat_style.pause_gap = on("pause_gap") ? mins * 60 : 0;
        // under this many columns the chat is one column (0: never)
        const char* oc = nx_core_tui_get("one_column_below");
        chat_style.single_col_below = oc && *oc ? std::max(0, std::atoi(oc)) : 60;
        // one_column_stacked=0: "16:04 alice text" per line instead
        chat_style.one_col = on("one_column_stacked") ? ChatStyle::OneCol::Stacked : ChatStyle::OneCol::Inline;
        // one_column_gaps=1: a blank row between people in the stacked view
        const char* og = nx_core_tui_get("one_column_gaps");
        chat_style.head_gaps = og && (og[0] == '1' || og[0] == 't' || og[0] == 'y');
    }
    for (auto& [k, b] : bufs) {
        b->chat.set_max_lines(max_lines());
        for (std::size_t i = 0; i < b->chat.size(); ++i) b->chat[i].cached_cols = -1;   // re-wrap
    }
    // the user list's order
    for (auto& [k, b] : bufs) if (b->kind == ChanKind::Channel) nx_core_users_resync(k);
    apply_switcher_prefs();
    sync_tree();
    build_menubar();
    dirty = true;
}

void Ui::set_theme(std::string_view name, bool save) {
    const maya::Theme* t = nullptr;
    if (name == "native") t = &maya::theme::native;
    for (const auto& s : maya::theme::schemes) if (name == s.name) t = s.theme;
    if (!t) return;
    theme_name = std::string(name);
    maya::app_set_theme(*t);
    if (save) nx_core_tui_set("theme", theme_name.c_str());
    dirty = true;
}

Network* Ui::cur_net() {
    Buffer* b = current();
    if (!b) return nullptr;
    auto it = nets.find(b->net);
    return it == nets.end() ? nullptr : &it->second;
}

void Ui::copy(const std::string& s) {
    if (s.empty()) return;
    clipboard = s;
    effects.push_back(Cmd{maya::WriteClipboard{s}});   // OSC 52: the system clipboard
    flash("copied " + std::to_string(s.size()) + " bytes");
}

void Ui::flash(std::string s) {
    toast = std::move(s);
    toast_until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    effects.push_back(Cmd::after(std::chrono::milliseconds(3050), msg::Refresh{}));
}

// kind: 0 message, 1 confirm, 2 prompt
void Ui::queue_dialog(PendingDialog d) {
    dialogs.push_back(std::move(d));
    if (!dialog.is_open()) next_dialog();
}

void Ui::next_dialog() {
    if (dialogs.empty()) return;
    dialog_now = std::move(dialogs.front());
    dialogs.pop_front();
    switch (dialog_now.kind) {
    case 0: dialog.message(dialog_now.title, dialog_now.text, dialog_now.error); break;
    case 1: dialog.confirm(dialog_now.title, dialog_now.text); break;
    default: dialog.prompt(dialog_now.title, dialog_now.text, dialog_now.initial); break;
    }
}

void Ui::dialog_done(Dialog::Outcome o) {
    const bool ok = o == Dialog::Outcome::Ok;
    PendingDialog d = std::move(dialog_now);
    dialog_now = {};
    const std::string value = dialog.value();
    if (d.sd) d.sd(d.ud, ok, value.c_str());
    if (d.yd) d.yd(d.ud, ok);
    if (d.on_yes && ok) d.on_yes();
    if (d.kind == 3 && ok) on_internal_prompt(d.title, value);   // our own prompts
    next_dialog();
    dirty = true;
}

void Ui::after_tools() {
    if (!tools.flash.empty()) { flash(tools.flash); tools.flash.clear(); }
    if (!tools.copy.empty()) { copy(tools.copy); tools.copy.clear(); }
    if (tools.go_to) { if (buf(tools.go_to)) switch_to(tools.go_to); tools.go_to = 0; }
    const Tools::Ask a = tools.ask;
    tools.ask = Tools::Ask::None;
    auto* ud = new ToolAsk{a};
    switch (a) {
    case Tools::Ask::None: delete ud; break;
    case Tools::Ask::SaveUrls: {
        char* d = nx_core_addons_dir();
        std::string home = d ? d : "";
        nx_core_gfree(d);
        home = home.substr(0, home.rfind('/'));
        queue_dialog({2, "Save URLs", "Select an output filename:", home + "/url.save",
                      [](void* p, int ok, const char* t) { auto* q = static_cast<ToolAsk*>(p); ui().tools.answer(q->a, ok, t ? t : ""); ui().after_tools(); delete q; }, nullptr, ud});
        break;
    }
    case Tools::Ask::LoadPlugin: {
        char* d = nx_core_addons_dir();
        queue_dialog({2, "Load Plugin or Script", "Select a Plugin or Script to load:", std::string(d ? d : "") + "/",
                      [](void* p, int ok, const char* t) { auto* q = static_cast<ToolAsk*>(p); ui().tools.answer(q->a, ok, t ? t : ""); ui().after_tools(); delete q; }, nullptr, ud});
        nx_core_gfree(d);
        break;
    }
    case Tools::Ask::ClearBans:
        queue_dialog({1, "Ban List", "Are you sure you want to remove all listed items?", "", nullptr,
                      [](void* p, int yes) { auto* q = static_cast<ToolAsk*>(p); ui().tools.answer(q->a, yes, ""); ui().after_tools(); delete q; }, ud});
        break;
    }
}

void Ui::ask_command(const std::string& title, const std::string& text, const std::string& initial, std::string prefix) {
    internal_prompts[title] = std::move(prefix);
    queue_dialog({3, title, text, initial});
}

void Ui::on_internal_prompt(const std::string& title, const std::string& value) {
    if (title == "Theme") { set_theme(value); return; }
    auto it = internal_prompts.find(title);
    if (it != internal_prompts.end() && !value.empty()) command(it->second + value);
}

// after every message: what follows from it, whatever it was
void Ui::settle() {
    check_prefs();
    settle_picture();
    if (users_stale) sync_users();   // a channel's names come one by one
    if (menus_stale && !menubar.is_open()) { menus_stale = false; build_menubar(); dirty = true; }
    // scrolled up to the first line: ask the server for what came before
    if (Buffer* b = current(); b && !b->older_asked && !b->older_none && b->view.lines_below(b->chat) > 0
                               && b->view.reaches_top(b->chat)) {
        std::time_t oldest = 0;
        for (std::size_t i = 0; i < b->chat.size() && !oldest; ++i) oldest = b->chat[i].stamp;
        if (nx_core_history_older(core_key(cur), oldest) > 0) { b->older_asked = true; flash("loading older messages…"); dirty = true; }
    }
}

}  // namespace nx::tui
