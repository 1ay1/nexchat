// SPDX-License-Identifier: MIT
#pragma once
// base.hpp — what every widget is handed
//
// Like mayag's own controls (widget/control.hpp): a widget DRAWS the values
// it is given and NAMES the nodes a user can act on (id_of(id[, i])). Hover,
// press and focus are read from the frame (Ctx), never stored; what a click
// means is the program's update(). Ui bundles the frame with the Look.
//
//   Ui u{look, ctx()};
//   button(u, "connect", "C_onnect", {.is_default = true})
//
// Ui models mayag::dsl::ControlContext, so stock mayag widgets take it too.

#include "look.hpp"

#include <kit/irc/format.hpp>

#include <mayag/mayag.hpp>

#include <string>
#include <string_view>
#include <vector>
#include <map>

namespace nx::kit::ui {

// the formatting codes are protocol (nx::kit::irc); the widgets draw them
using irc::Run;
using irc::Split;
using irc::parse_irc;
using irc::split_tab;
using irc::strip_irc;
using irc::utf8_len;

/// Where lists that keep no scroll state of their own scroll, by list id.
/// Lives in the model (a map: the layout keeps pointers into it).
using Scrolls = std::map<std::string, ScrollState, std::less<>>;

struct Ui {
    const Look& L;
    const Ctx&  c;
    Theme       theme;
    Scrolls*    scrolls = nullptr;   ///< the model's; null: such lists show every row
    float       card_w = 0;          ///< how wide the cards of this window are, for rows that wrap (in_cards)
    float       label_w = 170;       ///< the column of labels of a classic form (pickers.hpp's form_row)

    std::uint64_t memo_print, memo_pointer;   ///< the frame's part of every memo's key, asked for once

    Ui(const Look& look, const Ctx& ctx)
        : L(look), c(ctx), theme(look.theme()), memo_print(ctx.memo_fingerprint()), memo_pointer(ctx.memo_interaction()) {}

    /// build(), or what it made last time when `key` is the same: `key` has
    /// everything build() reads that isn't in the Look. (Whether the pointer is
    /// on it goes in the key too: asked inside, every move would undo it.)
    template <class F>
    [[nodiscard]] Node memo(MemoKey key, F&& build) const {
        if (L.rev == 0) return Node(build());
        return c.memoize_with(memo_print, memo_pointer, 0, key.add(L.rev), std::forward<F>(build));
    }

    /// This, for a page whose cards are `w` wide.
    [[nodiscard]] Ui in_cards(float w, float labels = 170) const { Ui x = *this; x.card_w = w; x.label_w = labels; return x; }
    /// How wide `n` is left to itself.
    [[nodiscard]] float width_of(const Node& n) const { return layout::measure(n, layout::Constraints::unbounded(), c.measurer()).x; }

    /// The scroll state of list `id` (made on first use), or null without a model.
    [[nodiscard]] const ScrollState* scroll_for(std::string_view id) const {
        return scroll_mut(id);
    }
    /// The same, for views that keep a row in sight (menus, dropdowns).
    [[nodiscard]] ScrollState* scroll_mut(std::string_view id) const {
        if (scrolls == nullptr) return nullptr;
        auto it = scrolls->find(id);
        if (it == scrolls->end()) it = scrolls->emplace(std::string{id}, ScrollState{}).first;
        return &it->second;
    }

    [[nodiscard]] bool hovered(std::uint64_t id) const noexcept { return c.hovered(id); }
    [[nodiscard]] bool pressed(std::uint64_t id) const noexcept { return c.pressed(id); }
    [[nodiscard]] bool focused(std::uint64_t id) const noexcept { return c.focused(id); }
    [[nodiscard]] bool hov(std::string_view id) const noexcept { return c.hovered(node_id(id)); }
    [[nodiscard]] bool hov(std::string_view id, std::size_t i) const noexcept { return c.hovered(node_id(id, i)); }
    [[nodiscard]] bool prs(std::string_view id) const noexcept { return c.pressed(node_id(id)); }
    [[nodiscard]] bool prs(std::string_view id, std::size_t i) const noexcept { return c.pressed(node_id(id, i)); }
    [[nodiscard]] bool foc(std::string_view id) const noexcept { return c.focused(node_id(id)); }

    /// Advance of `s` in the frame's real font (an estimate outside a frame).
    [[nodiscard]] float advance(std::string_view s, float size, bool mono) const {
        TextStyle st;
        st.size = size;
        st.family = mono ? FontFamily::mono : FontFamily::ui;
        return c.measurer().advance(s, st);
    }
    /// One cell of the chat font (it is monospace).
    [[nodiscard]] float cell() const { return advance("0", L.text_size, true); }
    /// One line of the chat box: 1.3 em + 1, or with gui_compact HexChat's own
    /// (the font's height, ~1.15 em for Menlo / DejaVu Sans Mono, + 1).
    [[nodiscard]] float chat_line() const { return std::round(L.text_size * (L.prefs.compact ? 1.15f : 1.3f)) + 1.0f; }
    /// A row of the tree / user list: the text plus the 4px + 3px cell padding
    /// (2px + 1px with gui_compact).
    [[nodiscard]] float list_row() const {
        return std::round(L.list_font() * 1.25f) + (L.prefs.compact ? 3.0f : L.dense(7, 5));
    }
};

// ── small text helpers ──────────────────────────────────────────────────

/// A UI label in the GTK font. Mnemonic underscores ("C_onnect") are dropped:
/// GTK4 only shows them while Alt is held.
[[nodiscard]] inline std::string mnemonic_strip(std::string_view s) {
    std::string r;
    r.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '_' && i + 1 < s.size() && s[i + 1] == '_') { r += '_'; ++i; continue; }
        if (s[i] == '_') continue;
        r += s[i];
    }
    return r;
}

[[nodiscard]] inline auto label(const Ui& u, std::string_view s) {
    return text_owned(mnemonic_strip(s)) | font(u.L.ui_size) | fg(u.L.ui.fg);
}
[[nodiscard]] inline auto label_c(const Ui& u, std::string_view s, Rgb c) {
    return text_owned(mnemonic_strip(s)) | font(u.L.ui_size) | fg(c);
}
/// a dim-label
[[nodiscard]] inline auto dim_label(const Ui& u, std::string_view s) {
    return text_owned(std::string{s}) | font(u.L.ui_size) | fg(u.L.ui.dim);
}
/// the bold section headings of the Network List / Preferences (<b>...</b>)
[[nodiscard]] inline auto heading(const Ui& u, std::string_view s) {
    return text_owned(std::string{s}) | font(u.L.ui_size) | bold | fg(u.L.ui.fg);
}
/// <i><span size="smaller">...</span></i> notes under a setting
[[nodiscard]] inline auto note(const Ui& u, std::string_view s) {
    return text_owned(std::string{s}) | font(u.L.ui_size * 0.833f) | italic | fg(u.L.ui.fg) | wrap_text;
}
/// text in the chat font
[[nodiscard]] inline auto mono(const Ui& u, std::string_view s, Rgb c) {
    return text_owned(std::string{s}) | font(u.L.text_size) | monospace | fg(c);
}

/// A 1px rule: GtkSeparator (@borders), or a pane handle. They take their
/// length from the parent's cross-axis stretch (the default), so they work
/// in auto-sized rows too, where a 100% length would mean "the whole page".
[[nodiscard]] inline Node hline(Rgb c, float thickness = 1.0f) {
    return (box() | height(thickness) | bg(c)).build();
}
[[nodiscard]] inline Node vline(Rgb c, float thickness = 1.0f) {
    return (box() | width(thickness) | bg(c)).build();
}
[[nodiscard]] inline Node gap_box(float w, float h) { return (box() | size(w, h)).build(); }

/// Build a vector<Node> from any mix of elements and Nodes.
template <class... Ks>
[[nodiscard]] std::vector<Node> nodes(Ks&&... ks) {
    std::vector<Node> v;
    v.reserve(sizeof...(Ks));
    (v.push_back(Node(std::forward<Ks>(ks))), ...);
    return v;
}

}  // namespace nx::kit::ui
