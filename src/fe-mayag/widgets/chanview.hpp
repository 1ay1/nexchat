// SPDX-License-Identifier: MIT
#pragma once
// chanview.hpp — the channel switcher: tree (the default) or tabs
//
// Tree: servers as parents, their channels and dialogs as
// children, in the text-box font and colours (gui_ulist_style). Rows are
// padded 4px 4px 3px 4px (2/1 with gui_compact); the expander indents 17px a
// level, 16px wide; tree icons before the name (gui_tab_icons). The
// selected row is COL_MARK_FG on COL_MARK_BG.
//
// Tabs: GtkToggleButtons, the current one pressed in. Grouped per server
// with a 1px separator between groups; scroll arrows (when they don't all
// fit) and a close button at the end of the strip.
//
// Both colour a name by what happened there: COL_NEW_DATA (joins, parts),
// COL_NEW_MSG (messages), COL_HILIGHT (your nick); "#chan (3)" / "(3, 1!)"
// unread counts with gui_tab_unread.

#include "controls.hpp"

#include <string>
#include <vector>

namespace nx::kit::ui {

enum class ChanKind { server, channel, dialog, util };
enum class Activity { none = 0, data = 1, message = 2, highlight = 3 };

struct ChanItem {
    std::string name;
    ChanKind kind = ChanKind::channel;
    int parent = -1;           ///< the server row a channel hangs under; -1 for servers
    Activity activity = Activity::none;
    int unread = 0, mentions = 0;
    bool collapsed = false;    ///< servers: children hidden
};

/// What a tab / tree row says: the name, shortened to gui_tab_trunc letters
/// plus "..", then the unread count (never shortened).
[[nodiscard]] inline std::string chan_label(const Look& L, const ChanItem& c) {
    std::string name = c.name;
    if (L.prefs.tab_trunc > 0 && utf8_len(name) > L.prefs.tab_trunc) {
        std::size_t cut = 0;
        int n = 0;
        for (; cut < name.size(); ++cut) {
            if ((static_cast<unsigned char>(name[cut]) & 0xC0) != 0x80 && n++ == L.prefs.tab_trunc) break;
        }
        name = name.substr(0, cut) + "..";
    }
    if (L.prefs.tab_unread && c.unread > 0) {
        name += " (" + std::to_string(c.unread);
        if (c.mentions > 0) name += ", " + std::to_string(c.mentions) + "!";
        name += ")";
    }
    return name;
}

[[nodiscard]] inline Rgb activity_color(const Look& L, Activity a, Rgb plain) {
    switch (a) {
        case Activity::data:      return L.pal[COL_NEW_DATA];
        case Activity::message:   return L.pal[COL_NEW_MSG];
        case Activity::highlight: return L.pal[COL_HILIGHT];
        case Activity::none:      break;
    }
    return plain;
}

[[nodiscard]] inline TreeIcon icon_of(ChanKind k) {
    switch (k) {
        case ChanKind::server:  return TreeIcon::server;
        case ChanKind::channel: return TreeIcon::channel;
        case ChanKind::dialog:  return TreeIcon::dialog;
        case ChanKind::util:    return TreeIcon::util;
    }
    return TreeIcon::channel;
}

/// The rows a tree shows (collapsed servers hide their children).
[[nodiscard]] inline std::vector<int> visible_tree_rows(const std::vector<ChanItem>& items) {
    std::vector<int> out;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const ChanItem& c = items[static_cast<std::size_t>(i)];
        if (c.parent >= 0 && items[static_cast<std::size_t>(c.parent)].collapsed) continue;
        out.push_back(i);
    }
    return out;
}

/// The channel tree. Rows: id_of(id, item index); expanders: id_of(id_exp, item index).
/// With `sc` (in the model) the rows scroll: the area is id_of(id + "-area"),
/// its scrollbar id_of(id + "-sb").
[[nodiscard]] inline Node chan_tree(const Ui& u, std::string_view id, std::string_view id_exp,
                                    const std::vector<ChanItem>& items, int current, const ScrollState* sc = nullptr) {
    const Look& L = u.L;
    const float row_h = u.list_row();
    const float top = L.prefs.compact ? 2.0f : 4.0f, bottom = L.prefs.compact ? 1.0f : 3.0f;
    std::vector<Node> rows;
    for (int i : visible_tree_rows(items)) {
        const ChanItem& c = items[static_cast<std::size_t>(i)];
        const bool sel = i == current;
        const bool hov = u.hov(id, static_cast<std::size_t>(i));
        const Rgb plain = sel ? L.list_sel_fg() : L.list_fg();
        // a collapsed server shows its busiest child's colour
        Activity act = c.activity;
        if (c.kind == ChanKind::server && c.collapsed)
            for (const ChanItem& ch : items)
                if (&ch != &c && ch.parent >= 0 && &items[static_cast<std::size_t>(ch.parent)] == &c)
                    act = std::max(act, ch.activity);
        const Rgb ink = sel ? plain : activity_color(L, act, plain);

        std::vector<Node> cells;
        const bool child = c.parent >= 0;
        if (L.modern()) {
            // a server is a small heading with its fold chevron; a channel an inset pill
            if (c.kind == ChanKind::server) {
                Node ex = chevron(c.collapsed ? 'r' : 'd', ink.fade(0.5f), 14);
                Node exw = (h(node(std::move(ex))) | center | size(18, 18)).build();
                exw.style().id = node_id(id_exp, static_cast<std::size_t>(i));
                cells.push_back((text_owned(chan_label(L, c)) | font(std::round(L.ui_size * 0.85f)) | bold
                                 | fg(sel ? plain : ink.fade(0.6f)) | ellipsis | grow(1, 1) | min_size(0, 0)).build());
                cells.push_back(std::move(exw));
            } else {
                cells.push_back((text_owned(c.name) | font(L.list_font()) | fg(ink) | ellipsis | grow(1, 1) | min_size(0, 0)).build());
                if (c.unread > 0 && L.prefs.tab_unread) {
                    // the count in a pill: the accent when you were mentioned
                    const bool loud = c.mentions > 0;
                    const std::string n = std::to_string(loud ? c.mentions : c.unread);
                    Node pill = (h(text_owned(n) | font(std::round(L.ui_size * 0.8f)) | bold
                                       | fg(loud ? L.ui.selected_fg : L.list_fg().fade(0.7f)))
                                     | center | pad(0, 6) | height(17) | min_size(17, 17) | radius(L.r(999))
                                     | bg(loud ? L.ui.selected_bg : L.list_fg().fade(0.1f))).build();
                    cells.push_back(loud ? paint::neon(L, std::move(pill), L.ui.selected_bg, 0.5f) : std::move(pill));
                }
            }
            const bool head = c.kind == ChanKind::server;
            // the current channel: the shared look of where you are
            Node pillrow = (h_list(std::move(cells)) | align(Align::center) | pad(0, 8, 0, head ? 10.0f : 12.0f) | height(row_h)
                            | fill_width() | radius(L.r(6)) | bg(hov && !sel ? L.list_fg().fade(L.dark ? 0.035f : 0.07f) : L.list_bg().fade(0.0f))).build();
            if (sel) pillrow = paint::current_row(L, std::move(pillrow));
            Node r = (h(node(std::move(pillrow))) | pad(0, 6) | fill_width()).build();
            r.children().front().style().id = node_id(id, static_cast<std::size_t>(i));
            rows.push_back(std::move(r));
            continue;
        }
        if (child) cells.push_back(gap_box(17, 1));
        if (c.kind == ChanKind::server) {
            Node ex = arrow_icon(c.collapsed ? 'r' : 'd', ink.fade(0.8f), 16);
            ex.style().id = node_id(id_exp, static_cast<std::size_t>(i));
            cells.push_back(std::move(ex));
        } else {
            cells.push_back(gap_box(16, 1));
        }
        if (L.prefs.tab_icons) cells.push_back((node(tree_icon(icon_of(c.kind), L.dark)) | margin(0, 4, 0, 2)).build());
        // a long name gives way to the count after it
        const std::string label = chan_label(L, c), count = label.starts_with(c.name) ? label.substr(c.name.size()) : std::string{};
        cells.push_back((text_owned(label.substr(0, label.size() - count.size())) | font(L.list_font()) | Family{L.list_family()} | fg(ink) | ellipsis
                         | grow(0, 1) | min_size(0, 0)).build());
        if (!count.empty()) cells.push_back((text_owned(count) | font(L.list_font()) | Family{L.list_family()} | fg(ink) | grow(0, 0)).build());
        auto row = h_list(std::move(cells)) | align(Align::center) | pad(top, 4, bottom, 2) | height(row_h) | clip
                 | fill_width() | bg(sel ? L.list_sel_bg() : hov ? L.list_fg().fade(0.06f) : L.list_bg().fade(0.0f));
        Node r = Node(std::move(row));
        if (sel) r = paint::selected_row(L, std::move(r), L.list_sel_bg());
        r.style().id = node_id(id, static_cast<std::size_t>(i));
        rows.push_back(std::move(r));
    }
    if (sc == nullptr) return (v_list(std::move(rows)) | fill_both() | bg(L.list_bg())).build();
    Node body = (v_list(std::move(rows)) | scroll(*sc) | grow(1, 1) | min_size(0, 0) | clip).build();
    body.style().id = node_id(std::string{id} + "-area");
    std::vector<Node> area;
    area.push_back(std::move(body));
    if (sc->scrollable_y()) {
        if (L.overlay_scrollbars) area.push_back(vscroll_indicator(u, *sc, L.list_fg()));
        else area.push_back(vscrollbar(u, *sc, L.ui.fg, L.ui.bg, std::string{id} + "-sb"));
    }
    if (L.overlay_scrollbars) return (z(std::move(area)) | fill_both() | bg(L.list_bg())).build();
    return (h_list(std::move(area)) | align(Align::stretch) | fill_both() | bg(L.list_bg())).build();
}

inline constexpr float tab_pad_x = 6, tab_pad_y = 2, tab_gap = 2;
[[nodiscard]] inline float tab_text_size(const Look& L) {
    return L.prefs.tab_small == 1 ? L.ui_size * 0.833f : L.prefs.tab_small > 1 ? L.ui_size * 0.694f : L.ui_size;
}

/// One tab: a toggle button.
[[nodiscard]] inline Node chan_tab(const Ui& u, std::string_view id, std::size_t i, const ChanItem& c, bool current) {
    const Look& L = u.L;
    const bool hov = u.hov(id, i);
    const Rgb ink = activity_color(L, c.activity, L.ui.fg);
    const float fs = tab_text_size(L);
    const std::string name = chan_label(L, c);
    ButtonOpts o{.checked = current, .pad_x = tab_pad_x, .pad_y = tab_pad_y, .min_height = 0};
    Node t = button_face(u, Node(text_owned(name) | font(fs) | fg(current ? L.ui.fg : ink)), hov, current, o);
    t.style().id = node_id(id, i);
    t.style().cursor = CursorShape::arrow;
    return t;
}

struct TabStripOpts {
    bool vertical = false;     ///< tabs on the left/right (gui_tab_pos 1-4)
    bool overflow = false;     ///< show the scroll arrows
    bool bottom = false;       ///< a horizontal strip under the chat (its mark on top)
    bool right = false;        ///< a vertical strip right of the chat
    const ScrollState* scroll = nullptr;   ///< in the model: the strip scrolls (its area is id_of(id + "-area"))
    /// where each tab starts and ends along the strip, written as it is laid
    /// out (so the program can scroll the current one into view)
    std::vector<std::pair<float, float>>* spans = nullptr;
};

namespace detail {
/// An unread count in a pill: the accent (and its glow) when you were mentioned.
[[nodiscard]] inline Node unread_pill(const Look& L, const ChanItem& c) {
    const bool loud = c.mentions > 0;
    Node pill = (h(text_owned(std::to_string(loud ? c.mentions : c.unread)) | font(std::round(L.ui_size * 0.78f)) | bold
                   | fg(loud ? L.ui.selected_fg : L.list_fg().fade(0.7f)))
                 | center | pad(0, 5) | height(16) | min_size(16, 16) | radius(L.r(999))
                 | bg(loud ? L.ui.selected_bg : L.list_fg().fade(0.1f))).build();
    return loud ? paint::neon(L, std::move(pill), L.ui.selected_bg, 0.5f) : pill;
}

/// The modern tab strips: channels as pills grouped under their network's
/// small name. Across (top or bottom): the current one carries an accent bar
/// on the side facing the chat. Down a side: a column of pills, the current
/// one filled.
[[nodiscard]] inline Node modern_tabs(const Ui& u, std::string_view id, std::string_view id_ctl,
                                      const std::vector<ChanItem>& items, int current, const TabStripOpts& o) {
    const Look& L = u.L;
    const Rgb rule = L.list_fg().fade(0.1f);
    std::vector<Node> cells;
    float at = o.vertical ? 0.0f : 6.0f;
    if (o.spans != nullptr) o.spans->clear();
    for (std::size_t i = 0; i < items.size(); ++i) {
        const ChanItem& c = items[i];
        const bool sel = static_cast<int>(i) == current, hov = u.hov(id, i);
        const bool server = c.kind == ChanKind::server;
        if (o.spans != nullptr) {
            if (server && i > 0) at += o.vertical ? 14.0f : 15.0f;   // the hairline between networks
            float len = u.list_row();
            if (!o.vertical) {
                len = 20 + u.advance(c.name, server ? std::round(L.ui_size * 0.8f) : L.list_font(), false);
                if (!server && c.unread > 0 && L.prefs.tab_unread)
                    len += 6 + std::max(16.0f, 10 + u.advance(std::to_string(c.mentions > 0 ? c.mentions : c.unread), std::round(L.ui_size * 0.78f), false));
            }
            o.spans->push_back({at, at + len});
            at += len + (o.vertical ? 1.0f : 2.0f);
        }
        const Rgb plain = sel && o.vertical ? L.list_sel_fg() : L.list_fg();
        const Rgb ink = sel ? plain : activity_color(L, c.activity, plain);
        if (server && i > 0) {   // between networks: a hairline
            cells.push_back(o.vertical ? (h(box() | height(1) | grow(1, 1) | bg(rule)) | pad(6, 12) | fill_width()).build()
                                       : (box() | size(1, 16) | bg(rule) | margin(0, 6)).build());
        }
        std::vector<Node> in;
        if (server) {
            in.push_back((text_owned(c.name) | font(std::round(L.ui_size * 0.8f)) | bold
                          | fg(sel ? (o.vertical ? plain : L.ui.accent_ink) : ink.fade(L.faint(0.55f))) | ellipsis | min_size(0, 0)).build());
        } else {
            in.push_back((text_owned(c.name) | font(L.list_font()) | fg(sel && !o.vertical ? L.list_fg() : ink) | ellipsis
                          | min_size(0, 0) | (o.vertical ? grow(1, 1) : grow(0, 0))).build());
            if (c.unread > 0 && L.prefs.tab_unread) in.push_back(unread_pill(L, c));
        }
        Node t;
        if (o.vertical) {
            t = (h_list(std::move(in), 6) | align(Align::center) | pad(0, 8, 0, server ? 10.0f : 12.0f) | height(u.list_row())
                 | fill_width() | radius(L.r(6)) | bg(hov && !sel ? L.list_fg().fade(L.dark ? 0.035f : 0.07f) : L.list_bg().fade(0.0f))).build();
            if (sel) t = paint::current_row(L, std::move(t));
        } else {
            // across: the name, and a bar in the accent on the chat's side when current
            Node label = (h_list(std::move(in), 6) | align(Align::center) | pad(0, 10) | grow(1, 1)
                          | radius(L.r(5)) | bg(hov && !sel ? L.list_fg().fade(0.06f) : L.list_bg().fade(0.0f))).build();
            // the column stretches it to the tab's width (fill_width here would take the whole strip)
            Node bar = (box() | height(2) | radius(L.r(2)) | bg(sel ? L.ui.selected_bg : L.ui.selected_bg.fade(0.0f))).build();
            if (sel) bar = paint::neon(L, std::move(bar), L.ui.selected_bg, 0.5f);
            std::vector<Node> col;
            if (o.bottom) { col.push_back(std::move(bar)); col.push_back(std::move(label)); }
            else          { col.push_back(std::move(label)); col.push_back(std::move(bar)); }
            t = (v_list(std::move(col)) | align(Align::stretch) | height(L.dense(34, 30)) | pad(o.bottom ? 0.0f : 3.0f, 0, o.bottom ? 3.0f : 0.0f, 0)).build();
        }
        t.style().id = node_id(id, i);
        t.style().cursor = CursorShape::arrow;
        cells.push_back(o.vertical ? (h(node(std::move(t))) | pad(0, 6) | fill_width()).build() : std::move(t));
    }
    const std::string area_id = std::string{id} + "-area";
    if (o.vertical) {
        Node col = o.scroll != nullptr ? (v_list(std::move(cells), 1) | scroll(*o.scroll) | grow(1, 1) | min_size(0, 0) | clip).build()
                                       : (v_list(std::move(cells), 1) | grow(1, 1) | min_size(0, 0) | clip).build();
        col.style().id = node_id(area_id);
        std::vector<Node> area;
        area.push_back(std::move(col));
        return (h_list(std::move(area)) | align(Align::stretch) | pad(6, 0, 0, 0) | fill_both() | bg(L.list_bg())).build();
    }
    std::vector<Node> strip;
    {
        Node across = o.scroll != nullptr
            ? (h_list(std::move(cells), 2) | align(Align::center) | pad(0, 6) | scroll(*o.scroll, ScrollAxis::horizontal) | grow(1, 1) | min_size(0, 0) | clip).build()
            : (h_list(std::move(cells), 2) | align(Align::center) | pad(0, 6) | grow(1, 1) | min_size(0, 0) | clip).build();
        across.style().id = node_id(area_id);
        strip.push_back(std::move(across));
    }
    if (o.overflow)
        for (std::size_t w = 0; w < 2; ++w) {
            Node b = (h(node(chevron(w == 0 ? 'l' : 'r', L.list_fg().fade(u.hov(id_ctl, w) ? 0.9f : 0.5f), 14))) | center | size(24, 24)).build();
            b.style().id = node_id(id_ctl, w);
            strip.push_back(std::move(b));
        }
    Node edge = (box() | height(1) | fill_width() | bg(L.list_fg().fade(0.08f))).build();
    Node row = (h_list(std::move(strip)) | align(Align::center) | fill_width()).build();
    std::vector<Node> out;
    if (o.bottom) { out.push_back(std::move(edge)); out.push_back(std::move(row)); }
    else          { out.push_back(std::move(row)); out.push_back(std::move(edge)); }
    return (v_list(std::move(out)) | fill_width() | bg(L.list_bg())).build();
}
}  // namespace detail

/// The tab strip: per-server groups, separators, the arrows and close.
/// Tabs: id_of(id, item index); arrows: id_of(id_ctl, 0/1); close: id_of(id_ctl, 2).
[[nodiscard]] inline Node chan_tabs(const Ui& u, std::string_view id, std::string_view id_ctl,
                                    const std::vector<ChanItem>& items, int current, TabStripOpts o = {}) {
    if (u.L.modern()) return detail::modern_tabs(u, id, id_ctl, items, current, o);
    const Chrome& k = u.L.ui;
    const Axis ax = o.vertical ? Axis::vertical : Axis::horizontal;
    std::vector<Node> groups;
    std::vector<Node> group;
    const auto close_group = [&] {
        if (group.empty()) return;
        // the separator between families: 1px with room around it
        if (!groups.empty())
            groups.push_back(o.vertical ? (node(hline(k.borders)) | margin(5, 0)).build()
                                        : (box() | size(1, 18) | bg(k.borders) | margin(0, 6)).build());
        groups.push_back(list(ax, std::move(group), tab_gap).build());
        group.clear();
    };
    const float fs = tab_text_size(u.L);
    float at = 0;
    if (o.spans != nullptr) o.spans->clear();
    for (std::size_t i = 0; i < items.size(); ++i) {
        const bool next = items[i].kind == ChanKind::server && !group.empty();
        if (next) close_group();
        if (o.spans != nullptr) {
            if (i > 0) at += next ? (o.vertical ? 11.0f : 13.0f) : tab_gap;
            const float len = o.vertical ? std::round(fs * 1.25f) + 2 * tab_pad_y : u.advance(chan_label(u.L, items[i]), fs, false) + 2 * tab_pad_x;
            o.spans->push_back({at, at + len});
            at += len;
        }
        group.push_back(chan_tab(u, id, i, items[i], static_cast<int>(i) == current));
    }
    close_group();

    std::vector<Node> ctl;
    const auto flat = [&](Node icon, std::size_t which) {
        ButtonOpts bo{.flat = true, .pad_x = 2, .pad_y = 1, .min_height = 16};
        Node b = button_face(u, std::move(icon), u.hov(id_ctl, which), u.prs(id_ctl, which), bo);
        b.style().id = node_id(id_ctl, which);
        return b;
    };
    if (o.overflow) {
        ctl.push_back(flat(arrow_icon(o.vertical ? 'u' : 'l', k.fg, 16), 0));
        ctl.push_back(flat(arrow_icon(o.vertical ? 'd' : 'r', k.fg, 16), 1));
    }
    ctl.push_back(flat(close_icon(k.fg, 16), 2));

    std::vector<Node> strip;
    Node tabs = o.scroll != nullptr
        ? (list(ax, std::move(groups), 0) | align(o.vertical ? Align::stretch : Align::center)
           | scroll(*o.scroll, o.vertical ? ScrollAxis::vertical : ScrollAxis::horizontal) | grow(1, 1) | min_size(0, 0) | clip).build()
        : (list(ax, std::move(groups), 0) | align(o.vertical ? Align::stretch : Align::center) | grow(1, 1) | min_size(0, 0) | clip).build();
    tabs.style().id = node_id(std::string{id} + "-area");
    strip.push_back(std::move(tabs));
    strip.push_back((h_list(std::move(ctl)) | align(Align::center) | grow(0, 0)).build());
    return (list(ax, std::move(strip), 4) | align(o.vertical ? Align::stretch : Align::center) | fill_width()).build();
}

}  // namespace nx::kit::ui
