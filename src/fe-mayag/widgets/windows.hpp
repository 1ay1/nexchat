// SPDX-License-Identifier: MIT
#pragma once
// windows.hpp — what the Network List and Edit Network windows share: their
// state, their sizes and the measurements of a dialog. network.hpp draws them.

#include "controls.hpp"

#include <array>
#include <string>
#include <vector>

namespace nx::kit::ui {

/// The default size of a window.
[[nodiscard]] inline Vec2 window_size(std::string_view which) {
    if (which == "main") return {1120, 720};
    if (which == "network-list") return {340, 600};
    if (which == "network-edit") return {500, 660};
    return {500, 360};
}

/// The smallest each window may be resized to: where its content still fits
/// without anything overlapping or being cut off.
[[nodiscard]] inline Vec2 window_min_size(std::string_view which) {
    if (which == "main") return {360, 240};
    if (which == "network-list") return {320, 560};
    if (which == "network-edit") return {480, 420};
    return {240, 160};
}

namespace form {
inline constexpr float button_w = 84;   ///< the narrowest push button
}  // namespace form

struct NetworkListState {
    std::string nick1, nick2, nick3, user;
    std::vector<std::string> networks;
    std::vector<int> favourites;
    int selected = 0;
    std::string filter;
    bool skip = false, favourites_only = false;
    ScrollState scroll{};
    int focus = -1;               ///< the entry with the caret: 0-3 user fields, 4 the filter (-1 none)
    int edit_row = -1;            ///< a network being renamed in place
    std::string edit_text;
    int caret = -1, anchor = -1;  ///< the focused entry's caret and selection anchor (bytes; -1: end / none)
    /// written by the view: caret positions of the entries 0-4 and the rename cell
    mutable std::array<std::vector<float>, 6> xs{};
};

struct NetworkEditState {
    std::string name;
    int tab = 0;
    std::vector<std::string> servers;
    std::vector<std::vector<std::string>> autojoin;
    std::vector<std::string> commands;
    bool selected_only = false, autoconnect = false, bypass_proxy = true, ssl = true, invalid_certs = false, global_info = true;
    std::string nick, nick2, real, user;
    std::string login;
    std::string password;
    std::string charset;
    int focus = -1;               ///< the entry with the caret (ne-entry i), -1 none
    int selected = 0;             ///< the row selected in the page's list
    int edit_row = -1, edit_col = -1;   ///< a list cell being edited in place
    std::string edit_text;
    int caret = -1, anchor = -1;  ///< the focused entry's caret and selection anchor
    /// written by the view: caret positions of ne-entry 0-4 and the list cell
    mutable std::array<std::vector<float>, 6> xs{};
    ScrollState scroll{};
};

namespace detail {
/// EntryOpts for a dialog entry that may have the caret.
[[nodiscard]] inline EntryOpts field_opts(bool focused, int caret, int anchor, std::string_view value,
                                          std::vector<float>* xs = nullptr) {
    EntryOpts o{.focused = focused, .xs = xs};
    if (!focused) return o;
    o.caret = caret;
    if (anchor >= 0) { o.sel_from = anchor; o.sel_to = caret < 0 ? static_cast<int>(value.size()) : caret; }
    return o;
}
}  // namespace detail

}  // namespace nx::kit::ui
