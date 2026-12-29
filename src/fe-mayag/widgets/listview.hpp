// SPDX-License-Identifier: MIT
#pragma once
// listview.hpp — the multi-column list
//
//   header      buttons padding 4px 6px 5px 6px, bold, square, no fill; a
//               1px alpha(currentColor, .18) line under the header and right
//               of each title; the sort arrow at the right of the sorted one
//               (ascending is drawn pointing DOWN, as GTK2 did)
//   rows        cell padding 4px 4px 3px 4px (2/1 compact); no stripes, no
//               row lines; hover alpha(fg, .06); selected: the accent, even
//               when the list doesn't have focus
//   frame       the list sits in a framed GtkScrolledWindow
//   toggles     a centred 14px check box in its cell

#include "controls.hpp"

#include <string>
#include <vector>

namespace nx::kit::ui {

struct Column {
    std::string title;
    float width = 0;          ///< fixed width (0: natural / expand)
    bool expand = false;
    bool right = false;       ///< xalign 1 (numbers)
    bool toggle = false;      ///< cells are "0"/"1" drawn as check boxes
};

struct ListState {
    std::vector<std::vector<std::string>> rows;
    std::vector<int> selected;
    std::vector<int> bold;    ///< rows whose first cell is bold (the Network List's favourites)
    std::vector<int> indented;   ///< rows under the one before them, as in a tree
    int sort_column = -1;
    bool ascending = true;
    bool headers = true;
    bool compact = false;
    /// The scrolled window's state, in the model: the rows scroll under the
    /// header and only the visible ones are built. null: show every row.
    const ScrollState* scroll = nullptr;
    /// rows in their own colour (the Friends List greys offline ones)
    std::vector<std::pair<int, Rgb>> row_ink{};
    /// a cell being edited in place: an entry instead of its text
    int edit_row = -1, edit_col = -1;
    std::string edit_text{};
    int edit_caret = -1, edit_anchor = -1;   ///< the cell entry's caret and selection anchor
    std::vector<float>* edit_xs = nullptr;    ///< written: the cell entry's caret positions (EntryOpts::xs)
};

/// Rows: id_of(id, i); header buttons: id_of(id_head, column).
[[nodiscard]] inline Node list_view(const Ui& u, std::string_view id, std::string_view id_head,
                                    const std::vector<Column>& cols, const ListState& s) {
    const Chrome& k = u.L.ui;
    const float fs = u.L.ui_size;
    const bool compact = s.compact || u.L.prefs.compact;
    const bool modern = u.L.modern();
    const float row_h = std::round(fs * 1.25f) + (compact ? 3.0f : modern ? u.L.dense(11, 7) : 7.0f);
    // the column widths: fixed, else the widest cell (capped); an expander
    // takes what the others leave, its title at least
    std::vector<float> w(cols.size(), 0.0f);
    for (std::size_t c = 0; c < cols.size(); ++c) {
        if (cols[c].width > 0) { w[c] = cols[c].width; continue; }
        float m = u.advance(cols[c].title, fs, false) + 30;
        if (cols[c].expand) { w[c] = m; continue; }
        for (std::size_t r = 0; r < std::min<std::size_t>(s.rows.size(), 200); ++r)
            if (c < s.rows[r].size()) m = std::max(m, u.advance(s.rows[r][c], fs, false) + (modern ? 14.0f : 12.0f));
        w[c] = cols[c].toggle ? 40.0f : std::min(m, 360.0f);
    }
    const auto cell = [&](std::size_t c, Node content) {
        // the text starts under its column's title
        auto n = h(node(std::move(content))) | pad(compact ? 2.0f : 4.0f, 4, compact ? 1.0f : 3.0f, !modern ? 6.0f : 8.0f) | height(row_h)
               | align(Align::center) | clip;
        Node out = Node(std::move(n));
        if (cols[c].expand) { out.style().layout.grow = 1; out.style().layout.shrink = 1; out.style().layout.min_width = px(w[c]); }
        else out.style().layout.width = px(w[c]);
        if (cols[c].right) out.style().layout.justify = Justify::end;
        if (cols[c].toggle) out.style().layout.justify = Justify::center;
        return out;
    };
    std::vector<Node> lines;
    if (s.headers) {
        std::vector<Node> heads;
        for (std::size_t c = 0; c < cols.size(); ++c) {
            std::vector<Node> t;
            t.push_back(Node(text_owned(cols[c].title) | font(fs) | bold | fg(k.fg) | grow()));
            if (modern) t.back() = Node(text_owned(cols[c].title) | font(std::round(fs * 0.88f)) | bold | fg(k.fg.fade(0.6f)) | grow());
            if (static_cast<int>(c) == s.sort_column) t.push_back(arrow_icon(s.ascending ? 'd' : 'u', k.fg.fade(0.7f), 14));
            Node hn = paint::header(u.L, (h_list(std::move(t), 2) | align(Align::center) | pad(modern ? 6.0f : 4.0f, 6, modern ? 6.0f : 5.0f, !modern ? 6.0f : c == 0 ? 12.0f : 8.0f)).build(),
                                    u.hov(id_head, c));
            if (cols[c].expand) { hn.style().layout.grow = 1; hn.style().layout.shrink = 1; hn.style().layout.min_width = px(w[c]); }
            else hn.style().layout.width = px(w[c]);
            hn.style().id = node_id(id_head, c);
            heads.push_back(std::move(hn));
            heads.push_back(modern ? gap_box(1, 1) : vline(paint::header_rule(u.L)));
        }
        // the columns end where the scrollbar begins, so the header does too
        if (const ScrollState* bar = s.scroll != nullptr ? s.scroll : u.scroll_for(id); bar != nullptr && bar->scrollable_y() && u.L.scrollbar_w() > 0)
            heads.push_back((h(node(paint::header(u.L, (h(text_owned(" ") | font(fs)) | pad(modern ? 6.0f : 4.0f, 0, modern ? 6.0f : 5.0f, 0) | width(u.L.scrollbar_w())).build(), false)))).build());
        lines.push_back((h_list(std::move(heads)) | fill_width()).build());
        lines.push_back(hline(paint::header_rule(u.L)));
    }
    const auto draw_row = [&](std::size_t r, bool sel, bool hov) {
        Rgb ink = sel ? k.selected_fg : k.text;
        if (!sel)
            for (const auto& [i, c] : s.row_ink) if (i == static_cast<int>(r)) ink = c;
        std::vector<Node> cells;
        for (std::size_t c = 0; c < cols.size(); ++c) {
            const std::string v = c < s.rows[r].size() ? s.rows[r][c] : std::string{};
            if (cols[c].toggle) {
                Node tc = cell(c, h(node(check_box(u, v == "1", u.hov(std::string{id} + "-tog", r * 16 + c), true, false))).build());
                tc.style().id = node_id(std::string{id} + "-tog", r * 16 + c);
                tc.style().cursor = CursorShape::arrow;
                cells.push_back(std::move(tc));
            }
            else if (static_cast<int>(r) == s.edit_row && static_cast<int>(c) == s.edit_col) {
                Node e = entry(u, std::string{id} + "-edit", s.edit_text,
                               {.focused = true, .caret = s.edit_caret, .sel_from = s.edit_anchor,
                                .sel_to = s.edit_anchor >= 0 ? (s.edit_caret < 0 ? static_cast<int>(s.edit_text.size()) : s.edit_caret) : -1,
                                .xs = s.edit_xs});
                e.style().layout.min_height = px(row_h - 2);
                Node holder = (node(std::move(e)) | height(row_h) | pad(1, 0) | align(Align::stretch)).build();
                if (cols[c].expand) { holder.style().layout.grow = 1; holder.style().layout.shrink = 1; holder.style().layout.min_width = px(w[c]); }
                else holder.style().layout.width = px(w[c]);
                cells.push_back(std::move(holder));
            }
            else {
                const bool b = c == 0 && std::find(s.bold.begin(), s.bold.end(), static_cast<int>(r)) != s.bold.end();
                Node t = Node(text_owned(v) | font(fs) | fg(ink) | ellipsis | grow(0, 1) | min_size(0, 0));
                if (b) { t.style().text.set |= text_bits::weight; t.style().text.weight = FontWeight::extra_bold; }
                if (c == 0 && std::find(s.indented.begin(), s.indented.end(), static_cast<int>(r)) != s.indented.end())
                    t = (h(node(gap_box(16, 1)), node(std::move(t))) | align(Align::center) | grow(0, 1) | min_size(0, 0)).build();
                cells.push_back(cell(c, std::move(t)));
            }
            if (s.headers) cells.push_back(gap_box(1, 1));
        }
        // every other row of a table is a shade darker, as GTK2 drew them
        const bool striped = u.L.gtk2() && s.headers && cols.size() > 1 && r % 2 == 1;
        Node row = (h_list(std::move(cells)) | fill_width()
                    | bg(hov && !sel && !u.L.gtk2() ? k.fg.fade(0.05f) : striped ? shade(k.base, u.L.dark ? 1.13f : 0.96f) : k.base.fade(0.0f))).build();
        if (sel) row = paint::selected_row(u.L, std::move(row), k.selected_bg);
        if (modern) {
            // rows sit inset with rounded ends, like a sidebar's
            { const float c = u.L.r(5); row.style().corners = Corners{c, c, c, c}; }
            row = (h(node(std::move(row))) | pad(0, 4) | fill_width()).build();
            row.children().front().style().id = node_id(id, r);
            return row;
        }
        row.style().id = node_id(id, r);
        return row;
    };
    const auto make_row = [&](std::size_t r) {
        const int at = static_cast<int>(r);
        const auto in = [&](const std::vector<int>& v) { return std::ranges::find(v, at) != v.end(); };
        const bool sel = in(s.selected), hov = u.hov(id, r);
        if (at == s.edit_row) return draw_row(r, sel, hov);
        MemoKey key;
        key.add(id).add(r).add(sel).add(hov).add(in(s.bold)).add(in(s.indented)).add(s.headers).add(row_h).add(compact).add(s.rows[r]).add(w);
        for (std::size_t c = 0; c < cols.size(); ++c) key.add(cols[c].expand).add(cols[c].right).add(cols[c].toggle && u.hov(std::string{id} + "-tog", r * 16 + c));
        for (const auto& [i, c] : s.row_ink) if (i == at) key.add(c);
        return u.memo(key, [&] { return draw_row(r, sel, hov); });
    };
    const ScrollState* sc = s.scroll != nullptr ? s.scroll : u.scroll_for(id);
    if (sc == nullptr) {
        for (std::size_t r = 0; r < s.rows.size(); ++r) lines.push_back(make_row(r));
        return frame(u, (v_list(std::move(lines)) | fill_both() | bg(k.base)).build());
    }
    // the scrolled window: rows under a fixed header, a classic scrollbar
    // only when there is something to scroll (policy automatic)
    Node body = (node(seated_rows(*sc, static_cast<int>(s.rows.size()), row_h, [&](int r) { return make_row(static_cast<std::size_t>(r)); }))
                 | scroll(*sc) | grow(1, 1) | min_size(0, 0) | clip).build();
    body.style().id = node_id(std::string{id} + "-area");
    std::vector<Node> area;
    area.push_back(std::move(body));
    if (sc->scrollable_y()) {
        if (u.L.overlay_scrollbars) {
            area.push_back(vscroll_indicator(u, *sc, k.fg));
            lines.push_back((z(std::move(area)) | grow(1, 1) | min_size(0, 0)).build());
            return frame(u, (v_list(std::move(lines)) | fill_both() | bg(k.base)).build());
        }
        area.push_back(vscrollbar(u, *sc, k.fg, k.bg, std::string{id} + "-sb"));
    }
    lines.push_back((h_list(std::move(area)) | align(Align::stretch) | grow(1, 1) | min_size(0, 0)).build());
    return frame(u, (v_list(std::move(lines)) | fill_both() | bg(k.base)).build());
}

}  // namespace nx::kit::ui
