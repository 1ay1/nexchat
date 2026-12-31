// SPDX-License-Identifier: MIT
#pragma once
// menu.hpp — the menu bar and its menus
//
//   popovermenubar > item        padding 4px 7px, square; the open one has
//                                GTK's inset 0 -3px accent under it
//   popover.menu > contents      @theme_base_color, 1px alpha(black, .23),
//                                square, no shadow
//   modelbutton                  min-height 17, padding 4px 8px 4px 30px
//                                (a 25px row, the label at x = 30); hover /
//                                keyboard: accent fill, accent-fg text
//   check / radio                14px at x = 8, 1px alpha(currentColor, .45)
//   accelerator                  right-aligned, dim
//   separator                    1px, no margin
//
// Mnemonics are kept in the labels ("Network Li_st") and shown only while
// Alt is down, as GTK4 does.

#include "controls.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace nx::kit::ui {

struct MenuEntry {
    enum Kind { item, check, radio, separator, submenu } kind = item;
    std::string label;
    std::string accel;
    bool on = false;          ///< check / radio state
    bool sensitive = true;
    std::vector<MenuEntry> sub;
    /// Pango markup some menus use: <b>, <i>, <u>, <s>, <tt>, and the tab
    /// menu's blue bold heading
    unsigned markup = 0;
    int swatch = -1;          ///< "Insert ... Color Code": a palette swatch
    std::string cmd{};        ///< the command it runs (popup.conf)

    enum : unsigned { bold = 1, italic = 2, underline = 4, strike = 8, heading = 16, mono = 32 };
    static MenuEntry sep() { return {separator}; }
};

struct Menu {
    std::string title;
    std::vector<MenuEntry> items;
};

/// The state the main menu reflects.
struct MenuState {
    bool menubar = true, topicbar = true, userlist = true, ulist_buttons = false, mode_buttons = false;
    bool tree = true;          ///< Channel Switcher: Tabs / Tree
    int  meters = 1;           ///< 0 off 1 graph 2 text 3 both
    bool fullscreen = false, away = false, connected = true, detached = false;
    bool mac = false;          ///< accelerators read Cmd instead of Ctrl
    bool usermenu = false;     ///< gui_usermenu: the Usermenu menu is shown
    bool hide_version = false; ///< irc_hide_version (the Usermenu's toggle)
    std::string theme;         ///< the skin in use (skins() id; empty: the default)
    bool dark = false;         ///< its dark colour scheme
    std::vector<MenuEntry> user_menu;      ///< usermenu.conf
    std::vector<std::string> user_items;   ///< the Usermenu's own entries (empty: the defaults)
};

namespace detail {
inline std::string acc(const MenuState& s, std::string_view k) {
    std::string r{k};
    if (s.mac) {
        for (std::string_view from : {"Ctrl+Shift+", "Ctrl+"}) {
            if (r.starts_with(from)) {
                r = (from.size() > 5 ? std::string{"\u21e7\u2318"} : std::string{"\u2318"}) + r.substr(from.size());
                break;
            }
        }
        if (r.starts_with("Alt+")) r = "\u2325" + r.substr(4);
    }
    return r;
}
}  // namespace detail

/// The Usermenu: the user's own entries (Settings > the Usermenu list; the
/// defaults when empty), then "Edit This Menu...".
[[nodiscard]] inline std::vector<MenuEntry> user_menu(bool hide_version = false, const std::vector<std::string>& items = {}) {
    using E = MenuEntry;
    if (!items.empty()) {
        std::vector<MenuEntry> out;
        for (const std::string& l : items) out.push_back(l == "SEP" ? E::sep() : E{E::item, l});
        out.push_back(E::sep());
        out.push_back(E{E::item, "Edit This Menu\u2026"});
        return out;
    }
    return {E{E::item, "Leave Channel"}, E{E::item, "Join Channel..."}, E{E::item, "Server Links"},
            E{E::item, "Ping Server"}, E{E::check, "Hide Version", {}, hide_version},
            E::sep(), E{E::item, "Edit This Menu\u2026"}};
}

/// The main menu, HexChat's.
[[nodiscard]] inline std::vector<Menu> main_menu(const MenuState& s) {
    using E = MenuEntry;
    const auto a = [&](std::string_view k) { return detail::acc(s, k); };
    const auto chk = [](std::string l, bool on, std::string k = {}) { return E{E::check, std::move(l), std::move(k), on}; };
    const auto rad = [](std::string l, bool on) { return E{E::radio, std::move(l), {}, on}; };
    const auto it = [](std::string l, std::string k = {}, bool sens = true) { return E{E::item, std::move(l), std::move(k), false, sens}; };
    const auto sub = [](std::string l, std::vector<E> items) { return E{E::submenu, std::move(l), {}, false, true, std::move(items)}; };
    std::vector<Menu> menus{
        {"He_xChat", {
            it("Network Li_st", a("Ctrl+S")),
            E::sep(),
            sub("_New", {it("Server Tab", a("Ctrl+T")), it("Channel Tab")}),
            E::sep(),
            it("_Load Plugin or Script..."),
            E::sep(),
            it("_Close", a("Ctrl+W")),
            E::sep(),
            it("_Quit", a("Ctrl+Q")),
        }},
        {"_View", {
            chk("_Menu Bar", s.menubar, a("Ctrl+F9")),
            chk("_Topic Bar", s.topicbar),
            chk("_User List", s.userlist, a("Ctrl+F7")),
            chk("U_ser List Buttons", s.ulist_buttons),
            chk("M_ode Buttons", s.mode_buttons),
            E::sep(),
            sub("_Channel Switcher", {rad("_Tabs", !s.tree), rad("T_ree", s.tree)}),
            sub("_Network Meters", {rad("Off", s.meters == 0), rad("Graph", s.meters == 1), rad("Text", s.meters == 2), rad("Both", s.meters == 3)}),
            it("T_heme..."),
            E::sep(),
            chk("_Fullscreen", s.fullscreen, "F11"),
        }},
        {"_Server", {
            it("_Disconnect", {}, s.connected),
            it("_Reconnect"),
            it("_Join a Channel...", {}, s.connected),
            it("Channel _List"),
            it("_Bouncer..."),
            E::sep(),
            chk("Marked _Away", s.away, a("Alt+A")),
        }},
        {"_Usermenu", s.user_menu},
        {"S_ettings", {
            it("_Preferences", a("Ctrl+,")),
            E::sep(),
            it("Auto Replace"), it("CTCP Replies"), it("Dialog Buttons"), it("Keyboard Shortcuts"), it("Text Events"),
            it("URL Handlers"), it("User Commands"), it("User List Buttons"), it("User List Popup"), it("Usermenu"),
        }},
        {"_Window", {
            it("_Ban List"), it("Character Chart"), it("Direct Chat"), it("File _Transfers"), it("Friends List"),
            it("Ignore List"), it("_Mentions"), it("_Plugins and Scripts"), it("_Raw Log"), it("_URL Grabber"),
            E::sep(),
            // Cmd+M minimizes on a Mac
            it("Reset Marker Line", s.mac ? "\u2303M" : "Ctrl+M"),
            it("Move to Marker Line", s.mac ? "\u21e7\u2303M" : "Ctrl+Shift+M"),
            it("_Copy Selection", a("Ctrl+Shift+C")),
            it("C_lear Text"),
            it("Save Text..."),
            it("_Go To...", a("Ctrl+P")),
            sub("Search", {it("Search Text...", a("Ctrl+F")), it("Search Next", a("Ctrl+G")), it("Search Previous", a("Ctrl+Shift+G"))}),
        }},
        {"_Help", {it("_Contents", "F1"), it("_About")}},
    };
    if (!s.usermenu) menus.erase(menus.begin() + 3);
    return menus;
}

/// The nick menu: the nick as a submenu of what is known about
/// them, then the actions.
/// What the nick menu's first submenu says about the user.
struct NickInfo {
    std::string nick, userhost, account, realname, server, last_msg;
};

[[nodiscard]] inline std::vector<MenuEntry> nick_menu(const NickInfo& n) {
    using E = MenuEntry;
    const auto it = [](std::string l) { return E{E::item, std::move(l)}; };
    const auto sub = [](std::string l, std::vector<E> items) { return E{E::submenu, std::move(l), {}, false, true, std::move(items)}; };
    const auto or_unknown = [](const std::string& s) { return s.empty() ? std::string{"Unknown"} : s; };
    std::vector<E> kb{it("Kick"), it("Ban"), E::sep(), it("Ban *!*@*.host"), it("Ban *!*@domain"), it("Ban *!*user@*.host"),
                      it("Ban *!*user@domain"), E::sep(), it("KickBan *!*@*.host"), it("KickBan *!*@domain"),
                      it("KickBan *!*user@*.host"), it("KickBan *!*user@domain")};
    return {
        sub(n.nick, {it("User: " + n.nick + "!" + or_unknown(n.userhost)), it("Account: " + or_unknown(n.account)),
                     it("Real Name: " + or_unknown(n.realname)), it("Server: " + or_unknown(n.server)),
                     it("Last Msg: " + or_unknown(n.last_msg))}),
        E::sep(),
        it("_Open Dialog Window"), it("_Send a File\u2026"), it("_User Info (WhoIs)"), it("_Add to Friends List\u2026"),
        it("_Ignore"),
        sub("O_perator Actions", {it("Give Ops"), it("Take Ops"), E::sep(), it("Give Voice"), it("Take Voice"), E::sep(),
                                 sub("Kick/Ban", std::move(kb))}),
    };
}

/// The gallery's sample: made-up details.
[[nodiscard]] inline std::vector<MenuEntry> nick_menu(std::string_view nick, std::string_view host = "~alice@user/alice") {
    return nick_menu(NickInfo{std::string{nick}, std::string{host}, std::string{nick}, std::string{nick},
                              "irc.libera.chat", "2 minutes ago"});
}

// ── drawing ─────────────────────────────────────────────────────────────

/// Width of a menu bar title in the bar (4px 7px padding).
[[nodiscard]] inline float menubar_item_width(const Ui& u, std::string_view title) {
    return std::round(u.advance(mnemonic_strip(title), u.L.ui_size, false)) + (u.L.modern() ? u.L.dense(18, 14) : 14.0f);
}
[[nodiscard]] inline float menubar_height(const Ui& u) { return std::round(u.L.ui_size * 1.25f) + (u.L.modern() ? u.L.dense(12, 8) : 8.0f); }

/// The menu bar. `open`: which menu is showing (-1 none). Parts: id_of(id, i).
[[nodiscard]] inline Node menubar(const Ui& u, std::string_view id, const std::vector<Menu>& menus, int open) {
    const Chrome& k = u.L.ui;
    std::vector<Node> items;
    for (std::size_t i = 0; i < menus.size(); ++i) {
        const bool is_open = static_cast<int>(i) == open;
        const bool hov = u.hov(id, i);
        const float w = menubar_item_width(u, menus[i].title), hh = menubar_height(u);
        Node t = u.L.modern()
            // modern: the open title sits in a soft pill
            ? (h(h(label_c(u, menus[i].title, k.fg)) | center | pad(0, 7) | height(hh - 6) | radius(u.L.r(5))
                 | bg(is_open ? k.fg.fade(0.1f) : hov ? k.fg.fade(0.05f) : k.bg.fade(0.0f))) | center | size(w, hh)).build()
            : u.L.gtk2()
            // GTK2: the open title is lit like a menu item
            ? paint::menu_item(u.L, (h(label_c(u, menus[i].title, is_open ? k.selected_fg : k.fg)) | center | size(w, hh)).build(),
                               is_open)
            // the underline is GTK's inset shadow: inside the item's 4px bottom padding
            : (z(h(label_c(u, menus[i].title, is_open ? k.accent_ink : k.fg)) | center | size(w, hh),
                 box() | size(w, 3) | bg(is_open ? k.selected_bg : hov && open >= 0 ? k.borders : k.bg.fade(0.0f))
                       | absolute(0, hh - 3))).build();
        t.style().id = node_id(id, i);
        t.style().cursor = CursorShape::arrow;
        items.push_back(std::move(t));
    }
    return paint::menubar(u.L, (h_list(std::move(items)) | fill_width()).build());
}

struct MenuPaint {
    int hovered = -1;        ///< the row under the pointer or keyboard
    int open_sub = -1;       ///< which submenu is showing
};

[[nodiscard]] inline float menu_row_height(const Ui& u) {
    return std::max(17.0f, std::round(u.L.ui_size * 1.25f)) + (u.L.modern() ? u.L.dense(10, 6) : 8.0f);
}
/// A separator row: GTK2's etched pair with 3px around it, else a hairline.
[[nodiscard]] inline float menu_separator_height(const Ui& u) { return u.L.gtk2() ? 8.0f : u.L.modern() ? u.L.dense(9, 7) : 1.0f; }
/// The space between a menu's edge and its rows (the border included).
[[nodiscard]] inline float menu_inset(const Ui& u) { return u.L.gtk2() ? 3.0f : u.L.modern() ? u.L.dense(5, 4) : 1.0f; }
/// The scroll arrows of a menu taller than the window.
[[nodiscard]] inline float menu_scroller_height() { return 18.0f; }

/// One popover menu. Rows: id_of(id, i). Separators take no id.
/// `max_h` > 0 and the rows taller than that: they scroll (u.scroll_for(id),
/// the wheel over id + "-area"), between arrows id + "-up" / id + "-down".
[[nodiscard]] inline Node menu_popup(const Ui& u, std::string_view id, const std::vector<MenuEntry>& items,
                                     MenuPaint p = {}, float max_h = 0) {
    const Chrome& k = u.L.ui;
    const float row_h = menu_row_height(u);
    std::vector<Node> rows;
    float full = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const MenuEntry& e = items[i];
        if (e.kind == MenuEntry::separator) {
            rows.push_back(u.L.gtk2() ? (v(node(paint::separator(u.L))) | pad(3, 0)).build()
                           : u.L.modern() ? (v(node(paint::separator(u.L))) | pad(4, 6) | fill_width()).build()
                                          : hline(k.borders));
            full += menu_separator_height(u);
            continue;
        }
        full += row_h;
        const bool hot = e.sensitive && (static_cast<int>(i) == p.hovered || u.hov(id, i) || static_cast<int>(i) == p.open_sub);
        const Rgb ink = !e.sensitive ? k.dim : hot ? k.selected_fg : k.fg;
        // the 30px gutter: check or radio at x = 8
        Node gutter = gap_box(30, 1);
        if (e.kind == MenuEntry::check || e.kind == MenuEntry::radio)
            gutter = (h(node(paint::indicator(u.L, e.on, false, e.sensitive, e.kind == MenuEntry::radio, true, ink)))
                      | pad(0, 8, 0, 8) | width(30)).build();
        std::vector<Node> cells;
        cells.push_back(std::move(gutter));
        Node lbl = Node(label_c(u, e.label, (e.markup & MenuEntry::heading) && !hot ? k.accent_ink : ink) | grow());
        auto& ts = lbl.style().text;
        if (e.markup & (MenuEntry::bold | MenuEntry::heading)) { ts.set |= text_bits::weight; ts.weight = FontWeight::bold; }
        if (e.markup & MenuEntry::italic) { ts.set |= text_bits::italic; ts.italic = true; }
        if (e.markup & MenuEntry::underline) { ts.set |= text_bits::underline; ts.underline = true; }
        if (e.markup & MenuEntry::strike) { ts.set |= text_bits::strike; ts.strikethrough = true; }
        if (e.swatch >= 0) {
            // <tt><sup>NN</sup> <span background="#rrggbb">   </span></tt>
            char nn[12];
            std::snprintf(nn, sizeof nn, "%02d", e.swatch);
            lbl = (h(text_owned(std::string{nn}) | font(u.L.ui_size * 0.7f) | monospace | fg(ink) | margin(0, 0, 6, 0),
                     box() | size(std::round(u.L.ui_size * 1.8f), std::round(u.L.ui_size * 1.1f)) | bg(u.L.pal[e.swatch]))
                   | gap(4) | align(Align::center) | grow()).build();
        }
        cells.push_back(std::move(lbl));
        if (!e.accel.empty())
            cells.push_back((text_owned(e.accel) | font(u.L.ui_size) | fg(hot ? k.selected_fg.fade(0.8f) : k.dim)
                             | margin(0, 0, 0, 24)).build());
        if (e.kind == MenuEntry::submenu) cells.push_back((node(paint::arrow(u.L, 'r', ink, 14)) | margin(0, 0, 0, 16)).build());
        Node row = paint::menu_item(u.L, (h_list(std::move(cells)) | align(Align::center) | pad(0, 8, 0, 0) | height(row_h)
                                          | fill_width()).build(), hot);
        if (e.sensitive) row.style().id = node_id(id, i);
        rows.push_back(std::move(row));
    }
    const float inset = menu_inset(u);
    ScrollState* sc = u.scroll_mut(id);
    if (max_h <= 0 || full + 2 * inset <= max_h || sc == nullptr)
        return paint::menu_box(u.L, (v_list(std::move(rows)) | min_size(160, 0) | pad(inset - 1)).build());
    // taller than the window: the rows scroll between two arrows
    const float view_h = std::max(max_h - 2 * inset - 2 * menu_scroller_height(), row_h);
    if (p.hovered >= 0) {   // the keys moved onto a row out of sight: bring it in (the pointer can't hover one)
        float y = 0;
        for (int i = 0; i < p.hovered && i < static_cast<int>(items.size()); ++i)
            y += items[static_cast<std::size_t>(i)].kind == MenuEntry::separator ? menu_separator_height(u) : row_h;
        sc->offset.y = std::clamp(sc->offset.y, 0.0f, std::max(full - view_h, 0.0f));
        const float mid = y + row_h / 2;
        if (mid < sc->offset.y) sc->offset.y = y;
        else if (mid > sc->offset.y + view_h) sc->offset.y = y + row_h - view_h;
    }
    const auto arrow = [&](bool up) {
        const std::string aid = std::string{id} + (up ? "-up" : "-down");
        const bool live = up ? sc->offset.y > 0.5f : sc->offset.y < full - view_h - 0.5f;
        const bool hot = live && u.hov(aid);
        Node a = (h(node(paint::arrow(u.L, up ? 'u' : 'd', live ? k.fg.fade(hot ? 1.0f : 0.7f) : k.fg.fade(0.25f), 12)))
                  | center | height(menu_scroller_height()) | fill_width()
                  | bg(hot ? k.fg.fade(0.06f) : k.bg.fade(0.0f)) | radius(u.L.r(4))).build();
        a.style().id = node_id(aid);
        a.style().cursor = CursorShape::arrow;
        return a;
    };
    Node area = (v_list(std::move(rows)) | scroll(*sc) | height(view_h) | fill_width() | clip).build();
    area.style().id = node_id(std::string{id} + "-area");
    return paint::menu_box(u.L, (v(node(arrow(true)), node(std::move(area)), node(arrow(false)))
                                 | min_size(160, 0) | pad(inset - 1)).build());
}

}  // namespace nx::kit::ui
