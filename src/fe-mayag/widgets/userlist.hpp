// SPDX-License-Identifier: MIT
#pragma once
// userlist.hpp — the right-hand column
//
//   "3 ops, 42 total"   a frame, label padding 1px 2px
//   the user list       rows: a 14px prefix icon and the nick in
//                       the text font; nick colours as in the chat
//                       (gui_ulist_color), COL_AWAY for away users; the host
//                       in a second column with gui_ulist_show_hosts
//   meters              lag / throttle: 4px bars (graph) or framed labels (text)
//   buttons             user list buttons, a 2-column grid (gui_ulist_buttons)

#include "controls.hpp"

#include <string>
#include <vector>

namespace nx::kit::ui {

struct User {
    std::string nick;
    Prefix prefix = Prefix::none;
    bool away = false;
    std::string host;
    bool bot = false;         ///< it says it's a bot
    std::string display{};    ///< the name they set for themselves ("": none)
};

/// The "%d ops, %d total" box above the list.
[[nodiscard]] inline Node user_count(const Ui& u, int ops, int total) {
    return frame(u, (h(text_owned(std::to_string(ops) + " ops, " + std::to_string(total) + " total")
                       | font(u.L.ui_size) | fg(u.L.ui.fg)) | pad(1, 2) | center | fill_width()).build());
}

/// The user list. Rows: id_of(id, i); `selected` marks rows by index.
/// With `scroll` (in the model) the rows scroll, only the visible ones are
/// built, and the scroll area is id_of(id + "-area").
[[nodiscard]] inline Node user_list(const Ui& u, std::string_view id, const std::vector<User>& users,
                                    const std::vector<int>& selected = {}, const ScrollState* sc = nullptr) {
    const Look& L = u.L;
    const float row_h = u.list_row();
    const float top = L.prefs.compact ? 2.0f : 4.0f, bottom = L.prefs.compact ? 1.0f : 3.0f;
    // with hostnames the nicks are a column as wide as the widest one
    float nick_w = 0;
    if (L.prefs.ulist_hosts)
        for (const User& x : users)
            nick_w = std::max(nick_w, u.advance(x.nick, L.list_font(), L.list_mono()) + (L.prefs.ulist_icons ? 0.0f : u.cell()));
    const auto draw_row = [&](std::size_t i, bool sel, bool hov) {
        const User& usr = users[i];
        Rgb ink = L.list_fg();
        if (usr.away) ink = L.pal[COL_AWAY];
        else if (L.prefs.ulist_color) ink = L.pal[nick_color_index(usr.nick)];
        if (sel) ink = L.list_sel_fg();
        std::vector<Node> cells;
        std::string nick = usr.nick;
        // the icon column, then the nick column (each cell padded 4px a side)
        if (L.prefs.ulist_icons && L.modern())
            cells.push_back((h(usr.prefix == Prefix::none ? Node(gap_box(7, 7)) : Node(box() | size(7, 7) | pill | bg(prefix_color(usr.prefix))))
                             | center | size(14, 14) | margin(0, 6, 0, 6)).build());
        else if (L.prefs.ulist_icons) cells.push_back((node(ulist_icon(usr.prefix)) | margin(0, 8, 0, 2)).build());
        else if (usr.prefix != Prefix::none) nick = std::string(1, prefix_char(usr.prefix)) + nick;
        const bool hosts = L.prefs.ulist_hosts && !usr.host.empty();
        // the name they gave themselves follows the nick, quieter (the host
        // column, where it's shown, is the detail instead)
        const bool named = !hosts && !usr.display.empty();
        Node nk = (text_owned(nick) | font(L.list_font()) | Family{L.list_family()} | fg(ink) | clip_text).build();
        if (hosts) nk.style().layout.width = px(nick_w);
        else if (named) nk.style().layout.shrink = 0;      // the name after it gives way first
        else { nk.style().layout.grow = 1; nk.style().layout.shrink = 1; nk.style().layout.min_width = px(0); }
        cells.push_back(std::move(nk));
        if (named)
            cells.push_back((text_owned(usr.display) | font(L.list_font()) | Family{L.list_family()} | fg(sel ? ink : L.list_fg().fade(0.55f))
                             | clip_text | grow(1, 1) | min_size(0, 0) | margin(0, 0, 0, 8)).build());
        // a bot says so: quietly, at the end of its row
        if (usr.bot)
            cells.push_back((text_owned("bot") | font(L.list_font()) | Family{L.list_family()} | fg(sel ? ink : L.list_fg().fade(0.5f))
                             | margin(0, 2, 0, 6)).build());
        if (hosts)
            cells.push_back((text_owned(usr.host) | font(L.list_font()) | Family{L.list_family()} | fg(sel ? ink : L.list_fg().fade(0.7f))
                             | clip_text | grow(1, 1) | min_size(0, 0) | margin(0, 0, 0, 8)).build());
        Node r = (h_list(std::move(cells)) | align(Align::center) | pad(top, 4, bottom, 4) | height(row_h) | fill_width()
                  | bg(sel ? L.list_sel_bg() : hov ? L.list_fg().fade(0.06f) : L.list_bg().fade(0.0f))).build();
        if (sel) r = paint::selected_row(L, std::move(r), L.list_sel_bg());
        r.style().id = node_id(id, i);
        return r;
    };
    const auto make_row = [&](std::size_t i) {
        const User& usr = users[i];
        const bool sel = std::find(selected.begin(), selected.end(), static_cast<int>(i)) != selected.end(), hov = u.hov(id, i);
        return u.memo(MemoKey{}.add(id).add(i).add(sel).add(hov).add(usr.nick).add(usr.display).add(usr.host).add(static_cast<int>(usr.prefix))
                          .add(usr.away).add(usr.bot).add(nick_w).add(row_h),
                      [&] { return draw_row(i, sel, hov); });
    };
    if (sc == nullptr) {
        std::vector<Node> rows;
        rows.reserve(users.size());
        for (std::size_t i = 0; i < users.size(); ++i) rows.push_back(make_row(i));
        return (v_list(std::move(rows)) | fill_width() | bg(L.list_bg()) | clip).build();
    }
    Node body = (node(seated_rows(*sc, static_cast<int>(users.size()), row_h, [&](int i) { return make_row(static_cast<std::size_t>(i)); }))
                 | scroll(*sc) | grow(1, 1) | min_size(0, 0) | clip).build();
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

/// The network meters under the list.
[[nodiscard]] inline Node meters(const Ui& u, float lag, float throttle, std::string_view lag_text = "Lag",
                                 std::string_view throttle_text = "Throttle") {
    const Prefs& p = u.L.prefs;
    std::vector<Node> out;
    const auto text_meter = [&](std::string_view s) {
        return frame(u, (h(text_owned(std::string{s}) | font(u.L.ui_size * 0.92f) | fg(u.L.ui.fg)) | pad(1, 3) | center | fill_width()).build());
    };
    if (p.lagometer & 1) out.push_back(meter(u, lag, false));
    if (p.throttlemeter & 1) out.push_back(meter(u, throttle, true));
    std::vector<Node> texts;
    if (p.lagometer & 2) texts.push_back((node(text_meter(lag_text)) | grow()).build());
    if (p.throttlemeter & 2) texts.push_back((node(text_meter(throttle_text)) | grow()).build());
    if (!texts.empty()) out.push_back(h_list(std::move(texts), 1).build());
    return (v_list(std::move(out), 1) | fill_width()).build();
}

/// The user list buttons: two per row, each filling its cell.
[[nodiscard]] inline Node userlist_buttons(const Ui& u, std::string_view id, const std::vector<std::string>& labels) {
    std::vector<Node> rows;
    for (std::size_t i = 0; i < labels.size(); i += 2) {
        std::vector<Node> pair;
        for (std::size_t j = i; j < std::min(i + 2, labels.size()); ++j)
            pair.push_back((node(button(u, id, labels[j], {.pad_x = 2, .pad_y = 1, .min_height = 17}, j)) | width(1) | grow() | min_size(0, 0)).build());      // from nothing, so both columns are as wide
        rows.push_back((h_list(std::move(pair), 1) | fill_width()).build());
    }
    return (v_list(std::move(rows), 1) | fill_width()).build();
}

}  // namespace nx::kit::ui
