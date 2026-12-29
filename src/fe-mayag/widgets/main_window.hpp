// SPDX-License-Identifier: MIT
#pragma once
// main_window.hpp — the whole main window
//
//   ┌ menu bar ─────────────────────────────────────────────┐  3px under it
//   │ tree    │ topic bar [modes]                  │ 3 ops… │
//   │ (left   │ chat                               │ user   │
//   │  pane)  │ [search bar] [reply bar]           │ list   │
//   │         │ [nick] [input box             ]    │ meters │
//   │         │ typing…                            │ buttons│
//   └─────────┴────────────────────────────────────┴────────┘
//
// Panes are split by 1px @borders handles; the switcher and the user list go
// where gui_tab_pos / gui_ulist_pos put them, sharing a side stacked (a
// vertical pane). Tabs at the top or bottom span the window. The chat column
// is a box with 3px spacing; the user list column 1px.

#include "chanview.hpp"
#include "cmdpopup.hpp"
#include "inputbar.hpp"
#include "menu.hpp"
#include "popups.hpp"
#include "userlist.hpp"
#include "xtext.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nx::kit::ui {

struct SessionView {
    enum Type { server, channel, dialog } type = channel;
    std::string network = "Libera.Chat";
    std::string topic;
    std::string modes = "+nt";
    ChatState chat;
    std::vector<User> users;
    std::vector<int> user_sel;
    ScrollState user_scroll{};
    InputState input;
    ModeState mode_state;
    bool search_open = false;
    SearchState search;
    bool reply_open = false;
    std::string reply_nick, reply_quote;
    bool cmd_open = false;
    CmdPopupState cmd;
    float lag = 0.12f, throttle = 0.0f;
};

/// Where one menu of an open chain goes: its rows' id, what it shows, and its
/// box in the main window (logical px).
struct MenuPlace {
    std::string id;
    std::vector<MenuEntry> items;
    int hover = -1, open_sub = -1;
    Vec2 at{}, size{};
    float max_h = 0;
    std::optional<float> alt_x{};   ///< in a window of its own: x when `at` leaves the screen (a submenu's other side)
};

struct MainWindowState {
    std::vector<ChanItem> chans;
    int current = 1;
    ScrollState tree_scroll{};
    ScrollState tab_scroll{};   ///< the tab strip (sideways across the window, down a side)
    SessionView sess;
    MenuState menu;
    int menu_open = -1, menu_hover = -1, sub_open = -1, menu_sub_hover = -1;
    std::vector<std::string> ulist_buttons{"Op", "DeOp", "Ban", "Kick", "Sendfile", "Dialog"};
    /// where each tab is along the strip (written by main_window as it draws)
    mutable std::vector<std::pair<float, float>> tab_spans{};
    /// menus in windows of their own (where the platform has popup windows):
    /// main_window() places them here instead of drawing them, and the
    /// program opens a popup window for each
    bool menu_windows = false;
    mutable std::vector<MenuPlace> menu_places{};
    std::optional<Vec2> popup_at;           ///< a right-click menu, where it was asked for
    std::vector<MenuEntry> popup;
    int popup_hover = -1, popup_sub = -1, popup_sub_hover = -1, popup_sub2 = -1;
    /// a tooltip pinned by the program (gadgets the view knows show their
    /// own while hovered)
    std::optional<std::pair<std::string, Vec2>> tooltip;
    /// the link preview, while the pointer rests on an image link
    std::optional<Vec2> preview_at;
    PreviewImage preview{};
};

namespace detail {

/// A pane divider: 1px of @borders, grabbable 4px either side of it (as
/// GtkPaned's handle extends its input area). id_of("pane", i).
[[nodiscard]] inline Node pane_handle_v(const Ui& u, std::size_t i) {
    const bool hot = u.hov("pane", i) || u.prs("pane", i);
    if (u.L.gtk2()) {
        // GtkPaned's 6px handle in the window colour, three grip dots mid-way
        std::vector<Node> dots;
        for (int d = 0; d < 3; ++d)
            dots.push_back((box() | size(2, 2) | bg(u.L.shade(hot ? 0.4f : 0.55f))
                            | shadow(0, colors::white.fade(u.L.dark ? 0.1f : 0.8f), {1, 1})).build());
        Node n = (v_list(std::move(dots), 2) | center | width(6) | fill_height() | bg(u.L.ui.bg)).build();
        n.style().id = node_id("pane", i);
        n.style().cursor = CursorShape::col_resize;
        return n;
    }
    Node hit = (box() | size(px(9), pct(100)) | absolute(-4, 0)).build();
    hit.style().id = node_id("pane", i);
    hit.style().cursor = CursorShape::col_resize;
    const Rgb rule = u.L.modern() ? paint::hair(u.L, hot ? 0.4f : 0.11f) : hot ? mix(u.L.ui.borders, u.L.ui.fg, 0.3f) : u.L.ui.borders;
    return (z(box() | width(1) | fill_height() | bg(rule), node(std::move(hit)))
            | width(1) | fill_height()).build();
}
[[nodiscard]] inline Node pane_handle_h(const Ui& u) {
    if (u.L.gtk2()) return (box() | height(4) | bg(u.L.ui.bg)).build();
    return hline(u.L.modern() ? paint::hair(u.L, 0.11f) : u.L.ui.borders);
}

/// y of row `i` in a menu popup
[[nodiscard]] inline float menu_row_y(const Ui& u, const std::vector<MenuEntry>& items, int i) {
    float y = menu_inset(u);   // the border and padding
    for (int k = 0; k < i && k < static_cast<int>(items.size()); ++k)
        y += items[static_cast<std::size_t>(k)].kind == MenuEntry::separator ? menu_separator_height(u) : menu_row_height(u);
    return y;
}

[[nodiscard]] inline float menu_width(const Ui& u, const std::vector<MenuEntry>& items) {
    float w = 160;
    for (const MenuEntry& e : items) {
        float x = 30 + u.advance(mnemonic_strip(e.label), u.L.ui_size, false) + 8;
        if (!e.accel.empty()) x += 24 + u.advance(e.accel, u.L.ui_size, false);
        if (e.kind == MenuEntry::submenu) x += 30;
        w = std::max(w, std::ceil(x) + 2 * menu_inset(u));
    }
    return w;
}

}  // namespace detail

/// A popup menu with its open submenu (and that one's open submenu) beside
/// it, at (x, y) in the window. Rows: id_of(id, i), id_of(id_sub, i),
/// id_of(id_sub + "2", i). `own_windows`: each menu becomes a window of its
/// own, so it may reach past the main window (the screen keeps it in
/// view); else they slide back inside it.
[[nodiscard]] inline std::vector<MenuPlace> menu_places(const Ui& u, std::string_view id, std::string_view id_sub,
                                                        const std::vector<MenuEntry>& items, Vec2 at, int hover, int sub,
                                                        int sub_hover = -1, int sub2 = -1, bool own_windows = false) {
    std::vector<MenuPlace> out;
    const float w = detail::menu_width(u, items);
    // like GTK, a menu that would leave the window slides back into it (and
    // opens upward when there is no room below)
    const Vec2 win = u.c.size;
    const auto fit = [&](Vec2 p, float mw, float mh, float flip_x) {
        if (own_windows) return p;
        if (win.x > 0 && p.x + mw > win.x) p.x = flip_x >= 0 ? flip_x : std::max(win.x - mw, 0.0f);
        if (win.y > 0 && p.y + mh > win.y) p.y = std::max(win.y - mh, 0.0f);
        return p;
    };
    // a menu taller than the window scrolls (menu_popup's arrows); 4px clear above and below.
    // In windows of their own they may be taller than the main window.
    const float max_h = win.y > 0 ? std::max(win.y - 8.0f, own_windows ? 720.0f : 3 * menu_row_height(u)) : 0.0f;
    const auto full_of = [&](const std::vector<MenuEntry>& m) { return detail::menu_row_y(u, m, static_cast<int>(m.size())) + menu_inset(u); };
    const auto height_of = [&](const std::vector<MenuEntry>& m) { return max_h > 0 ? std::min(full_of(m), max_h) : full_of(m); };
    // where row i of menu `mid` is now (past the up arrow, less what it has scrolled)
    const auto row_at = [&](std::string_view mid, const std::vector<MenuEntry>& m, int i) {
        float y = detail::menu_row_y(u, m, i);
        if (max_h > 0 && full_of(m) > max_h) {
            const ScrollState* sc = u.scroll_for(mid);
            y += menu_scroller_height() - (sc != nullptr ? std::max(sc->offset.y, 0.0f) : 0.0f);
        }
        return y;
    };
    at = fit(at, w, height_of(items), -1);
    if (max_h > 0 && full_of(items) > max_h && !own_windows) at.y = std::max(at.y, 4.0f);
    out.push_back({std::string{id}, items, hover, sub, at, {w, height_of(items)}, max_h});
    if (sub >= 0 && sub < static_cast<int>(items.size()) && items[static_cast<std::size_t>(sub)].kind == MenuEntry::submenu) {
        const auto& sitems = items[static_cast<std::size_t>(sub)].sub;
        const float sw = detail::menu_width(u, sitems);
        const Vec2 sat = fit({at.x + w - 2, at.y + row_at(id, items, sub) - menu_inset(u)}, sw, height_of(sitems),
                             std::max(at.x - sw + 2, 0.0f));
        out.push_back({std::string{id_sub}, sitems, sub_hover, sub2, sat, {sw, height_of(sitems)}, max_h, at.x - sw + 2});
        if (sub2 >= 0 && sub2 < static_cast<int>(sitems.size()) && sitems[static_cast<std::size_t>(sub2)].kind == MenuEntry::submenu) {
            const auto& s2 = sitems[static_cast<std::size_t>(sub2)].sub;
            const float w2 = detail::menu_width(u, s2);
            const bool left_side = sat.x < at.x;
            const Vec2 at2 = fit({left_side ? sat.x - w2 + 2 : sat.x + sw - 2, sat.y + row_at(id_sub, sitems, sub2) - menu_inset(u)},
                                 w2, height_of(s2), std::max(sat.x - w2 + 2, 0.0f));
            out.push_back({std::string{id_sub} + "2", s2, -1, -1, at2, {w2, height_of(s2)}, max_h, sat.x - w2 + 2});
        }
    }
    return out;
}

/// One placed menu, drawn: in the window at its place, or (`own_window`)
/// filling a popup window of its own.
[[nodiscard]] inline Node placed_menu(const Ui& u, const MenuPlace& p, bool own_window = false) {
    Node m = menu_popup(u, p.id, p.items, {.hovered = p.hover, .open_sub = p.open_sub}, p.max_h);
    m.style().layout.width = px(p.size.x);
    if (own_window) return (v(node(std::move(m))) | fill_both() | bg(paint::menu_bg(u.L))).build();
    return (node(std::move(m)) | absolute(p.at.x, p.at.y)).build();
}

/// The chat column: topic bar, chat, search/reply bars, input row.
[[nodiscard]] inline Node chat_column(const Ui& u, const MainWindowState& s, float width_px) {
    const Look& L = u.L;
    const SessionView& sv = s.sess;
    const bool modern = L.modern();
    std::vector<Node> col;
    if (sv.type != SessionView::server && L.prefs.topicbar && s.menu.topicbar)
        col.push_back(topic_bar(u, "topic", "modes", sv.topic, sv.type == SessionView::channel && s.menu.mode_buttons, sv.mode_state));
    else if (sv.type == SessionView::server && s.menu.mode_buttons)
        col.push_back(topic_bar(u, "topic", "modes", {}, true, sv.mode_state));
    col.push_back((node(xtext(u, "chat", sv.chat, width_px - 2)) | grow(1, 1) | min_size(0, 0)).build());
    if (sv.search_open) col.push_back(search_bar(u, "search", sv.search, width_px));
    if (sv.reply_open) {
        Node bar = reply_bar(u, "reply", sv.reply_nick, sv.reply_quote);
        col.push_back(modern ? (v(node(std::move(bar))) | pad(6, 10, 0, 10) | fill_width() | bg(L.pal.bg())).build() : std::move(bar));
    }
    if (modern && L.prefs.input_flush) {
        // the input: a flush bar under the chat, a line between them (lit in a glowing theme)
        col.push_back(paint::input_edge(L, sv.input.focused));
        col.push_back((v(node(input_row(u, "input", "nick", sv.input, width_px))) | fill_width() | bg(L.pal.bg())).build());
    } else if (modern) {
        // framed: a field in the chat's colour with room around it
        col.push_back((v(node(input_row(u, "input", "nick", sv.input, width_px - 20))) | pad(L.dense(8, 6), L.dense(10, 8), L.dense(10, 7), L.dense(10, 8))
                       | fill_width() | bg(L.pal.bg())).build());
    } else {
        col.push_back(input_row(u, "input", "nick", sv.input, width_px));
    }
    Node column = (v_list(std::move(col), modern ? 0.0f : 3.0f) | fill_both()).build();
    if (!sv.cmd_open) return column;
    // the "/" list sits right on top of the input row
    const float input_h = (modern ? L.skin->control_h + 18 : 24.0f) + input_extra(sv.input)
                        + (sv.input.typing.empty() && sv.input.rows.size() < 2 ? 0.0f : std::round(L.ui_size * 1.25f) + 1);
    std::vector<Node> layers;
    layers.push_back(std::move(column));
    const float nick_w = L.prefs.input_nick ? std::round(u.advance(sv.input.nick, L.ui_size, false)) + (modern ? 32.0f : 11.0f) : 0.0f;
    const float left_pad = (modern ? 10.0f : 0.0f) + nick_w;
    const float room = std::max(width_px - left_pad - (modern ? 14.0f : 4.0f), 300.0f);
    layers.push_back((v(spacer(), node(cmd_popup(u, "cmd", sv.cmd, std::min(room, 820.0f))), strut(input_h + (modern ? 6.0f : 3.0f)))
                      | pad(0, 0, 0, left_pad)
                      | size(pct(100), pct(100)) | absolute(0, 0)).build());
    return z(std::move(layers)).build();
}

/// The user list column.
[[nodiscard]] inline Node user_column(const Ui& u, const MainWindowState& s) {
    const Look& L = u.L;
    const SessionView& sv = s.sess;
    int ops = 0;
    for (const User& usr : sv.users) ops += usr.prefix >= Prefix::op;
    std::vector<Node> col;
    if (L.modern()) {
        // a quiet heading over the list; no frames, no meters
        const std::string head = std::format("{} members", sv.users.size()) + (ops > 0 ? std::format(" \u00b7 {} ops", ops) : "");
        col.push_back((h(text_owned(head) | font(std::round(L.ui_size * 0.85f)) | bold | fg(L.pal.fg().fade(L.faint(0.55f))))
                       | pad(L.dense(10, 8), 10, L.dense(6, 4), 10) | fill_width()).build());
        col.push_back((node(user_list(u, "ulist", sv.users, sv.user_sel, &sv.user_scroll)) | grow(1, 1) | min_size(0, 0)).build());
        if (L.prefs.ulist_buttons || s.menu.ulist_buttons) col.push_back(userlist_buttons(u, "ulbtn", s.ulist_buttons));
        return (v_list(std::move(col)) | fill_both() | bg(L.list_bg())).build();
    }
    if (L.prefs.ulist_count) col.push_back(user_count(u, ops, static_cast<int>(sv.users.size())));
    col.push_back((node(frame(u, user_list(u, "ulist", sv.users, sv.user_sel, &sv.user_scroll))) | grow(1, 1) | min_size(0, 0)).build());
    col.push_back(meters(u, sv.lag, sv.throttle));
    if (L.prefs.ulist_buttons || s.menu.ulist_buttons) col.push_back(userlist_buttons(u, "ulbtn", s.ulist_buttons));
    return (v_list(std::move(col), 1) | fill_both()).build();
}

/// The whole window, sized to the frame. `s` must live in the model (the chat
/// box scrolls s.sess.chat.scroll in place).
[[nodiscard]] inline Node main_window(const Ui& u, const MainWindowState& s) {
    const Look& L = u.L;
    const Prefs& p = L.prefs;
    const bool user_shown = s.menu.userlist && !p.ulist_hide && s.sess.type == SessionView::channel;

    // where things go: 1 left-upper 2 left-lower 3 right-upper 4 right-lower 5 top 6 bottom 7 hidden
    int tab_pos = p.tab_pos;
    // a sidebar can't lie across the window: at the top or bottom the channels are a tab strip
    const bool tree = s.menu.tree && tab_pos != 5 && tab_pos != 6;
    int ul_pos = p.ulist_pos < 1 || p.ulist_pos > 4 ? 3 : p.ulist_pos;
    if (tab_pos == ul_pos) tab_pos = ul_pos == 3 ? 4 : 3;

    Node switcher = tree ? (L.modern() ? (v(node(chan_tree(u, "tree-row", "tree-exp", s.chans, s.current, &s.tree_scroll)) | grow(1, 1) | min_size(0, 0))
                                          | pad(6, 0, 0, 0) | fill_both() | bg(L.list_bg())).build()
                                       : frame(u, chan_tree(u, "tree-row", "tree-exp", s.chans, s.current, &s.tree_scroll)))
                         : chan_tabs(u, "tab", "tabctl", s.chans, s.current,
                                     {.vertical = tab_pos <= 4, .overflow = tab_pos <= 4 ? s.tab_scroll.scrollable_y() : s.tab_scroll.scrollable_x(), .bottom = tab_pos == 6, .right = tab_pos == 3 || tab_pos == 4,
                                      .scroll = &s.tab_scroll, .spans = &s.tab_spans});
    std::vector<Node> left, right;
    const auto put = [&](int pos, Node n) {
        if (pos == 1) left.insert(left.begin(), std::move(n));
        else if (pos == 2) left.push_back(std::move(n));
        else if (pos == 3) right.insert(right.begin(), std::move(n));
        else if (pos == 4) right.push_back(std::move(n));
    };
    std::optional<Node> strip;
    if (tab_pos >= 1 && tab_pos <= 4) put(tab_pos, std::move(switcher));
    else if (tab_pos == 5 || tab_pos == 6) strip = std::move(switcher);
    if (user_shown) put(ul_pos, user_column(u, s));

    const auto side = [&](std::vector<Node> parts, float width_px) {
        std::vector<Node> stacked;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (i > 0) stacked.push_back(detail::pane_handle_h(u));
            stacked.push_back((node(std::move(parts[i])) | grow(1, 1) | min_size(0, 0)).build());
        }
        return (v_list(std::move(stacked)) | width(width_px) | min_size(width_px, 0)).build();
    };
    std::vector<Node> panes;
    const float handle_w = u.L.gtk2() ? 6.0f : 1.0f;
    // Responsive: the panes keep their dragged widths while the chat has
    // room; in a narrow window they give way (down to a floor) so the chat
    // never drops below ~45% of the width, and below 420px the right pane
    // folds away entirely.
    const float win_w = u.c.size.x - (u.L.modern() || u.c.size.x <= 0 ? 0.0f : 8.0f);
    if (win_w > 0 && win_w < 420 && !right.empty() && !left.empty()) right.clear();
    float left_w = left.empty() ? 0.0f : p.pane_left;
    float right_w = right.empty() ? 0.0f : std::max(p.pane_right, 80.0f);
    const float handles = (left.empty() ? 0.0f : handle_w) + (right.empty() ? 0.0f : handle_w);
    if (win_w > 0) {
        const float min_chat = std::max(win_w * 0.45f, 226.0f);  // the topic bar and its mode buttons
        const float room = std::max(win_w - handles - min_chat, 0.0f);
        if (left_w + right_w > room && left_w + right_w > 0) {
            const float k = room / (left_w + right_w);
            if (!left.empty()) left_w = std::max(std::floor(left_w * k), 60.0f);
            if (!right.empty()) right_w = std::max(std::floor(right_w * k), 80.0f);
        }
    }
    float chat_w = win_w;
    if (!left.empty()) {
        panes.push_back(side(std::move(left), left_w));
        panes.push_back(detail::pane_handle_v(u, 0));
        chat_w -= left_w + handle_w;
    }
    if (!right.empty()) chat_w -= right_w + handle_w;
    panes.push_back((node(chat_column(u, s, chat_w)) | grow(1, 1) | min_size(0, 0)).build());
    if (!right.empty()) {
        panes.push_back(detail::pane_handle_v(u, 1));
        panes.push_back(side(std::move(right), right_w));
    }
    Node body = (h_list(std::move(panes)) | grow(1, 1) | min_size(0, 0) | fill_width()).build();
    // the window's corners are rounded: classic panes keep a few pixels off its edges
    if (!L.modern()) body = (h(node(std::move(body))) | pad(0, 4, strip && tab_pos == 6 ? 0.0f : 6.0f, 4) | grow(1, 1) | min_size(0, 0) | fill_width()).build();

    // and so does the tab strip, a little further in at the bottom corners
    if (strip && !L.modern())
        strip = (h(node(std::move(*strip))) | pad(tab_pos == 6 ? 6.0f : 0.0f, 6, tab_pos == 6 ? 6.0f : 3.0f, 6) | fill_width()).build();

    std::vector<Node> rows;
    const auto menus = main_menu(s.menu);
    if (s.menu.menubar) {
        rows.push_back(menubar(u, "menubar", menus, s.menu_open));
        if (!L.modern()) rows.push_back(gap_box(1, 3));
    }
    if (strip && tab_pos == 5) rows.push_back(std::move(*strip));
    rows.push_back(std::move(body));
    if (strip && tab_pos == 6) rows.push_back(std::move(*strip));

    std::vector<Node> layers;
    {
        for (const Fill& f : L.backdrop()) {   // the theme's wash (glass themes), else the window colour
            Node ground = (box() | size(pct(100), pct(100)) | absolute(0, 0)).build();
            ground.style().fill = f;
            layers.push_back(std::move(ground));
        }
        layers.push_back((v_list(std::move(rows)) | fill_both()).build());
    }
    s.menu_places.clear();
    const auto put_menus = [&](std::vector<MenuPlace> ps) {
        if (s.menu_windows) { for (MenuPlace& p : ps) s.menu_places.push_back(std::move(p)); return; }
        for (const MenuPlace& p : ps) layers.push_back(placed_menu(u, p));
    };
    if (s.menu.menubar && s.menu_open >= 0 && s.menu_open < static_cast<int>(menus.size())) {
        float x = 0;
        for (int i = 0; i < s.menu_open; ++i) x += menubar_item_width(u, menus[static_cast<std::size_t>(i)].title);
        put_menus(menu_places(u, "menu", "submenu", menus[static_cast<std::size_t>(s.menu_open)].items,
                              {x, menubar_height(u)}, s.menu_hover, s.sub_open, s.menu_sub_hover, -1, s.menu_windows));
    }
    if (s.popup_at)
        put_menus(menu_places(u, "popup", "popup-sub", s.popup, *s.popup_at, s.popup_hover, s.popup_sub,
                              s.popup_sub_hover, s.popup_sub2, s.menu_windows));
    if (s.preview_at) layers.push_back(url_preview(u, s.preview, *s.preview_at));
    // tooltips: the program's, else a hovered mode button's
    if (s.tooltip) layers.push_back(tooltip_at(u, s.tooltip->first, s.tooltip->second));
    else if (u.c.input != nullptr && s.menu_open < 0 && !s.popup_at)
        for (std::size_t i = 0; i < 10; ++i)
            if (!mode_tooltip(i).empty() && u.hov("modes", i)) {
                layers.push_back(tooltip_at(u, mode_tooltip(i), u.c.input->cursor()));
                break;
            }
    return (z(std::move(layers)) | fill_both()).build();
}

}  // namespace nx::kit::ui
