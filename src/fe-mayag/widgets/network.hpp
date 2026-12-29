// SPDX-License-Identifier: MIT
#pragma once
// network.hpp: the Network List and Edit Network, laid out as HexChat's: the
// buttons in a column beside the list. Their state and node names are
// windows.hpp's.

#include "pickers.hpp"
#include "windows.hpp"

namespace nx::kit::ui {

[[nodiscard]] inline Node networks_window(const Ui& window, const NetworkListState& s) {
    const Ui u = window.in_cards(window.c.size.x - 28, 96);
    // beside its label in a card, whatever the window's width (a classic form fills the row)
    const float field_w = std::clamp(u.card_w - 24 - 16 - 100, 120.0f, 230.0f);
    const auto field = [&](std::string_view l, std::string_view value, std::size_t i) {
        return form_row(u, l, {}, (h(node(entry(u, "nl-user", value, detail::field_opts(s.focus == static_cast<int>(i), s.caret, s.anchor, value, &s.xs[i]), i)) | grow(1, 1)) | width(field_w)).build(), true);
    };
    ListState ls;
    for (std::size_t i = 0; i < s.networks.size(); ++i) {
        const bool fav_ = std::ranges::find(s.favourites, static_cast<int>(i)) != s.favourites.end();
        ls.rows.push_back({s.networks[i], fav_ ? "\u2605" : ""});
        if (fav_) ls.bold.push_back(static_cast<int>(i));
    }
    ls.selected = {s.selected};
    ls.headers = false;
    ls.scroll = &s.scroll;
    ls.edit_row = s.edit_row;
    ls.edit_col = s.edit_row >= 0 ? 0 : -1;
    ls.edit_text = s.edit_text;
    ls.edit_caret = s.caret;
    ls.edit_anchor = s.anchor;
    ls.edit_xs = &s.xs[5];
    const bool any = !s.networks.empty();
    const bool fav = s.selected >= 0 && std::ranges::find(s.favourites, s.selected) != s.favourites.end();
    Node list = list_view(u, "nl-net", "nl-head", {{"Network", 0, true}, {"", 26}}, ls);
    if (!any) list = (z(node(std::move(list)) | fill_both(), node(empty_state(u, "No networks here", s.favourites_only ? "None is a favorite yet: choose one and press Favor." : "Nothing by that name.")) | fill_both()) | fill_both()).build();
    EntryOpts find = detail::field_opts(s.focus == 4, s.caret, s.anchor, s.filter, &s.xs[4]);
    find.placeholder = "Find a network";
    const auto btn = [&](std::string_view l, std::size_t i, bool on = true) { return button(u, "nl-btn", l, {.sensitive = on, .min_width = 84}, i); };
    // side by side in a wide window, else one under the other
    const float indent = u.L.modern() ? 0.0f : form_indent;
    std::vector<Node> marks = nodes(check(u, "nl-skip", s.skip, "Don't show this at startup"), check(u, "nl-fav", s.favourites_only, "Show favorites only"));
    const bool abreast = u.width_of(marks[0]) + 14 + u.width_of(marks[1]) <= u.card_w - indent;
    Node checks = abreast ? (h_list(std::move(marks), 14) | align(Align::center) | pad(0, 0, 0, indent) | fill_width()).build()
                          : (v_list(std::move(marks), 5) | align(Align::start) | pad(0, 0, 0, indent) | fill_width()).build();
    return (v(node(card_title(u, "User Information", true)),
              node(form_box(u, nodes(field("Nick name", s.nick1, 0), field("Second choice", s.nick2, 1), field("Third choice", s.nick3, 2), field("User name", s.user, 3)))),
              node(card_title(u, "Networks")),
              h(v(node(search_field(u, "nl-find", s.filter, std::move(find))), node(std::move(list)) | grow(1, 1) | min_size(0, 0) | fill_width())
                    | gap(6) | align(Align::stretch) | grow(1, 1) | min_size(0, 0),
                v(node(btn("_Add", 0)), node(btn("_Remove", 1, any)), node(btn("_Edit\u2026", 2, any)), node(btn("_Sort", 3, any)), node(btn(fav ? "Un_favor" : "_Favor", 4, any)),
                  spacer(), node(btn("_Bouncer\u2026", 5))) | gap(6) | align(Align::stretch))
                  | gap(8) | align(Align::stretch) | grow(1, 1) | min_size(0, 196) | pad(0, 0, 0, indent) | fill_width(),
              node(std::move(checks)),
              node(paint::separator(u.L)) | margin(4, 0, 2, 0),
              h(node(button(u, "nl-close", "_Close", {.min_width = 84})), spacer(),
                node(button(u, "nl-connect", "C_onnect", {.is_default = true, .sensitive = any, .min_width = 84}))) | gap(8) | align(Align::center) | fill_width())
            | gap(7) | pad(14) | align(Align::stretch) | fill_both() | bg(u.L.ui.bg)).build();
}

[[nodiscard]] inline Node network_editor(const Ui& window, const NetworkEditState& s) {
    const Ui u = window.in_cards(window.c.size.x - 28 - window.L.scrollbar_w(), 110);
    ListState ls;
    std::vector<Column> cols;
    if (s.tab == 1) { ls.rows = s.autojoin; cols = {{"Channel", 0, true}, {"Key (Password)", 0, true}}; }
    else {
        for (const auto& x : s.tab == 0 ? s.servers : s.commands) ls.rows.push_back({x});
        ls.headers = false;
        cols = {{s.tab == 0 ? "Server" : "Command", 0, true}};
    }
    const bool sel = s.selected >= 0 && s.selected < static_cast<int>(ls.rows.size());
    if (sel) ls.selected = {s.selected};
    ls.edit_row = s.edit_row;
    ls.edit_col = s.edit_col;
    ls.edit_text = s.edit_text;
    ls.edit_caret = s.caret;
    ls.edit_anchor = s.anchor;
    ls.edit_xs = &s.xs[5];
    const bool none = ls.rows.empty();
    Node list = list_view(u, "ne-list", "ne-head", cols, ls);
    if (none) {
        const char* const what[][2] = {{"No servers", "Add one, like irc.example.org/6697."}, {"No channels", "Those added here are joined when you connect."}, {"No commands", "Those added here run when you connect."}};
        const auto t = static_cast<std::size_t>(std::clamp(s.tab, 0, 2));
        list = (z(node(std::move(list)) | fill_both(), node(empty_state(u, what[t][0], what[t][1])) | fill_both()) | fill_both()).build();
    }
    const auto field = [&](std::string_view l, std::string_view value, std::size_t i, bool pw = false) {
        EntryOpts o = detail::field_opts(s.focus == static_cast<int>(i), s.caret, s.anchor, value, &s.xs[i]);
        o.password = pw;
        if (pw) o.sel_from = o.sel_to = -1;
        return form_row(u, l, {}, (h(node(entry(u, "ne-entry", value, std::move(o), i)) | grow(1, 1)) | width(260)).build(), true);
    };
    const auto flip = [&](std::string_view l, std::string_view help, bool on, std::size_t i) { return check_row(u, l, help, "ne-check", on, true, i); };
    std::vector<Node> you = nodes(flip("Use my usual nick and names", "Those of the Network List", s.global_info, 5));
    if (!s.global_info) {
        you.push_back(field("Nick name", s.nick, 0));
        you.push_back(field("Second choice", s.nick2, 1));
        you.push_back(field("Real name", s.real, 2));
        you.push_back(field("User name", s.user, 3));
    }
    you.push_back(form_row(u, "Login method", {}, combo(u, "ne-login", s.login, true, 260), true));
    you.push_back(field("Password", s.password, 4, true));
    const auto side = [&](std::string_view l, std::size_t i, bool on) { return button(u, "ne-btn", l, {.sensitive = on, .min_width = 84}, i); };
    Node page = (v(node(segmented(u, "ne-tab", {"Servers", "Channels to join", "Commands"}, s.tab)),
                   h(node(std::move(list)) | grow(1, 1) | min_size(0, 0),
                     v(node(side("_Add", 0, true)), node(side("_Remove", 1, sel)), node(side("_Edit", 2, sel))) | gap(6) | align(Align::stretch))
                       | gap(8) | align(Align::stretch) | height(130) | fill_width(),
                   node(card_title(u, "Connection")),
                   node(form_box(u, nodes(flip("Connect when nexchat starts", {}, s.autoconnect, 1), flip("Use SSL for all the servers", {}, s.ssl, 3),
                                      flip("Accept a bad certificate (unsafe)", "Unsafe: someone in between could read everything", s.invalid_certs, 4),
                                      flip("Connect to the selected server only", {}, s.selected_only, 0),
                                      flip("Bypass the proxy", {}, s.bypass_proxy, 2),
                                      form_row(u, "Character set", {}, combo(u, "ne-charset", s.charset, true, 260), true)))) | fill_width(),
                   node(card_title(u, "You on this network")), node(form_box(u, std::move(you))) | fill_width())
                 | gap(8) | align(Align::start) | pad(14) | fill_width()).build();
    Node area = (node(std::move(page)) | scroll(s.scroll) | min_size(0, 0) | clip).build();
    area.style().id = node_id("ne-area");
    return (v(h(node(scrolled(u, std::move(area), s.scroll, "ne-sb"))) | align(Align::stretch) | grow(1, 1) | min_size(0, 0) | fill_width(),
              node(paint::separator(u.L)),
              h(small_text(u, "Changes are saved as you make them."), spacer(), node(button(u, "ne-close", "_Close", {.is_default = true, .min_width = form::button_w}))) | align(Align::center) | pad(10, 14) | fill_width())
            | align(Align::stretch) | fill_both() | bg(u.L.ui.bg)).build();
}

}  // namespace nx::kit::ui
