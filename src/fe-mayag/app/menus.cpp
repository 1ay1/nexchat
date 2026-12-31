// SPDX-License-Identifier: MIT
// menus.cpp: the menus' items and what they do

#include "app.hpp"

namespace nx::gui {

/// The menus and buttons that come from the user's own files.
void App::load_menus() {
    MainWindowState& m = state().win;
    m.menu.user_menu = conf_menu(NX_LIST_USERMENU);
    if (!m.menu.user_menu.empty()) m.menu.user_menu.push_back(MenuEntry::sep());
    m.menu.user_menu.push_back(MenuEntry{MenuEntry::item, "Edit This Menu\u2026"});
    m.ulist_buttons.clear();
    for (int i = 0; i < nx_list_count(NX_LIST_BUTTONS); ++i) {
        const char *n = nullptr, *c = nullptr;
        nx_list_get(NX_LIST_BUTTONS, i, &n, &c);
        m.ulist_buttons.push_back(take(n));
    }
}

namespace {

/// Whose name is at `local` in the chat, on line `at`: the one who spoke, or
/// someone in the channel the text names ("": nobody's).
std::string nick_at(const ChatState& ch, int at, Vec2 local) {
    const ChatLine& l = ch.lines[static_cast<std::size_t>(at)];
    if (local.x < ch.text_x) return ch.text_x < 1.0e8f ? l.who : std::string{};
    const ChatPos p = ch.pos_at(local.x, local.y + std::clamp(ch.scroll.offset.y, 0.0f, ch.scroll.max_offset.y));
    const auto [a, b] = ch.word_at(p);
    if (b <= a) return {};
    std::string word = cp_substr(strip_irc(split_tab(l.text).right), a, b);
    while (!word.empty() && std::string_view{":,.!?;)"}.find(word.back()) != std::string_view::npos) word.pop_back();
    for (const User& u : state().win.sess.users) if (strcasecmp(u.nick.c_str(), word.c_str()) == 0) return u.nick;
    return {};
}

std::string msgid_of(const std::string& who, const std::string& text) {
    const char *id = nullptr, *line = nullptr;
    for (int i = 0; i < 100 && nx_core_reply_recent(state().cur, i, &id, &line); ++i)
        if (who + '\t' + text == line) return id;
    return {};
}

}  // namespace

std::string line_msgid(int line) {
    const auto& lines = state().win.sess.chat.lines;
    if (line < 0 || line >= static_cast<int>(lines.size())) return {};
    const ChatLine& l = lines[static_cast<std::size_t>(line)];
    return l.kind == ChatLine::message && !l.who.empty() ? msgid_of(l.who, strip_irc(split_tab(l.said()).right)) : std::string{};
}

void chat_nick_menu(const std::string& nick) {
    State& s = state();
    MainWindowState& m = s.win;
    if (nick.empty()) return;
    // who it is, in the list too
    for (std::size_t i = 0; i < m.sess.users.size(); ++i)
        if (strcasecmp(m.sess.users[i].nick.c_str(), nick.c_str()) == 0) { m.sess.user_sel = {static_cast<int>(i)}; break; }
    w().popup_for = Windows::nick;
    w().popup_text = nick;
    nav::open_popup(m, App::nick_popup(), w().pointer);
}

Cmd App::right_click(const msg::Click& c) {
    State& s = state();
    MainWindowState& m = s.win;
    const Vec2 at = w().pointer;
    const auto open = [&](std::vector<MenuEntry> items) { nav::open_popup(m, std::move(items), at); };
    if (const ChatLink* on = m.sess.chat.link_at(c.node)) {
        const std::string what = on->what;
        if (link_kind(what) == link_nick) { chat_nick_menu(what.substr(1)); return {}; }
        if (link_kind(what) == link_channel) {
            w().popup_for = Windows::link;
            w().popup_text = what.substr(1);
            using E = MenuEntry;
            open({E{E::item, "Join " + what.substr(1)}, E{E::item, "Copy Channel Name"}});
            return {};
        }
        w().popup_for = Windows::link;
        w().popup_text = what;
        std::vector<MenuEntry> handlers;
        for (int i = 0; i < nx_list_count(NX_LIST_URLHANDLERS); ++i) {
            const char *name = nullptr, *cmd = nullptr;
            nx_list_get(NX_LIST_URLHANDLERS, i, &name, &cmd);
            if (!*name || !*cmd) continue;
            handlers.push_back(MenuEntry{MenuEntry::item, name});
            handlers.back().cmd = cmd;
        }
        open(url_menu(w().popup_text, std::move(handlers), is_picture(what)));
    } else if (c.node == node_id("input")) {
        w().popup_for = Windows::input;
        w().bad_word = {-1, -1};
        w().suggestions.clear();
        std::string word;
        const InputState& in = m.sess.input;
        if (const auto* bad = nx::kit::spell::range_at(in.misspelled, edit::caret_from_x(in, c.local.x))) {
            w().bad_word = *bad;
            word = in.text.substr(static_cast<std::size_t>(bad->first), static_cast<std::size_t>(bad->second - bad->first));
            w().suggestions = w().spell->suggest(in.text, *bad);
        }
        open(input_menu(in.has_selection(), word, w().suggestions));
    } else if (const int i = which(c.node, "ulist", m.sess.users.size()); i >= 0) {
        if (std::ranges::find(m.sess.user_sel, i) == m.sess.user_sel.end()) m.sess.user_sel = {i};
        w().popup_for = Windows::nick;
        w().popup_text = m.sess.users[static_cast<std::size_t>(i)].nick;
        open(nick_popup());
    } else if (int r = std::max(which(c.node, "tree-row", m.chans.size()), which(c.node, "tab", m.chans.size())); r >= 0) {
        w().popup_for = Windows::tab;
        w().popup_buf = s.rows[static_cast<std::size_t>(r)];
        const ChanItem& ch = m.chans[static_cast<std::size_t>(r)];
        using E = MenuEntry;
        E head{E::item, ch.name, {}, false, false};
        std::vector<E> items{head, E::sep(), E{E::item, "Clear Text"}};
        if (ch.kind == ChanKind::server) { items.push_back(E{E::item, "Reconnect"}); items.push_back(E{E::item, "Disconnect"}); }
        items.push_back(E::sep());
        items.push_back(E{E::item, "_Close"});
        open(std::move(items));
    } else if (c.node == node_id("chat")) {
        const ChatState& ch = m.sess.chat;
        const int at = ch.line_under(w().pointer);
        // on someone's name, beside what they said or in it: their menu
        if (const std::string nick = at >= 0 ? nick_at(ch, at, c.local) : std::string{}; !nick.empty()) {
            w().popup_for = Windows::nick;
            w().popup_text = nick;
            open(nick_popup());
            return {};
        }
        w().popup_for = Windows::chat;
        w().popup_text.clear();
        w().popup_reply.clear();
        if (at >= 0) {
            const ChatLine& l = ch.lines[static_cast<std::size_t>(at)];
            const Split sp = split_tab(l.said());
            const std::string left = strip_irc(sp.left), right = strip_irc(sp.right);
            w().popup_text = l.stamp + left + (left.empty() ? "" : " ") + right;
            if (l.kind == ChatLine::message) w().popup_reply = msgid_of(l.who, right);
        }
        open(text_menu(m.menu, ch.has_selection(), at >= 0, !w().popup_reply.empty(), !w().popup_reply.empty() && pref("gui_reactions") != 0));
    }
    return {};
}

/// The user list's menu: the entries of popup.conf (Settings > User List Popup).
std::vector<MenuEntry> App::nick_popup() {
    using E = MenuEntry;
    E head{E::item, w().popup_text, {}, false, false};
    std::vector<E> top{head};
    // what they say about themselves (draft/metadata-2): a name, pronouns, a status
    const auto meta = [&](const char* key) {
        std::string v = nx_core_user_meta(state().cur, w().popup_text.c_str(), key);
        if (v.size() > 60) {
            std::size_t n = 57;     // not inside a character
            while (n > 0 && (static_cast<unsigned char>(v[n]) & 0xC0) == 0x80) --n;
            v.resize(n);
            v += "\u2026";
        }
        return v;
    };
    std::string about = meta("display-name");
    if (const std::string p = meta("pronouns"); !p.empty()) about += (about.empty() ? "" : " ") + ("(" + p + ")");
    if (!about.empty()) top.push_back(E{E::item, about, {}, false, false});
    if (const std::string st = meta("status"); !st.empty()) top.push_back(E{E::item, st, {}, false, false});
    // their picture: only when asked
    if (std::string_view{nx_core_user_meta(state().cur, w().popup_text.c_str(), "avatar")}.starts_with("http"))
        top.push_back(E{E::item, "View Avatar"});
    top.push_back(E::sep());
    for (E& e : conf_menu(NX_LIST_POPUP)) top.push_back(std::move(e));
    return top;
}

Cmd App::copy_chat() {
    std::string t = selected_chat_text(state().win.sess.chat);
    return t.empty() ? Cmd{} : Cmd{WriteClipboard{std::move(t)}};
}

Cmd App::paste_from_clipboard(std::uint64_t window) {
    return Cmd{ReadClipboard<Msg>{[window](std::string t) -> Msg { return msg::Pasted{window, std::move(t)}; }}};
}

std::optional<Tool> App::menu_tool(std::string_view l) {
    static constexpr std::pair<std::string_view, Tool> all[] = {
        {"Preferences", Tool::prefs}, {"Auto Replace", Tool::replace}, {"CTCP Replies", Tool::ctcp}, {"Dialog Buttons", Tool::dlgbuttons},
        {"Keyboard Shortcuts", Tool::keys}, {"Text Events", Tool::events}, {"URL Handlers", Tool::urlhandlers}, {"User Commands", Tool::commands},
        {"User List Popup", Tool::popup}, {"Usermenu", Tool::usermenu}, {"Edit This Menu\u2026", Tool::usermenu}, {"Ban List", Tool::bans}, {"Character Chart", Tool::chart},
        {"Direct Chat", Tool::direct_chat}, {"File Transfers", Tool::transfers}, {"Friends List", Tool::friends}, {"Ignore List", Tool::ignores},
        {"Mentions", Tool::mentions}, {"Plugins and Scripts", Tool::plugins}, {"Raw Log", Tool::rawlog}, {"URL Grabber", Tool::urls}, {"About", Tool::about}};
    for (const auto& [name, t] : all) if (name == l) return t;
    return std::nullopt;
}

/// View and Settings both have a "User List Buttons": top says which menu.
Cmd App::action(const std::string& l, int top) {
    State& s = state();
    MenuState& m = s.win.menu;
    ChatState& chat = s.win.sess.chat;
    const auto toggle = [](const char* name) { set_pref(name, pref(name) == 0); return Cmd{}; };
    if (l == "Network List") netlist_open();
    else if (l == "Server Tab") run("newserver");
    else if (l == "Channel Tab" || l == "Join a Channel...")
        ask("Channel to join:", "#", [](bool ok, const std::string& t) { if (ok && t.size() > 1) nx_core_command(state().cur, ("join " + t).c_str()); });
    else if (l == "Load Plugin or Script...")
        ask_file("Plugin or script to load:", "", 0, [](bool ok, const std::string& t) { if (ok && !t.empty()) nx_core_plugin_load(t.c_str(), 0); });
    else if (l == "Close") nx_core_close(s.cur);
    else if (l == "Quit") nx_core_quit();
    else if (l == "Menu Bar") return toggle("gui_hide_menu");
    else if (l == "Topic Bar") return toggle("gui_topicbar");
    else if (l == "User List") return toggle("gui_ulist_hide");
    else if (l == "User List Buttons") { if (top == 1) return toggle("gui_ulist_buttons"); tool_open(Tool::buttons); }
    else if (l == "Mode Buttons") return toggle("gui_mode_buttons");
    else if (l == "Tabs") set_pref("gui_tab_layout", 0);
    else if (l == "Tree") set_pref("gui_tab_layout", 2);
    else if (l == "Off" || l == "Graph" || l == "Text" || l == "Both") {
        const int v = l == "Off" ? 0 : l == "Graph" ? 1 : l == "Text" ? 2 : 3;
        set_pref("gui_lagometer", v);
        set_pref("gui_throttlemeter", v);
    } else if (l == "Fullscreen") { m.fullscreen = !m.fullscreen; return Cmd{SetFullscreen{m.fullscreen}}; }
    else if (l == "Disconnect") run("discon");
    else if (l == "Reconnect") run("reconnect");
    else if (l == "Channel List") run("list");
    else if (l == "Marked Away") run(m.away ? "back" : "away");
    else if (l == "Reset Marker Line") chat.marker_after = static_cast<int>(chat.lines.size()) - 1;
    else if (l == "Move to Marker Line") show_chat_line(chat.marker_after);
    else if (l == "Copy Selection") return copy_chat();
    else if (l == "Clear Text") run("clear");
    else if (l == "Save Text...") {
        const Buffer* b = s.front();
        std::string name = (b != nullptr ? b->name : std::string{"nexchat"}) + ".txt";
        std::ranges::replace(name, '/', '-');
        // the tab it was asked for, not the one in front when a file is chosen
        std::string text;
        for (const ChatLine& c : chat.lines) text += c.stamp + strip_irc(c.text) + '\n';
        ask_file("Save this tab's text to:", name, NX_FILE_SAVE, [text = std::move(text)](bool ok, const std::string& path) {
            if (!ok || path.empty()) return;
            std::FILE* f = std::fopen(path.c_str(), "w");
            const bool wrote = f != nullptr && std::fwrite(text.data(), 1, text.size(), f) == text.size();
            const bool closed = f != nullptr && std::fclose(f) == 0;
            if (!wrote || !closed) nx_ui_message(("Can't write " + path).c_str(), 1);
        });
    }
    else if (l == "Search Text..." || l == "Search Text\u2026") ask_find();
    else if (l == "Go To...") goto_open();
    else if (l == "Search Next") find(1);
    else if (l == "Search Previous") find(-1);
    else if (const auto t = menu_tool(l)) tool_open(*t);
    else if (l == "Theme...") { tool_open(Tool::prefs); prefs_page("Theme"); }
    else if (l == "Bouncer...") bouncers_open(nx_core_buffer_netlist_index(s.cur));
    else if (l == "Contents") nx_core_open_url("https://1ay1.github.io/nexchat/docs/");
    return {};
}

Cmd App::menu_action(const MenuEntry& e, int top) {
    if (!e.cmd.empty()) { nx_core_command(state().cur, e.cmd.c_str()); state().menus_stale = true; return {}; }   // the Usermenu
    return action(mnemonic_strip(e.label), top);
}

Cmd App::popup_action(const MenuEntry& e) {
    State& s = state();
    InputState& in = s.win.sess.input;
    const std::string l = mnemonic_strip(e.label);
    switch (w().popup_for) {
        case Windows::nick:
            if (!e.cmd.empty()) nx_core_nick_command(s.cur, e.cmd.c_str(), w().popup_text.c_str());
            else if (l == "View Avatar") {
                const std::string at = nx_core_user_meta(s.cur, w().popup_text.c_str(), "avatar");
                if (pref("gui_url_preview") != 0) viewer_open(at, true);
                else nx_core_open_url(at.c_str());
            }
            return {};
        case Windows::link:
            if (!e.cmd.empty()) { nx_core_open_url_with(e.cmd.c_str(), w().popup_text.c_str()); return {}; }
            if (l == "Copy Selected Link" || l == "Copy Channel Name") return Cmd{WriteClipboard{w().popup_text}};
            if (l == "View Image") { viewer_open(w().popup_text); return {}; }
            // a channel named in the chat: gone to (joined, if we aren't in it)
            if (l.starts_with("Join ")) { nx_core_command(s.cur, ("join " + w().popup_text).c_str()); return {}; }
            nx_core_open_url(w().popup_text.c_str());
            return {};
        case Windows::tab:
            if (s.buf(w().popup_buf) == nullptr) return {};
            if (l == "Close") nx_core_close(w().popup_buf);
            else nx_core_command(w().popup_buf, l == "Clear Text" ? "clear" : l == "Reconnect" ? "reconnect" : "discon");
            return {};
        case Windows::input:
            if (const auto [from, to] = w().bad_word; from >= 0 && to <= static_cast<int>(in.text.size())) {
                const std::string word = in.text.substr(static_cast<std::size_t>(from), static_cast<std::size_t>(to - from));
                if (std::ranges::find(w().suggestions, l) != w().suggestions.end()) {
                    in.text.replace(static_cast<std::size_t>(from), word.size(), l);
                    edit::set_caret(in, from + static_cast<int>(l.size()));
                    after_edit();
                    return {};
                }
                if (l.starts_with("Add \"")) { w().spell->learn(word); check_spelling(); return {}; }
                if (l == "Ignore All") { w().spell->ignore(word); w().spell_ignored.push_back(word); check_spelling(); return {}; }
            }
            if (l == "Copy") return Cmd{WriteClipboard{edit::selected_text(in)}};
            if (l == "Paste") return paste_from_clipboard(0);
            if (l == "Select All") edit::select_all(in);
            else if (l == "Cut" || l == "Delete") {
                std::string t = edit::selected_text(in);
                edit::cut_selection(in);
                after_edit();
                if (l == "Cut") return Cmd{WriteClipboard{std::move(t)}};
            } else if (e.swatch >= 0) edit::insert(in, "\003" + std::string(e.swatch < 10 ? "0" : "") + std::to_string(e.swatch));
            else if (l == "Bold") edit::insert(in, "\002");
            else if (l == "Underline") edit::insert(in, "\037");
            else if (l == "Italic") edit::insert(in, "\035");
            else if (l == "Strikethrough") edit::insert(in, "\036");
            else if (l == "Normal") edit::insert(in, "\017");
            return {};
        default: break;
    }
    if (l == "Copy") return copy_chat();
    if (l == "Copy Line") return Cmd{WriteClipboard{w().popup_text}};
    if (l == "Reply") { nx_ui_reply_pick(s.cur, w().popup_reply.c_str()); return {}; }
    // React > an emoji: on the line, or off it if it's yours already
    if (e.cmd.starts_with("react ")) { nx_core_react(s.cur, w().popup_reply.c_str(), e.cmd.c_str() + 6); return {}; }
    if (l == "Select All") {
        ChatState& c = s.win.sess.chat;
        chat_select::clear(c);
        if (!c.lines.empty()) { c.sel_anchor = 0; c.sel_end = static_cast<int>(c.lines.size()) - 1; }
        return {};
    }
    return action(l == "Save Text\u2026" ? "Save Text..." : l);
}

}  // namespace nx::gui
