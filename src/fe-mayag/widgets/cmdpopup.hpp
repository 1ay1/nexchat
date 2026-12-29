// SPDX-License-Identifier: MIT
#pragma once
// cmdpopup.hpp — the "/" command list over the input box
//
//   the list            @theme_base_color, 1px alpha(currentColor, .3), square
//   rows                  padding 2px 6px: the name in bold, what to type
//                         after it (max 30 chars), what it does (dim, ...)
//   selected row          accent fill, accent-fg text
//   group headings      headings: bold, smaller, opacity .7, 3px 6px 1px
//   usage line          the usage line, the current argument underlined
//   details             the selected command explained, 3 lines, top rule .2
//   key line            "Up/Down pick · Tab or Enter fill in · Esc closes"
//   9 rows show; more scroll ("cmd-area": the wheel, and the keys keep the
//   selected row in view with cmd_reveal)

#include "controls.hpp"

#include <string>
#include <vector>

namespace nx::kit::ui {

struct CmdItem {
    std::string name, middle, desc;
    std::string heading;   ///< a group heading above this row
};

struct CmdPopupState {
    std::vector<CmdItem> items;
    int selected = 0;
    std::string hint;          ///< the usage line ("JOIN <channel> [key]"); empty: none
    std::string hint_arg;      ///< which part of it is underlined
    std::string details;       ///< the selected command explained
    bool show_keys = true;
    ScrollState scroll{};      ///< the rows past the ninth; lives in the model
};

namespace detail {
[[nodiscard]] inline float cmd_row_h(float fs) { return std::round(fs * 1.25f) + 10; }
[[nodiscard]] inline float cmd_head_h(float fs) { return std::round(std::round(fs * 0.833f) * 1.25f) + 4; }
/// Where row `i` starts and ends in the scrolled list.
[[nodiscard]] inline std::pair<float, float> cmd_row_span(const CmdPopupState& s, std::size_t i, float fs) {
    float y = 0;
    for (std::size_t k = 0; k <= i && k < s.items.size(); ++k) {
        if (!s.items[k].heading.empty()) y += cmd_head_h(fs);
        if (k < i) y += cmd_row_h(fs);
    }
    return {y, y + cmd_row_h(fs)};
}
}  // namespace detail

/// Scroll the list so the selected row shows (after Up / Down).
inline void cmd_reveal(CmdPopupState& s, float fs) {
    if (s.selected < 0 || s.scroll.viewport.y <= 0) return;
    const auto [top, bottom] = detail::cmd_row_span(s, static_cast<std::size_t>(s.selected), fs);
    // a heading over the row comes into view with it
    const float head = s.items[static_cast<std::size_t>(s.selected)].heading.empty() ? 0.0f : detail::cmd_head_h(fs);
    if (top - head < s.scroll.offset.y) s.scroll.offset.y = top - head;
    else if (bottom > s.scroll.offset.y + s.scroll.viewport.y) s.scroll.offset.y = bottom - s.scroll.viewport.y;
}

/// Rows: id_of(id, i). `width_px`: the most it may take; it takes what its
/// longest row needs (no less than 440), so nothing is cut while there's room.
[[nodiscard]] inline Node cmd_popup(const Ui& u, std::string_view id, const CmdPopupState& s, float width_px) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const bool modern = L.modern();
    const float fs = L.ui_size;
    const float small = std::round(fs * 0.833f);
    const float inset = modern ? 6.0f : 0.0f;   // the card's padding; rows sit inside it
    const float cell_pad = 10, col_gap = 14;
    // column widths: every name and every argument list in full
    float name_w = 0, mid_w = 0, desc_w = 0;
    for (const CmdItem& it : s.items) {
        name_w = std::max(name_w, std::ceil(u.advance(it.name, fs, false) * 1.08f));
        mid_w = std::max(mid_w, std::ceil(u.advance(it.middle, fs, false)));
        desc_w = std::max(desc_w, std::ceil(u.advance(it.desc, fs, false)));
    }
    const float natural = 2 * inset + 2 * cell_pad + name_w + col_gap + mid_w + col_gap + desc_w + 12;
    const float w = std::clamp(natural, std::min(440.0f, width_px), std::max(width_px, 200.0f));
    // a narrow popup gives the arguments what the descriptions leave, or 40%
    const float cells = w - 2 * inset - 2 * cell_pad - name_w - 2 * col_gap;
    mid_w = std::min(mid_w, std::max({cells - desc_w, cells * 0.4f, 60.0f}));
    std::vector<Node> col;
    if (!s.hint.empty()) {
        std::vector<Node> parts;
        const auto at = s.hint_arg.empty() ? std::string::npos : s.hint.find(s.hint_arg);
        if (at == std::string::npos) parts.push_back(Node(text_owned(s.hint) | font(fs) | fg(k.fg)));
        else {
            parts.push_back(Node(text_owned(s.hint.substr(0, at)) | font(fs) | fg(k.fg)));
            parts.push_back(Node(text_owned(s.hint_arg) | font(fs) | bold | underline | fg(k.fg)));
            parts.push_back(Node(text_owned(s.hint.substr(at + s.hint_arg.size())) | font(fs) | fg(k.fg)));
        }
        col.push_back((h_list(std::move(parts)) | pad(modern ? 6.0f : 2.0f, cell_pad, modern ? 4.0f : 2.0f, cell_pad) | fill_width()).build());
    }
    const std::size_t shown = std::min<std::size_t>(s.items.size(), 9);
    const float row_h = detail::cmd_row_h(fs);
    std::vector<Node> rows;
    for (std::size_t i = 0; i < s.items.size(); ++i) {
        const CmdItem& it = s.items[i];
        if (!it.heading.empty())
            rows.push_back((h(text_owned(it.heading) | font(small) | bold | fg(k.fg.fade(L.faint(0.55f)))) | pad(3, cell_pad, 1, cell_pad)
                            | height(detail::cmd_head_h(fs)) | fill_width()).build());
        const bool sel = static_cast<int>(i) == s.selected;
        const bool hov = u.hov(id, i);
        const Rgb ink = sel ? k.selected_fg : k.fg;
        Node r = (h(text_owned(it.name) | font(fs) | bold | fg(ink) | width(name_w),
                    text_owned(it.middle) | font(fs) | fg(sel ? ink.fade(0.9f) : k.fg.fade(0.75f)) | width(mid_w) | ellipsis,
                    text_owned(it.desc) | font(fs) | fg(sel ? ink.fade(0.85f) : k.fg.fade(L.faint(0.55f))) | ellipsis | grow(1, 1) | min_size(0, 0))
                  | gap(col_gap) | align(Align::center) | pad(0, cell_pad) | height(row_h) | fill_width() | radius(L.r(modern ? 6.0f : 0.0f))
                  | bg(sel ? k.selected_bg : hov ? k.fg.fade(0.06f) : k.base.fade(0.0f))).build();
        r.style().id = node_id(id, i);
        r.style().cursor = CursorShape::arrow;
        rows.push_back(std::move(r));
    }
    if (s.items.size() <= shown) col.push_back((v_list(std::move(rows)) | fill_width()).build());
    else {
        // nine rows tall (and the headings among them); the rest scroll
        const auto [_, nine] = detail::cmd_row_span(s, shown - 1, fs);
        Node list = (v_list(std::move(rows)) | scroll(s.scroll) | height(nine) | fill_width() | clip).build();
        list.style().id = node_id(std::string{id} + "-area");
        col.push_back((z(node(std::move(list)), node(vscroll_indicator(u, s.scroll, k.fg))) | height(nine) | fill_width()).build());
    }
    const Rgb rule = k.fg.fade(modern ? 0.08f : 0.2f);
    if (!s.details.empty())
        col.push_back((v(box() | height(1) | fill_width() | bg(rule) | margin(modern ? 4.0f : 0.0f, 0, 0, 0),
                         text_owned(s.details) | font(fs) | fg(k.fg.fade(0.9f)) | wrap_text | clamp_lines(4) | pad(6, cell_pad, 4, cell_pad))
                       | fill_width()).build());
    if (s.show_keys)
        col.push_back((v(box() | height(1) | fill_width() | bg(rule),
                         text_owned("\u2191\u2193 pick \u00b7 Tab or Enter fills it in \u00b7 Enter on a whole name sends it \u00b7 Esc closes")
                             | font(small) | fg(k.fg.fade(L.faint(0.45f))) | wrap_text | pad(5, cell_pad, 2, cell_pad))
                       | fill_width()).build());
    if (modern)
        return (v_list(std::move(col)) | pad(inset) | width(w) | radius(L.r(10)) | bg(paint::raised(L)) | border(1, paint::hair(L, 0.13f))
                | shadow(18, colors::black.fade(L.dark ? 0.5f : 0.16f), {0, 6})).build();
    return (v_list(std::move(col)) | width(w) | bg(k.base) | border(1, k.fg.fade(0.3f))).build();
}

}  // namespace nx::kit::ui
