// SPDX-License-Identifier: MIT
#pragma once
// gotopanel.hpp — Go To: a line to type in, and what it finds, over the window
//
//   the panel           560px at most, in the middle, near the top; the "/"
//                       list's card (cmdpopup.hpp)
//   the entry           "go-in"
//   rows                "go", i: a tab as the tree has it (its icon, its
//                       colour, its unread count), or a menu item or command;
//                       the letters typed are bold. At the right what it is, dim
//   key line            "↑↓ pick · Enter goes there · Esc closes"
//   12 rows show, fewer in a low window; more scroll ("go-area")

#include "chanview.hpp"
#include "cmdpopup.hpp"
#include "inputbar.hpp"

#include <optional>

namespace nx::kit::ui {

struct GotoRow {
    std::string name, desc;
    std::optional<ChanItem> tab{};   ///< a tab: its kind, activity and counts
    bool under = false;              ///< in its network's place: indented
    bool here = false;               ///< the tab in front
};

struct GotoList {
    std::vector<GotoRow> items;
    int selected = 0;
    mutable ScrollState scroll{};
    mutable bool center = false;     ///< bring the selected row to the middle, once it's laid out
};

struct GotoState {
    bool open = false;
    InputState in;
    GotoList list;
};

/// Scroll the list so the selected row shows (after a key).
inline void goto_reveal(const GotoList& s, float fs) {
    if (s.scroll.viewport.y <= 0) return;
    const float row_h = detail::cmd_row_h(fs), top = static_cast<float>(s.selected) * row_h;
    s.scroll.offset.y = std::clamp(s.scroll.offset.y, std::max(top + row_h - s.scroll.viewport.y, 0.0f), top);
}

namespace detail {

/// Which bytes of `name` were typed: together where they are, else one by one
/// as nx::match_score takes them.
[[nodiscard]] inline std::vector<bool> goto_hits(std::string_view name, std::string_view typed) {
    std::vector<bool> hit(name.size(), false);
    const auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    const auto same = [&](char a, char b) { return lower(a) == lower(b); };
    if (typed.empty()) return hit;
    if (const auto at = std::ranges::search(name, typed, same); !at.empty()) {
        std::fill_n(hit.begin() + (at.begin() - name.begin()), typed.size(), true);
        return hit;
    }
    std::size_t q = 0;
    for (std::size_t i = 0; i < name.size() && q < typed.size(); ++i)
        if (same(name[i], typed[q])) hit[i] = true, ++q;
    if (q < typed.size()) hit.assign(name.size(), false);   // found by its network's name, or its menu's
    return hit;
}

}  // namespace detail

[[nodiscard]] inline Node goto_panel(const Ui& u, const GotoState& s) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const bool modern = L.modern();
    const float fs = L.ui_size, small = std::round(fs * 0.833f), cell_pad = 10, inset = 6;
    const Vec2 win = u.c.size;
    const float w = std::clamp(win.x - 40, 200.0f, 560.0f), top = std::min(std::round(win.y * 0.12f), 90.0f);
    const float row_h = detail::cmd_row_h(fs), in_row = w - 2 * inset - 2 * cell_pad - 4;
    const Rgb faint = k.fg.fade(L.faint(0.55f));

    EntryOpts o{.focused = true};
    o.caret = s.in.caret;
    o.xs = &s.in.xs;
    if (s.in.has_selection()) { o.sel_from = s.in.sel_anchor; o.sel_to = s.in.caret_at(); }
    std::vector<Node> line;
    line.push_back((h(node(entry(u, "go-in", s.in.text, std::move(o))) | grow(1, 1)) | fill_width()).build());
    if (s.in.text.empty())      // beside the caret
        line.push_back((h(text_owned("Go to a tab, a menu item or a command") | font(fs) | fg(faint) | ellipsis | min_size(0, 0)) | align(Align::center)
                        | pad(0, 9) | fill_both()).build());
    std::vector<Node> col;
    col.push_back((z(std::move(line)) | fill_width()).build());
    col.push_back(gap_box(1, inset));

    std::vector<Node> rows;
    for (std::size_t i = 0; i < s.list.items.size(); ++i) {
        const GotoRow& it = s.list.items[i];
        const bool sel = static_cast<int>(i) == s.list.selected;
        const Rgb ink = sel ? k.selected_fg : it.tab ? activity_color(L, it.tab->activity, k.fg) : k.fg;
        std::vector<Node> cells;
        float lead = 0;
        if (it.under) cells.push_back(gap_box(lead = 16, 1));
        if (it.tab && !modern && L.prefs.tab_icons) {
            cells.push_back((node(tree_icon(icon_of(it.tab->kind), L.dark)) | margin(0, 6, 0, 0)).build());
            lead += 22;
        }
        // the name, in pieces: what was typed of it is bold
        const bool heading = it.tab && it.tab->kind == ChanKind::server;
        const std::vector<bool> hit = detail::goto_hits(it.name, s.in.text);
        std::vector<Node> name;
        float name_w = 0;
        for (std::size_t from = 0, to = 0; from < it.name.size(); from = to) {
            while (to < it.name.size() && hit[to] == hit[from]) ++to;
            const std::string part = it.name.substr(from, to - from);
            const bool strong = hit[from] || heading;
            name_w += std::ceil(u.advance(part, fs, false) * (strong ? 1.08f : 1.0f)) + 1;
            auto t = text_owned(part) | font(fs) | fg(ink) | rigid;
            name.push_back(strong ? Node(std::move(t) | bold) : Node(std::move(t)));
        }
        const float most = std::round((in_row - lead) * (it.desc.empty() ? 0.85f : 0.65f));
        if (name_w > most) {     // too long for its room: whole pieces can't be cut, one text can
            name.clear();
            name.push_back((text_owned(it.name) | font(fs) | fg(ink) | ellipsis | grow(1, 1) | min_size(0, 0)).build());
        }
        cells.push_back((h_list(std::move(name)) | align(Align::center) | width(std::min(name_w, most)) | clip).build());
        cells.push_back((box() | grow(1, 1) | min_size(14, 0)).build());
        const std::string about = it.here ? (it.desc.empty() ? "you're here" : it.desc + " \u00b7 you're here") : it.desc;
        if (!about.empty())
            cells.push_back((text_owned(about) | font(small) | fg(sel ? ink.fade(0.8f) : faint) | ellipsis | min_size(0, 0)).build());
        if (it.tab && it.tab->unread > 0) {
            // as in the tree: the accent when it's for you. On the selected row, its ink
            const bool loud = it.tab->mentions > 0;
            const Rgb face = sel ? k.selected_fg.fade(0.22f) : loud ? k.selected_bg : k.fg.fade(0.12f);
            cells.push_back((h(text_owned(std::to_string(loud ? it.tab->mentions : it.tab->unread)) | font(small) | bold
                               | fg(sel || loud ? k.selected_fg : k.fg.fade(0.75f)))
                             | center | pad(0, 6) | height(17) | min_size(17, 17) | radius(L.r(999)) | bg(face) | margin(0, 0, 0, 8)).build());
        }
        Node r = (h_list(std::move(cells)) | align(Align::center) | pad(0, cell_pad + 4, 0, cell_pad) | height(row_h) | fill_width() | radius(L.r(modern ? 6.0f : 0.0f))
                  | bg(sel ? k.selected_bg : u.hov("go", i) ? k.fg.fade(0.06f) : k.base.fade(0.0f))).build();
        r.style().id = node_id("go", i);
        r.style().cursor = CursorShape::arrow;
        rows.push_back(std::move(r));
    }
    if (rows.empty())
        rows.push_back((h(text_owned("Nothing found") | font(fs) | fg(faint)) | align(Align::center) | pad(0, cell_pad) | height(row_h) | fill_width()).build());
    const float room = win.y - top - 2 * row_h - 4 * inset - 20;       // under the entry, over the key line
    const int count = static_cast<int>(rows.size()), shown = std::min(std::clamp(static_cast<int>(room / row_h), 2, 12), count);
    const float list_h = static_cast<float>(shown) * row_h;
    if (std::exchange(s.list.center, false))
        s.list.scroll.offset.y = static_cast<float>(std::clamp(s.list.selected - shown / 2, 0, count - shown)) * row_h;
    Node list = (v_list(std::move(rows)) | scroll(s.list.scroll) | height(list_h) | fill_width() | clip).build();
    list.style().id = node_id("go-area");
    col.push_back((z(node(std::move(list)), node(vscroll_indicator(u, s.list.scroll, k.fg))) | height(list_h) | fill_width()).build());
    col.push_back((v(box() | height(1) | fill_width() | bg(k.fg.fade(modern ? 0.08f : 0.2f)) | margin(4, 0, 0, 0),
                     text_owned("\u2191\u2193 pick \u00b7 Enter goes there \u00b7 Esc closes") | font(small) | fg(k.fg.fade(L.faint(0.45f))) | ellipsis
                         | pad(5, cell_pad, 1, cell_pad))
                   | fill_width()).build());

    Node card = modern ? (v_list(std::move(col)) | pad(inset) | width(w) | radius(L.r(10)) | bg(paint::raised(L)) | border(1, paint::hair(L, 0.13f))
                          | shadow(18, colors::black.fade(L.dark ? 0.5f : 0.16f), {0, 6})).build()
                       : (v_list(std::move(col)) | pad(inset) | width(w) | bg(k.base) | border(1, k.fg.fade(0.3f))).build();
    card.style().id = node_id("go-card");
    return (node(std::move(card)) | absolute(std::max(std::round((win.x - w) / 2), 0.0f), top)).build();
}

}  // namespace nx::kit::ui
