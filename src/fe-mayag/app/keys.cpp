// SPDX-License-Identifier: MIT
// keys.cpp: keys, typing, and keybindings.conf

#include "app.hpp"

namespace nx::gui {

Cmd App::handle(msg::Typed t) {
    if (std::exchange(w().eat_text, false)) return {};
    if (pickers_type(t.window, t.text)) return {};
    if (t.window == 0) {
        if (nav::any_open(state().win)) return {};
        if (state().win.go.open) { goto_type(t.text); return {}; }
        if (state().win.viewer.open) { viewer_type(t.text); return {}; }
        if (SessionView& v = state().win.sess; v.search_open && v.search.focused) { edit::insert(v.search.in, t.text); return {}; }
        w().completion.reset();
        state().win.sess.input.caret_on = true;
        edit::insert(state().win.sess.input, t.text);
        after_edit();
    } else {
        // typing in the Network List looks for a network
        if (t.window == netlist_window && w().entry.id.empty()) entry_focus("nl-find", 0, false);
        if (!w().entry.id.empty()) { edit::insert(w().entry.in, t.text); entry_changed(); }
    }
    return {};
}

Cmd App::handle(msg::Compose c) {
    if (state().win.go.open || state().win.viewer.open) return {};
    InputState& in = state().win.sess.input;
    in.compose = std::move(c.text);
    in.compose_caret = c.caret;
    return {};
}

Cmd App::handle(msg::Pasted p) {
    const SessionView& v = state().win.sess;
    if (p.window == 0 && !state().win.go.open && !state().win.viewer.open && !(v.search_open && v.search.focused)) { paste(p.text); return {}; }
    std::erase_if(p.text, [](char c) { return c == '\n' || c == '\r'; });
    return handle(msg::Typed{p.window, std::move(p.text)});
}

/// The keys every line of text takes; false: not one of them.
bool App::edit_key(InputState& in, const msg::KeyDown& k, bool& changed) {
    const bool cmd = k.mods.ctrl || k.mods.super;
    // macOS: Cmd goes to the line's ends, Option by words; elsewhere Ctrl by words
    const bool ends = k.mods.super, word = k.mods.ctrl || k.mods.alt;
    switch (k.key) {
        case Key::left: edit::move(in, ends ? edit::Move::home : word ? edit::Move::word_left : edit::Move::left, k.mods.shift); return true;
        case Key::right: edit::move(in, ends ? edit::Move::end : word ? edit::Move::word_right : edit::Move::right, k.mods.shift); return true;
        case Key::home: edit::move(in, edit::Move::home, k.mods.shift); return true;
        case Key::end: edit::move(in, edit::Move::end, k.mods.shift); return true;
        case Key::backspace: edit::backspace(in, word); changed = true; return true;
        case Key::del: edit::delete_forward(in); changed = true; return true;
        case Key::a: if (cmd) { edit::select_all(in); return true; } return false;
        default: return false;
    }
}

Cmd App::window_key(const msg::KeyDown& k) {
    const bool cmd = k.mods.ctrl || k.mods.super;
    InputState& in = w().entry.in;
    const auto t = tool_of(k.window);
    if (pickers_key(k.window, k.key)) return {};
    if (t && tool_key(*t, k.key, k.mods)) return {};
    if (t && k.key == Key::escape && tool(*t).ls.edit_row >= 0) { tool(*t).ls.edit_row = -1; w().entry = {}; return {}; }
    if (k.key == Key::escape || (cmd && k.key == Key::w)) {
        if (k.key == Key::escape && (w().nl.edit_row >= 0 || w().ne.edit_row >= 0)) { w().nl.edit_row = w().ne.edit_row = -1; w().entry = {}; return {}; }
        return handle(msg::Close{k.window});
    }
    if (k.key == Key::enter) {
        if (k.window == question_window) answer(true);
        else if (t) { if (tool(*t).ls.edit_row >= 0) { entry_commit(); w().entry = {}; } }
        else if (w().nl.edit_row >= 0 || w().ne.edit_row >= 0) { entry_commit(); w().entry = {}; entry_show(); }
        else if (k.window == netlist_window) { netlist_connect(); }
        return {};
    }
    if (k.window == netlist_window && (k.key == Key::up || k.key == Key::down)) {
        const int n = static_cast<int>(w().nl.networks.size());
        if (n > 0) w().nl.selected = std::clamp(w().nl.selected + (k.key == Key::down ? 1 : -1), 0, n - 1);
        keep_in_view(w().nl.scroll, w().nl.selected, n);
        return {};
    }
    if (k.window == netlist_window && k.key == Key::del && w().entry.id.empty()) return handle(msg::Click{node_id("nl-btn", 1), 1, false, {}});
    if (w().entry.id.empty()) return {};
    if (k.key == Key::tab && (w().entry.id == "nl-user" || w().entry.id == "ne-entry")) {
        const std::size_t n = w().entry.id == "nl-user" ? 4 : 5;
        entry_focus(std::string{w().entry.id}, (w().entry.i + (k.mods.shift ? n - 1 : 1)) % n, true);
        return {};
    }
    if (cmd && k.key == Key::v) return paste_from_clipboard(k.window);
    // a password is never put on the clipboard
    if (cmd && k.key == Key::c && in.has_selection() && !w().entry.is("ne-entry", 4) && !bouncers_password(w().entry)) return Cmd{WriteClipboard{edit::selected_text(in)}};
    bool changed = false;
    if (edit_key(in, k, changed)) { if (changed) entry_changed(); else entry_show(); }
    return {};
}

/// A key while the find bar has the caret; false: it's everybody's.
bool App::find_key(const msg::KeyDown& k, Cmd& out) {
    SearchState& f = state().win.sess.search;
    const bool cmd = k.mods.ctrl || k.mods.super;
    f.in.caret_on = true;
    if (cmd && k.key == Key::v) { out = paste_from_clipboard(0); return true; }
    if (cmd && k.key == Key::c && f.in.has_selection()) { out = Cmd{WriteClipboard{edit::selected_text(f.in)}}; return true; }
    if (cmd && k.key == Key::f) { edit::select_all(f.in); return true; }
    bool changed = false;
    if (edit_key(f.in, k, changed)) return true;
    switch (k.key) {
        case Key::escape: find_close(); return true;
        case Key::tab: f.focused = false; return true;
        // up is back, to what was said before
        case Key::enter: find(k.mods.shift ? 1 : -1); return true;
        case Key::up: case Key::down: find(k.key == Key::up ? -1 : 1); return true;
        default: return false;
    }
}

/// The key's name in keybindings.conf (a GDK keyval's).
std::string App::key_name(Key k) {
    if (k >= Key::a && k <= Key::z) return {static_cast<char>('a' + (static_cast<int>(k) - static_cast<int>(Key::a)))};
    if (k >= Key::n0 && k <= Key::n9) return {static_cast<char>('0' + (static_cast<int>(k) - static_cast<int>(Key::n0)))};
    if (k >= Key::f1 && k <= Key::f12) return "F" + std::to_string(1 + static_cast<int>(k) - static_cast<int>(Key::f1));
    switch (k) {
        case Key::page_up: return "Page_Up"; case Key::page_down: return "Page_Down"; case Key::home: return "Home"; case Key::end: return "End";
        case Key::up: return "Up"; case Key::down: return "Down"; case Key::left: return "Left"; case Key::right: return "Right";
        case Key::tab: return "Tab"; case Key::grave: return "grave"; case Key::space: return "space"; case Key::insert: return "Insert";
        case Key::minus: return "minus"; case Key::equal: return "equal"; case Key::comma: return "comma"; case Key::period: return "period";
        default: return {};
    }
}

/// Do what keybindings.conf has for this key; false when it has nothing,
/// or it's a key the code below does (history, completion, Return).
bool App::binding(const msg::KeyDown& k, Cmd& out) {
    const int mods = (k.mods.ctrl || k.mods.super ? NX_KMOD_CTRL : 0) | (k.mods.alt ? NX_KMOD_ALT : 0) | (k.mods.shift ? NX_KMOD_SHIFT : 0);
    const std::string name = key_name(k.key);
    if (name.empty()) return false;
    State& s = state();
    for (int i = 0; i < nx_core_keybind_count(); ++i) {
        nx_keybind b;
        nx_core_keybind_get(i, &b);
        if (b.mods != mods || strcasecmp(b.key, name.c_str()) != 0) continue;
        const std::string d1 = take(b.d1), d2 = take(b.d2);
        const int n = std::atoi(d1.c_str());
        InputState& in = s.win.sess.input;
        ScrollState& sc = s.win.sess.chat.scroll;
        const float page = std::max(sc.viewport.y - 20, 40.0f), step = std::round(s.prefs.text_size * 1.25f);
        switch (b.action) {
            case NX_KA_COMMAND: nx_core_run_typed(s.cur, d1.c_str()); return true;
            case NX_KA_PAGE:
                if (d1 == "auto") { if (const nx_key to = nx_core_lastact()) s.show(to, true); }
                else if (!d2.empty() && n != 0) cycle(n);
                else show_row(n - 1);
                return true;
            case NX_KA_INSERT: edit::insert(in, d1); after_edit(); return true;
            case NX_KA_SET_BUFFER: edit::clear(in); edit::insert(in, d1); after_edit(); return true;
            case NX_KA_SCROLL:
                if (d1 == "Top") scroll_chat(1.0e9f);
                else if (d1 == "Bottom") { sc.offset.y = 1.0e9f; s.win.sess.chat.new_lines = 0; }
                else if (d1 == "Up" || d1 == "Down") scroll_chat(d1 == "Up" ? page : -page);
                else scroll_chat(-step * static_cast<float>(n));
                return true;
            case NX_KA_NICK_SELECT: {
                auto& sel = s.win.sess.user_sel;
                const int users = static_cast<int>(s.win.sess.users.size());
                if (users > 0) sel = {std::clamp((sel.empty() ? -1 : sel.front()) + (d1 == "Up" ? -1 : 1), 0, users - 1)};
                return true;
            }
            case NX_KA_TAB_LEFT: case NX_KA_TAB_RIGHT: move_tab(b.action == NX_KA_TAB_LEFT ? -1 : 1); return true;
            case NX_KA_FAMILY_LEFT: case NX_KA_FAMILY_RIGHT: move_family(b.action == NX_KA_FAMILY_LEFT ? -1 : 1); return true;
            case NX_KA_PUSH_HISTORY: w().history.push(in.text); edit::clear(in); return true;
            default: return false;
        }
    }
    (void)out;
    return false;
}

Cmd App::handle(msg::KeyDown k) {
    if (k.window != 0) return window_key(k);
    State& s = state();
    MainWindowState& m = s.win;
    InputState& in = m.sess.input;
    const bool cmd = k.mods.ctrl || k.mods.super;
#ifdef __APPLE__
    // the system's: minimize, hide, full screen
    if (k.mods.super && (k.key == Key::m || k.key == Key::h || k.mods.ctrl)) return {};
#endif
    in.caret_on = true;
    w().blinks = 16;
    w().eat_text = false;
    if (m.go.open) return goto_key(k);
    if (m.viewer.open) return viewer_key(k);
    if (nav::any_open(m) || k.key == Key::f10) {
        const bool popup = m.popup_at.has_value();
        const int top = m.menu_open;
        if (auto e = nav::key(m, k.key)) return popup ? popup_action(*e) : menu_action(*e, top);
        return {};
    }
    if (Cmd out; m.sess.search_open && m.sess.search.focused && find_key(k, out)) return out;
    if (k.key != Key::tab) w().completion.reset();
    if (m.sess.cmd_open && !m.sess.cmd.items.empty() && !cmd && !k.mods.alt) {
        CmdPopupState& cp = m.sess.cmd;
        const int n = static_cast<int>(cp.items.size());
        if (k.key == Key::up || k.key == Key::down) {
            cp.selected = (cp.selected + (k.key == Key::down ? 1 : -1) + n) % n;
            w().cmd_picked = true;
            cmd_reveal(cp, look().ui_size);
            return {};
        }
        if (k.key == Key::tab) { cmd_insert(cp.selected); return {}; }
        // Enter takes the one that's lit, when that's what Enter is for here:
        // one chosen with the arrows, or a command begun and not finished
        // ("/jo": /join). A command typed out goes as it is.
        if (k.key == Key::enter && !k.mods.shift && cmd_enter_takes()) { cmd_insert(cp.selected); return {}; }
        if (k.key == Key::escape) { m.sess.cmd_open = false; return {}; }
    }
    if (Cmd out; binding(k, out)) { w().eat_text = k.mods.alt; return out; }
    if (k.mods.alt && k.key == Key::a) { w().eat_text = true; return action("Marked Away"); }
    if (cmd) {
        switch (k.key) {
            case Key::c: if (k.mods.shift || !in.has_selection()) return copy_chat(); return Cmd{WriteClipboard{edit::selected_text(in)}};
            case Key::x: {
                if (!in.has_selection()) return {};
                std::string t = edit::selected_text(in);
                edit::cut_selection(in);
                after_edit();
                return Cmd{WriteClipboard{std::move(t)}};
            }
            case Key::v: return paste_from_clipboard(0);
            case Key::z: undo_step(!k.mods.shift); return {};
            case Key::s: return action("Network List");
            case Key::t: return action("Server Tab");
            case Key::w: return action("Close");
            case Key::q: return action("Quit");
            case Key::f: return action("Search Text...");
            case Key::p: return action("Go To...");
            case Key::g: find(k.mods.shift ? -1 : 1); return {};
            case Key::m: return action(k.mods.shift ? "Move to Marker Line" : "Reset Marker Line");
            case Key::equal: zoom(1); return {};
            case Key::minus: zoom(-1); return {};
            case Key::n0: zoom(0); return {};
            case Key::f9: return action("Menu Bar");
            case Key::f7: return action("User List");
            case Key::comma: return action("Preferences");
            default: break;
        }
    }
    bool changed = false;
    if (edit_key(in, k, changed)) { if (changed) after_edit(); return {}; }
    switch (k.key) {
        // a line of the same message; Return by itself sends it all
        case Key::enter: if (k.mods.shift || k.mods.alt) { edit::insert(in, "\n"); after_edit(); } else submit(); break;
        case Key::tab: complete(); after_edit(); break;
        case Key::up: if (!edit::step_row(in, -1, k.mods.shift)) w().history.step(in, -1); break;
        case Key::down: if (!edit::step_row(in, 1, k.mods.shift)) w().history.step(in, 1); break;
        case Key::f1: return action("Contents");
        case Key::f11: return action("Fullscreen");
        case Key::page_up: case Key::page_down: {
            const float page = std::max(m.sess.chat.scroll.viewport.y - 20, 40.0f);
            scroll_chat(k.key == Key::page_up ? page : -page);
            break;
        }
        case Key::escape:
            if (Buffer* b = s.front(); b && !b->reply_to.empty()) { b->reply_to.clear(); s.stale = true; }
            else if (m.sess.search_open) find_close();
            else if (m.sess.chat.has_selection()) chat_select::clear(m.sess.chat);
            in.sel_anchor = -1;
            break;
        default: break;
    }
    return {};
}

}  // namespace nx::gui
