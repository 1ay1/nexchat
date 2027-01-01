// SPDX-License-Identifier: MIT
// mouse.cpp: clicks, drags and the wheel

#include "app.hpp"

namespace nx::gui {

ScrollState* App::bar(std::uint64_t node, ScrollPart& part) {
    State& s = state();
    const std::pair<const char*, ScrollState*> bars[] = {{"chat-sb", &s.win.sess.chat.scroll}, {"ulist-sb", &s.win.sess.user_scroll},
                                                         {"tree-row-sb", &s.win.tree_scroll}, {"nl-net-sb", &w().nl.scroll}, {"ne-sb", &w().ne.scroll}};
    for (const auto& [id, sc] : bars) if (const auto p = scroll_part(node, id)) { part = *p; return sc; }
    return tool_bar(node, part);
}

bool App::entry_at(std::uint64_t node, std::string& id, std::size_t& i) {
    for (const auto& [name, n] : {std::pair{"nl-user", 4}, std::pair{"ne-entry", 5}})
        if (const int k = which(node, name, static_cast<std::size_t>(n)); k >= 0) { id = name; i = static_cast<std::size_t>(k); return true; }
    for (const char* name : {"nl-find", "nl-net-edit", "ne-list-edit"}) if (node == node_id(name)) { id = name; i = 0; return true; }
    return tool_entry_at(node, id, i);
}

/// A point on the chat, in its own space: on its text, or on a link in it.
static std::optional<Vec2> chat_point(std::uint64_t node, Vec2 local) {
    const ChatState& c = state().win.sess.chat;
    if (node == node_id("chat")) return local;
    if (c.link_at(node) == nullptr || !c.place.ready()) return std::nullopt;
    return Vec2{w().pointer.x - c.place.rect().origin.x, w().pointer.y - c.place.rect().origin.y};
}

Cmd App::handle(msg::Press p) {
    State& s = state();
    ScrollPart part{};
    if (s.win.go.open) { if (p.node == node_id("go-in")) edit::press(s.win.go.in, p.local.x, p.count, p.shift); return {}; }
    if (s.win.viewer.open) { viewer_press(); return {}; }
    if (ScrollState* sc = bar(p.node, part)) { scrollbar_press(look(), *sc, part, p.local.y, 48); return {}; }
    if (tool_slide(p.node, p.local)) return {};
    SearchState& find = s.win.sess.search;
    if (p.node == node_id("search", 1)) {
        dismiss();
        find.focused = true;
        edit::press(find.in, p.local.x, p.count, p.shift);
    } else if (p.node == node_id("input")) {
        dismiss();
        find.focused = false;
        s.win.sess.input.caret_on = true;
        edit::press(s.win.sess.input, p.local.x, p.count, p.shift, p.local.y);
    } else if (const auto at = chat_point(p.node, p.local)) {
        dismiss();
        ChatState& c = s.win.sess.chat;
        const float y = at->y + std::clamp(c.scroll.offset.y, 0.0f, c.scroll.max_offset.y);
        w().selecting = true;
        if (p.shift && c.sel_anchor >= 0) chat_select::drag(c, at->x, y);      // on to here
        else chat_select::press(c, at->x, y, p.count);
    } else if (const int i = which(p.node, "pane", 2); i >= 0) w().pane_from = i == 0 ? s.prefs.pane_left : s.prefs.pane_right;
    std::string id;
    std::size_t i = 0;
    if (entry_at(p.node, id, i)) {
        if (!w().entry.is(id, i)) { entry_commit(); entry_focus(id, i); }
        if (const auto* xs = entry_xs(id, i)) w().entry.in.xs = *xs;
        edit::press(w().entry.in, p.local.x, p.count, p.shift);
        entry_show();
    }
    return {};
}

Cmd App::handle(msg::Drag d) {
    State& s = state();
    ScrollPart part{};
    if (s.win.go.open) { if (d.node == node_id("go-in")) edit::drag(s.win.go.in, d.local.x); return {}; }
    if (s.win.viewer.open) { viewer_drag(d); return {}; }
    if (ScrollState* sc = bar(d.node, part)) { scrollbar_drag(look(), *sc, part, d.travel.y); if (s.win.sess.chat.scroll.at_bottom()) s.win.sess.chat.new_lines = 0; return {}; }
    if (tool_slide(d.node, d.local)) return {};
    if (d.node == node_id("input")) edit::drag(s.win.sess.input, d.local.x, d.local.y);
    else if (d.node == node_id("search", 1)) edit::drag(s.win.sess.search.in, d.local.x);
    else if (const auto at = w().selecting ? chat_point(d.node, d.local) : std::nullopt) {
        ScrollState& sc = s.win.sess.chat.scroll;
        sc.offset.y = std::clamp(sc.offset.y, 0.0f, sc.max_offset.y);
        // past the edge it scrolls, faster further out, and goes on while held there
        const bool past = sc.viewport.y > 0 && (at->y < 0 || at->y > sc.viewport.y);
        w().drag_past = past ? at : std::nullopt;
        chat_select::drag(s.win.sess.chat, at->x, std::clamp(at->y, 0.0f, std::max(sc.viewport.y - 1, 0.0f)) + sc.offset.y);
    } else if (const int i = which(d.node, "pane", 2); i >= 0) {
        float& size = i == 0 ? s.prefs.pane_left : s.prefs.pane_right;
        size = std::clamp(w().pane_from + (i == 0 ? d.travel.x : -d.travel.x), 60.0f, 600.0f);
        // remembered by the core, written with the rest at exit
        nx_core_pref_set_int(i == 0 ? "gui_pane_left_size" : "gui_pane_right_size", static_cast<int>(size));
        s.prefs_seen = nx_core_prefs_version();
    } else if (!w().entry.id.empty() && d.node == node_id(w().entry.id, w().entry.i)) { edit::drag(w().entry.in, d.local.x); entry_show(); }
    return {};
}

Cmd App::handle(msg::Scroll) {
    if (!w().drag_past) return {};
    ChatState& c = state().win.sess.chat;
    const Vec2 at = *w().drag_past;
    const float past = at.y < 0 ? -at.y : c.scroll.viewport.y - at.y;
    c.scroll.offset.y = std::clamp(c.scroll.offset.y, 0.0f, c.scroll.max_offset.y);
    c.scroll.scroll_by({0, std::clamp(past * 0.5f, -60.0f, 60.0f)});
    if (c.scroll.at_bottom()) c.new_lines = 0;
    chat_select::drag(c, at.x, std::clamp(at.y, 0.0f, std::max(c.scroll.viewport.y - 1, 0.0f)) + c.scroll.offset.y);
    return {};
}

Cmd App::handle(msg::Released) {
    w().selecting = false;
    w().drag_past.reset();
    if (!state().win.sess.chat.has_selection()) return {};
    // what's selected is there for a middle click (Linux; nothing elsewhere),
    // as in HexChat; the clipboard takes it too when the setting says so
    Cmd primary{WritePrimary{selected_chat_text(state().win.sess.chat)}};
    if (pref("text_autocopy_text") != 0) return Cmd::batch(std::move(primary), copy_chat());
    return primary;
}

Cmd App::handle(msg::CloseTab c) {
    const State& s = state();
    // a middle click in the input box pastes what's selected, anywhere on the desktop
    if (c.node == node_id("input")) return Cmd{ReadPrimary<Msg>{[](std::string t) -> Msg { return msg::Pasted{0, std::move(t)}; }}};
    const int r = std::max(which(c.node, "tree-row", s.rows.size()), which(c.node, "tab", s.rows.size()));
    if (r >= 0 && pref("gui_tab_middleclose") != 0) nx_core_close(s.rows[static_cast<std::size_t>(r)]);
    return {};
}

void App::zoom(int dir) {
    if (pref("gui_zoom_keys") != 0) set_pref("text_zoom", dir == 0 ? 100 : std::clamp(pref("text_zoom") + 10 * dir, 50, 300));
}

Cmd App::handle(msg::Wheel e) {
    State& s = state();
    if (s.win.viewer.open) { viewer_wheel(e); return {}; }
    const std::size_t rows = s.win.chans.size();
    if (e.zoom && pref("gui_zoom_keys") != 0) {
        // a trackpad sends many small moves: a step for every 40 pixels
        float& sum = w().zoom_by;
        if (e.node == node_id("chat")) sum += e.delta.y;
        if (std::abs(sum) >= 40.0f) { zoom(sum > 0 ? 1 : -1); sum = 0; }
        return {};
    }
    if (pref("gui_tab_scrollchans") != 0 && e.delta.y != 0
        && (e.node == node_id("tree-row-area") || e.node == node_id("tab-area") || which(e.node, "tree-row", rows) >= 0 || which(e.node, "tab", rows) >= 0)) {
        cycle(e.delta.y > 0 ? -1 : 1);
        return {};
    }
    if (e.node == node_id("go-area") || which(e.node, "go", s.win.go.list.items.size()) >= 0) s.win.go.list.scroll.scroll_by({0, e.delta.y});
    else if (e.node == node_id("chat")) scroll_chat(e.delta.y);
    else if (e.node == node_id("tree-row-area") || which(e.node, "tree-row", rows) >= 0) s.win.tree_scroll.scroll_by({0, e.delta.y});
    else if (e.node == node_id("tab-area") || which(e.node, "tab", rows) >= 0)
        s.win.tab_scroll.scroll_by({std::abs(e.delta.x) > std::abs(e.delta.y) ? e.delta.x : e.delta.y, e.delta.y});
    else if (e.node == node_id("ulist-area") || which(e.node, "ulist", s.win.sess.users.size()) >= 0) s.win.sess.user_scroll.scroll_by({0, e.delta.y});
    else if (e.node == node_id("nl-net-area") || which(e.node, "nl-net", w().nl.networks.size()) >= 0) w().nl.scroll.scroll_by({0, e.delta.y});
    else if (ScrollState* sc = tool_scroll(e.node)) sc->scroll_by({0, e.delta.y});
    else if (w().netedit && !picker_open(netedit_window)) {
        // whatever is on Edit Network's page scrolls it
        bool in = false;
        for (const char* n : {"ne-area", "ne-login", "ne-charset", "ne-list-area", "ne-list-edit"}) in |= e.node == node_id(n);
        for (const char* n : {"ne-entry", "ne-check", "ne-btn", "ne-tab"}) in |= which(e.node, n, 6) >= 0;
        if (in || which(e.node, "ne-list", static_cast<std::size_t>(netedit_rows())) >= 0) w().ne.scroll.scroll_by({0, e.delta.y});
    }
    return {};
}

std::optional<std::pair<nav::Area, int>> App::menu_area(std::uint64_t node) {
    const MainWindowState& m = state().win;
    if (m.popup_at) {
        if (const int i = which(node, "popup", m.popup.size()); i >= 0) return std::pair{nav::Area::popup, i};
        if (const int i = which(node, "popup-sub", 64); i >= 0) return std::pair{nav::Area::popup_sub, i};
        if (const int i = which(node, "popup-sub2", 64); i >= 0) return std::pair{nav::Area::popup_sub2, i};
        return std::nullopt;
    }
    if (m.menu_open < 0) return std::nullopt;
    if (const int i = which(node, "menubar", 16); i >= 0) return std::pair{nav::Area::menubar, i};
    if (const int i = which(node, "menu", 64); i >= 0) return std::pair{nav::Area::menu, i};
    if (const int i = which(node, "submenu", 64); i >= 0) return std::pair{nav::Area::submenu, i};
    return std::nullopt;
}

Cmd App::handle(msg::Over o) {
    MainWindowState& m = state().win;
    if (const auto a = menu_area(o.node); a && o.in) (void)nav::hover(m, a->first, a->second);
    // names and links are nodes of their own inside the chat: going from one
    // to the text beside it is leaving the one and entering the other, in
    // either order. The chat is left when the node last entered is
    static std::uint64_t in_chat = 0;
    const bool chat = m.sess.chat.link_at(o.node) != nullptr || o.node == node_id("chat") || o.node == node_id("chat", 3) || o.node == node_id("chat", 4);
    if (o.in) { in_chat = chat ? o.node : 0; w().over_chat = chat; }
    else if (o.node == in_chat || (chat && in_chat == 0)) { in_chat = 0; w().over_chat = false; }
    w().over_cover = o.in && (m.go.open || m.viewer.open);
    return {};
}

Cmd App::handle(msg::Click c) {
    State& s = state();
    MainWindowState& m = s.win;
    if (m.go.open) {
        // a row is gone to; anywhere else than on the panel closes it
        if (const int i = which(c.node, "go", m.go.list.items.size()); i >= 0) return goto_pick(i);
        if (c.node != node_id("go-in") && c.node != node_id("go-area") && c.node != node_id("go-card")) goto_close();
        return {};
    }
    if (m.viewer.open) return viewer_click(c);
    if (c.right) return right_click(c);
    const auto a = menu_area(c.node);
    if (m.popup_at) {
        if (!a) { dismiss(); return {}; }
        const int level = a->first == nav::Area::popup ? 0 : a->first == nav::Area::popup_sub ? 1 : 2;
        if (auto e = nav::click_popup(m, level, a->second)) return popup_action(*e);
        return {};
    }
    if (const int i = which(c.node, "menubar", 16); i >= 0) {
        const bool same = m.menu_open == i;
        dismiss();
        if (!same) m.menu_open = i;
        return {};
    }
    if (m.menu_open >= 0) {
        if (!a) { dismiss(); return {}; }
        const int top = m.menu_open;
        if (auto e = nav::click_menu(m, a->first == nav::Area::menu ? 0 : 1, a->second)) return menu_action(*e, top);
        return {};
    }
    {
        std::string copy;
        if (tool_click({c.node, c.count, c.mods.shift, c.mods.ctrl || c.mods.super, c.local}, copy)) return copy.empty() ? Cmd{} : Cmd{WriteClipboard{std::move(copy)}};
    }
    const std::size_t rows = m.chans.size();
    if (const int i = which(c.node, "tree-exp", rows); i >= 0) {
        Buffer& b = *s.bufs.at(s.rows[static_cast<std::size_t>(i)]);
        b.collapsed = !b.collapsed;
        s.stale = true;
    } else if (const int r = std::max(which(c.node, "tree-row", rows), which(c.node, "tab", rows)); r >= 0) show_row(r);
    else if (const int i = which(c.node, "tabctl", 3); i >= 0) {
        // the tab strip's own buttons: back, on, close the current tab
        const Vec2 page{m.tab_scroll.viewport.x * 0.6f, m.tab_scroll.viewport.y * 0.6f};
        if (i == 2) nx_core_close(s.cur);
        else m.tab_scroll.scroll_by(i == 0 ? page : Vec2{-page.x, -page.y});   // as a wheel: up is back
    } else if (const int i = which(c.node, "ulist", m.sess.users.size()); i >= 0) {
        m.sess.user_sel = {i};
        if (c.count >= 2) nx_core_nick_command(s.cur, nx_core_ulist_doubleclick(), m.sess.users[static_cast<std::size_t>(i)].nick.c_str());
    } else if (const int i = which(c.node, "ulbtn", m.ulist_buttons.size()); i >= 0 && !m.sess.user_sel.empty()) {
        const char *name = nullptr, *cmd = nullptr;
        nx_list_get(NX_LIST_BUTTONS, i, &name, &cmd);
        const std::string run = take(cmd);
        std::vector<std::string> nicks;
        for (const int u : m.sess.user_sel) if (u < static_cast<int>(m.sess.users.size())) nicks.push_back(m.sess.users[static_cast<std::size_t>(u)].nick);
        if (run.find('%') == std::string::npos && !nicks.empty()) nicks.resize(1);      // not about a nick: once
        for (const std::string& n : nicks) nx_core_nick_command(s.cur, run.c_str(), n.c_str());
    } else if (c.node == node_id("reply")) { if (Buffer* b = s.front()) { b->reply_to.clear(); s.stale = true; } }
    else if (c.node == node_id("chat", 1)) { m.sess.chat.scroll.offset.y = 1.0e9f; m.sess.chat.new_lines = 0; }
    else if (c.node == node_id("chat", 4)) nx_core_sending_stop(s.cur);
    else if (c.node == node_id("chat", 2)) show_chat_line(m.sess.chat.marker_after);
    else if (c.node == node_id("chat", 3)) { if (const std::string id = line_msgid(m.sess.chat.hover_line); !id.empty()) nx_ui_reply_pick(s.cur, id.c_str()); }
    else if (const int i = which(c.node, "search", 7); i >= 0) {
        SearchState& f = m.sess.search;
        if (i == 0) find_close();
        else if (i == 2 || i == 3) find(i == 2 ? -1 : 1);
        else if (i == 4) f.highlight_all = !f.highlight_all;
        else if (i == 5) f.match_case = !f.match_case;
        else if (i == 6) f.regex = !f.regex;
    }
    // a link that text was selected from isn't being opened
    else if (const ChatLink* on = m.sess.chat.link_at(c.node)) {
        // a click on a name is that person's menu; on a channel, going there; on a picture's
        // address, seeing it (Ctrl: in the browser); on another, opening it
        const std::string what = on->what;
        if (m.sess.chat.has_selection()) ;
        else if (link_kind(what) == link_nick) chat_nick_menu(what.substr(1));
        else if (link_kind(what) == link_channel) nx_core_command(s.cur, ("join " + what.substr(1)).c_str());
        else if (is_picture(what) && !c.mods.ctrl && !c.mods.super) viewer_open(what, true);
        else nx_core_open_url(what.c_str());
    }
    else if (const int i = which(c.node, "cmd", m.sess.cmd.items.size()); i >= 0) cmd_insert(i);
    else if (const int i = which(c.node, "q", 2); i >= 0) answer(i == 1 || (!s.questions.empty() && s.questions.front().kind == Question::message));
    else netlist_click(c);
    return {};
}

}  // namespace nx::gui
