// SPDX-License-Identifier: MIT
// mouse.cpp: clicks, drags and hover

#include "ui.hpp"

namespace nx::tui {

Area Ui::area_at(int x, int y) const {
    if (show_menu && r_menu.has(x, y)) return Area::MenuBar;
    if (r_topic.has(x, y)) return Area::Topic;
    if (r_tree.has(x, y)) return Area::Tree;
    if (r_tree_div.has(x, y)) return Area::TreeDivider;
    if (r_strip.has(x, y)) return Area::Strip;
    if (r_chat.has(x, y)) return Area::Chat;
    if (r_users_div.has(x, y)) return Area::UsersDivider;
    if (r_users.has(x, y)) return Area::Users;
    if (r_status.has(x, y)) return Area::Status;
    if (r_input.has(x, y)) return Area::Input;
    return Area::None;
}

void Ui::hover(int x, int y) {
    Buffer* b = current();
    const Area a = area_at(x, y);
    bool changed = a != hover_area;
    hover_area = a;
    // the chat: a link, nick or channel word
    if (b) {
        std::optional<ChatView::Hit> h;
        bool linkish = false;
        if (a == Area::Chat) {
            h = b->view.hit(x - r_chat.x, y - r_chat.y);
            if (h) {
                auto w = ChatView::word_at(b->chat, *h);
                const int type = w ? nx_core_word_type(cur, w->text.c_str()) : 0;
                linkish = w && (h->in_left || (type >= 1 && type <= 6));
            }
        }
        changed |= b->view.set_hover(b->chat, h, linkish);
    }
    std::optional<std::uintptr_t> tk;
    if (a == Area::Tree) tk = tree.key_at_row(y - r_tree.y);
    else if (a == Area::Strip) tk = tree.key_at_col(x);
    changed |= tree.set_hover(tk);
    changed |= users.set_hover(a == Area::Users ? users.nick_at_row(y - r_users.y) : std::nullopt);
    const auto sh = a == Area::Status ? status_at(x) : StatusBar::Hot::None;
    changed |= sh != status_hot;
    status_hot = sh;
    // the pointer's shape (OSC 22, kitty/foot/WezTerm/Ghostty; ignored
    // elsewhere): a hand on what clicks, ↔ on a divider, I-beam on text
    const char* shape = "default";
    if (a == Area::TreeDivider || a == Area::UsersDivider) shape = "ew-resize";
    else if (tk || (a == Area::Users && users.nick_at_row(y - r_users.y)) || sh != StatusBar::Hot::None
             || a == Area::MenuBar) shape = "pointer";
    else if (a == Area::Chat) shape = b && b->view.hovering() ? "pointer" : "text";
    else if (a == Area::Input) shape = "text";
    set_pointer(shape);
    if (changed) dirty = true;
}

void Ui::set_pointer(const char* shape) {
    if (pointer_now == shape) return;
    pointer_now = shape;
    effects.push_back(Cmd{maya::EmitHostSequence{std::string("\x1b]22;") + shape + "\x1b\\"}});
}

StatusBar::Hot Ui::status_at(int x) const {
    for (const auto& [span, h] : status_spans)
        if (x >= span.first && x < span.second) return h;
    return StatusBar::Hot::None;
}

void Ui::mouse(const maya::MouseEvent& m) {
    const int x = m.x.value, y = m.y.value;
    Buffer* b = current();

    if (dialog.is_open()) {
        const auto o = dialog.mouse(m);
        if (o != Dialog::Outcome::Open) dialog_done(o);
        return;
    }
    if (preview.open) {
        preview_mouse(m);
        return;
    }
    if (netlist.is_open()) {
        netlist.mouse(m);
        if (!netlist.flash.empty()) { flash(netlist.flash); netlist.flash.clear(); }
        if (netlist.bouncer_from != -2) { bouncer.open(netlist.bouncer_from); netlist.bouncer_from = -2; }
        return;
    }
    if (prefs.is_open()) { prefs.mouse(m); after_prefs(); return; }
    if (chanlist.is_open()) { chanlist.mouse(m); return; }
    if (people.is_open()) { people.mouse(m); return; }
    if (transfers.is_open()) { transfers.mouse(m); return; }
    if (tools.is_open()) { tools.mouse(m); after_tools(); return; }
    if (bouncer.is_open()) { bouncer.mouse(m); return; }
    if (ctx.is_open()) {
        const auto o = ctx.mouse(m);
        if (o == Menu::Outcome::Activated) act(ctx.activated());
        // a click outside closes the menu AND does nothing else
        return;
    }
    if (show_menu || menubar.is_open()) {
        maya::MouseEvent mm = m;
        if (!show_menu) mm.y = maya::Rows{y + 1};
        if (auto o = menubar.mouse(mm)) {
            if (*o == Menu::Outcome::Activated) act(menubar.activated());
            return;
        }
    }
    if (switcher.is_open()) {
        switcher_done(switcher.mouse(m, x - r_chat.x - layout.switcher_at_x, y - r_chat.y - layout.switcher_at_y));
        return;
    }

    // hover (no button down, no drag): underline what a click would act on
    if (cmdpop_h > 0 && x >= cmdpop_x && x < cmdpop_x + cmdpop_w && y >= cmdpop_y && y < cmdpop_y + cmdpop_h) {
        // the command popup: hover marks a row, a click fills it in
        if (m.kind == MouseEventKind::Move && m.button == MouseButton::None) { cmdpop.hover_row(y - cmdpop_y); return; }
        if (m.button == MouseButton::ScrollUp || m.button == MouseButton::ScrollDown) {
            cmdpop.move(m.button == MouseButton::ScrollUp ? -1 : 1);
            cmdpop_details();
            return;
        }
        if (m.kind == MouseEventKind::Press && m.button == MouseButton::Left) {
            if (cmdpop.item_at_row(y - cmdpop_y)) cmdpop_fill();
            return;
        }
        return;
    }
    if (drag == Drag::None && m.kind == MouseEventKind::Move && m.button == MouseButton::None) {
        hover(x, y);
        return;
    }

    // multi-click detection (double / triple)
    const auto now = std::chrono::steady_clock::now();
    if (m.kind == MouseEventKind::Press && m.button == MouseButton::Left) {
        if (now - last_click < std::chrono::milliseconds(400) && std::abs(x - last_click_x) <= 1 && y == last_click_y) ++clicks;
        else clicks = 1;
        last_click = now; last_click_x = x; last_click_y = y;
    }

    // drags in progress
    if (drag != Drag::None) {
        if (m.kind == MouseEventKind::Move) {
            switch (drag) {
            case Drag::TreeDiv:
                layout.tree_width = layout.switcher == MainLayout::Switcher::TreeRight
                                        ? std::clamp(W - 1 - x, 8, W / 2) : std::clamp(x, 8, W / 2);
                break;
            case Drag::UsersDiv: layout.users_width = std::clamp(W - x - 1, 8, W / 2); break;
            case Drag::Select:
                if (b) {
                    // drag past the top/bottom scrolls
                    if (y < r_chat.y) b->view.scroll(b->chat, 1);
                    if (y >= r_chat.y + r_chat.h) b->view.scroll(b->chat, -1);
                    const int cy = std::clamp(y - r_chat.y, 0, r_chat.h - 1);
                    if (auto h = b->view.hit(x - r_chat.x, cy)) b->view.select_extend(*h);
                }
                break;
            default: break;
            }
            return;
        }
        if (m.kind == MouseEventKind::Release) {
            if (drag == Drag::Select && b && b->view.has_selection())
                copy(b->view.selection_text(b->chat));      // text_autocopy_text
            if (drag == Drag::TreeDiv) nx_core_tui_set("tree_width", std::to_string(layout.tree_width).c_str());
            if (drag == Drag::UsersDiv) nx_core_tui_set("users_width", std::to_string(layout.users_width).c_str());
            drag = Drag::None;
            return;
        }
    }

    const Area a = area_at(x, y);
    const bool wheel_up = m.button == MouseButton::ScrollUp, wheel_dn = m.button == MouseButton::ScrollDown;
    const bool left = m.button == MouseButton::Left && m.kind == MouseEventKind::Press;
    const bool right = m.button == MouseButton::Right && m.kind == MouseEventKind::Press;
    const bool middle = m.button == MouseButton::Middle && m.kind == MouseEventKind::Press;

    switch (a) {
    case Area::Topic:
        if (left && clicks >= 2) act(A_Topic);
        else if (right && b) {
            ctx_kind = 7;
            ctx.open({{"Edit Topic…", "", A_Topic}, {"Copy Topic", "", A_InputCopy, -1, false}}, x, y + 1);
        }
        break;
    case Area::Tree: {
        const int row = y - r_tree.y;
        if (wheel_up || wheel_dn) { tree.move(wheel_up ? -1 : 1); break; }
        auto k = tree.key_at_row(row);
        if (!k) break;
        if (left) {
            const Buffer* tb = buf(*k);
            // the ▾/▸ of a network toggles it
            if (tb && tb->kind == ChanKind::Server && x - r_tree.x <= 2) { tree.select_key(*k); tree.toggle_collapse(); }
            else switch_to(*k);
            focus = Pane::Input;
        } else if (right) {
            open_tree_menu(*k, x, y);
        } else if (middle) {
            close_buffer(*k);
        }
        break;
    }
    case Area::TreeDivider:
        if (left && clicks >= 2) { layout.show_tree = false; build_menubar(); }
        else if (left) drag = Drag::TreeDiv;
        break;
    case Area::UsersDivider:
        if (left && clicks >= 2) { layout.show_users = false; build_menubar(); }
        else if (left) drag = Drag::UsersDiv;
        break;
    case Area::Strip: {
        // the GUI's tabs: wheel steps (gui_tab_scrollchans), click picks,
        // right-click its menu, middle-click closes (gui_tab_middleclose)
        if (wheel_up || wheel_dn) { step_buffer(wheel_up ? -1 : 1); break; }
        auto k = tree.key_at_col(x);
        if (!k) break;
        if (left) { switch_to(*k); focus = Pane::Input; }
        else if (right) open_tree_menu(*k, x, y);
        else if (middle && nx_core_pref_int("gui_tab_middleclose")) close_buffer(*k);
        break;
    }
    case Area::Users: {
        const int row = y - r_users.y;
        if (wheel_up || wheel_dn) { users.move(wheel_up ? -3 : 3); break; }
        auto nick = users.nick_at_row(row);
        if (!nick) break;
        users.select_nick(*nick);
        if (left && clicks >= 2) nx_core_nick_command(cur, nx_core_ulist_doubleclick(), nick->c_str());
        else if (left) focus = Pane::Users;
        else if (right) open_nick_menu(cur, *nick, x, y);
        break;
    }
    case Area::Chat: {
        if (!b) break;
        if (wheel_up) { b->view.scroll(b->chat, 3); break; }
        if (wheel_dn) { b->view.scroll(b->chat, -3); break; }
        auto h = b->view.hit(x - r_chat.x, y - r_chat.y);
        if (middle) { if (!clipboard.empty()) input.paste(clipboard); focus = Pane::Input; break; }
        if (!h) { if (left) b->view.select_clear(); if (right) open_text_menu(x, y); break; }
        auto word = ChatView::word_at(b->chat, *h);
        const int type = word ? nx_core_word_type(cur, word->text.c_str()) : 0;
        const bool is_nick = word && (h->in_left || type == 6);
        const bool is_url = word && (type == 1 || type == 3 || type == 4 || type == 5);
        const bool is_chan = word && type == 2;
        if (right) {
            if (b->view.has_selection()) open_text_menu(x, y);
            else if (is_nick) open_nick_menu(cur, word->text, x, y);
            else if (is_url) open_url_menu(word->text, x, y);
            else if (is_chan) open_chan_menu(word->text, x, y);
            else open_text_menu(x, y);
            break;
        }
        if (!left) break;
        if (clicks == 2) {
            if (is_nick) { nx_core_nick_command(cur, nx_core_ulist_doubleclick(), word->text.c_str()); break; }
            b->view.select_word(b->chat, *h);
            copy(b->view.selection_text(b->chat));
            break;
        }
        if (clicks >= 3) { b->view.select_line(b->chat, *h); copy(b->view.selection_text(b->chat)); break; }
        // a single click: see a picture, open another link (Ctrl+click when the GUI
        // wants a modifier; when it doesn't, that's the browser for a picture too)
        if (is_url && (nx_core_pref_int("gui_url_mod") == 0 || m.mods.ctrl)) {
            const bool browser = m.mods.ctrl && nx_core_pref_int("gui_url_mod") == 0;
            if (!browser && nx_core_pref_int("gui_url_preview") && nx_core_url_is_image(word->text.c_str())) open_preview(word->text, true);
            else nx_core_open_url(word->text.c_str());
            break;
        }
        if (is_chan && m.mods.ctrl) { command("join " + word->text); break; }
        if (is_nick) users.select_nick(word->text);
        b->view.select_begin(*h);
        drag = Drag::Select;
        break;
    }
    case Area::Status: {
        if (!left) break;
        switch (status_at(x)) {
        case StatusBar::Hot::Below: if (b) b->view.to_bottom(); break;
        case StatusBar::Hot::Network: netlist.open(); break;
        case StatusBar::Hot::Hint0: build_menubar(); menubar.open(0); break;
        case StatusBar::Hot::Hint1: open_palette(); break;
        case StatusBar::Hot::Hint2: show_keys(); break;
        default:
            if (x < W / 2) { if (Network* n = cur_net()) command(n->away ? "back" : "away"); }
            break;
        }
        break;
    }
    case Area::Input:
        if (middle) { if (!clipboard.empty()) input.paste(clipboard); }
        else if (right) open_input_menu(x, y - 5);   // above the framed input
        else if (wheel_up || wheel_dn) input.key(maya::KeyEvent{wheel_up ? SpecialKey::Up : SpecialKey::Down, {}, ""});
        else if (left) {
            // place the caret: the column past the prompt
            const int col = x - r_input.x - display_width(input_prompt_text());
            std::size_t at = 0;
            int w = 0;
            const std::string& t = input.text();
            while (at < t.size() && w < col) { w += glyph_width(t, at); at += utf8_len(static_cast<unsigned char>(t[at])); }
            input.set(t, at);
        }
        focus = Pane::Input;
        break;
    default:
        break;
    }
}

void Ui::input_event(maya::MouseEvent m) {
    // maya reports cells 1-based (as the terminal does); everything here
    // is 0-based, the way frames are laid out
    m.x = maya::Columns{m.x.value - 1};
    m.y = maya::Rows{m.y.value - 1};
    if (std::getenv("NX_TUI_TRACE"))
        std::fprintf(stderr, "mouse b=%d k=%d x=%d y=%d\n", static_cast<int>(m.button), static_cast<int>(m.kind), m.x.value, m.y.value);
    mouse(m);
}

}  // namespace nx::tui
