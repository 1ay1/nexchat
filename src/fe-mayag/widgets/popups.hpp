// SPDX-License-Identifier: MIT
#pragma once
// popups.hpp — the right-click menus and the small transient things
//
//   url_menu        a link: the URL (greyed), Open Link in Browser / Connect,
//                   Copy Selected Link, then the URL handlers
//   input_menu      the input box: spelling suggestions, the edit actions,
//                   Insert Attribute or Color Code
//   text_menu       empty chat text: copy / search / clear, then the main menu
//   tooltip_at      a tooltip where the pointer is
//   url_preview     the image a link points at, in an arrowless popover above
//                   the pointer, at most 360px on its longest side

#include "menu.hpp"

#include <string>
#include <vector>

namespace nx::kit::ui {

// ── menus ───────────────────────────────────────────────────────────────

/// A link's menu. URL handlers (urlhandlers.conf) follow the fixed items.
[[nodiscard]] inline std::vector<MenuEntry> url_menu(std::string_view url, std::vector<MenuEntry> handlers = {}) {
    using E = MenuEntry;
    std::string shown{url};
    if (shown.size() >= 52) {
        std::size_t n = 48;
        while (n > 0 && (static_cast<unsigned char>(shown[n]) & 0xC0) == 0x80) --n;   // not in the middle of a character
        shown = shown.substr(0, n) + "...";
    }
    std::vector<E> m{E{E::item, std::move(shown), {}, false, false}, E::sep(),
                     E{E::item, url.starts_with("irc://") || url.starts_with("ircs://") ? "Connect" : "Open Link in Browser"},
                     E{E::item, "Copy Selected Link"}};
    for (auto& h : handlers) m.push_back(std::move(h));
    return m;
}

/// "Insert Attribute or Color Code": the attributes in their own look, then
/// the 16 colours as swatches.
[[nodiscard]] inline MenuEntry attribute_menu() {
    using E = MenuEntry;
    const auto styled = [](std::string l, unsigned mk) { E e{E::item, std::move(l)}; e.markup = mk; return e; };
    const auto colours = [](int from) {
        std::vector<E> v;
        for (int i = from; i < from + 8; ++i) { E e{E::item, ""}; e.swatch = i; v.push_back(std::move(e)); }
        return v;
    };
    return E{E::submenu, "Insert Attribute or Color Code", {}, false, true,
             {styled("Bold", E::bold), styled("Underline", E::underline), styled("Italic", E::italic),
              styled("Strikethrough", E::strike), E{E::item, "Normal"},
              E{E::submenu, "Colors 0-7", {}, false, true, colours(0)},
              E{E::submenu, "Colors 8-15", {}, false, true, colours(8)}}};
}

/// The input box's menu. `word`: a misspelled word under the click (empty:
/// none), with its suggestions.
[[nodiscard]] inline std::vector<MenuEntry> input_menu(bool has_selection, std::string_view word = {},
                                                       const std::vector<std::string>& suggestions = {}) {
    using E = MenuEntry;
    std::vector<E> m;
    if (!word.empty()) {
        std::vector<E> sug;
        if (suggestions.empty()) { E none{E::item, "(no suggestions)", {}, false, false}; none.markup = E::italic; sug.push_back(none); }
        for (std::size_t i = 0; i < suggestions.size() && i < 10; ++i) sug.push_back(E{E::item, suggestions[i]});
        if (suggestions.size() > 10) {
            std::vector<E> more;
            for (std::size_t i = 10; i < suggestions.size(); ++i) more.push_back(E{E::item, suggestions[i]});
            sug.push_back(E::sep());
            sug.push_back(E{E::submenu, "More...", {}, false, true, std::move(more)});
        }
        sug.push_back(E::sep());
        sug.push_back(E{E::item, "Add \"" + std::string{word} + "\" to Dictionary"});
        sug.push_back(E{E::item, "Ignore All"});
        m.push_back(E{E::submenu, "Spelling Suggestions", {}, false, true, std::move(sug)});
        m.push_back(E::sep());
    }
    m.push_back(E{E::item, "Cu_t", {}, false, has_selection});
    m.push_back(E{E::item, "_Copy", {}, false, has_selection});
    m.push_back(E{E::item, "_Paste"});
    m.push_back(E{E::item, "_Delete", {}, false, has_selection});
    m.push_back(E::sep());
    m.push_back(E{E::item, "Select _All"});
    m.push_back(E{E::item, "Insert _Emoji"});
    m.push_back(E::sep());
    m.push_back(attribute_menu());
    return m;
}

/// Right-click on chat text that isn't a word: Reply where the server can
/// carry one, the text actions, then the whole main menu, each menu a submenu.
[[nodiscard]] inline std::vector<MenuEntry> text_menu(const MenuState& s, bool has_selection, bool has_line = true, bool can_reply = false, bool can_react = false) {
    using E = MenuEntry;
    const auto a = [&](std::string_view k) { return detail::acc(s, k); };
    std::vector<E> m{E{E::item, "_Copy", a("Ctrl+Shift+C"), false, has_selection}, E{E::item, "Copy _Line", {}, false, has_line},
                     E{E::item, "Select _All"}, E::sep(), E{E::item, "_Search Text\u2026", a("Ctrl+F")},
                     E{E::item, "C_lear Text"}, E{E::item, "Save Text\u2026"}, E::sep()};
    if (can_react) {
        // the ones people use; any other with /react
        static constexpr std::pair<const char*, const char*> some[] = {
            {"\U0001F44D", "Thumbs up"}, {"\u2764\uFE0F", "Heart"}, {"\U0001F602", "Laugh"}, {"\U0001F389", "Hooray"},
            {"\U0001F440", "Looking"}, {"\u2705", "Done"}, {"\U0001F64F", "Thanks"}, {"\U0001F525", "Fire"}, {"\U0001F44E", "Thumbs down"}};
        std::vector<E> emoji;
        for (const auto& [e, name] : some) {
            E it{E::item, std::string{e} + "  " + name};
            it.cmd = std::string{"react "} + e;
            emoji.push_back(std::move(it));
        }
        m.insert(m.begin(), {E{E::submenu, "R_eact", {}, false, true, std::move(emoji)}, E::sep()});
    }
    if (can_reply) {
        if (!can_react) m.insert(m.begin(), E::sep());
        m.insert(m.begin(), E{E::item, "_Reply"});
    }
    for (auto& menu : main_menu(s)) m.push_back(E{E::submenu, menu.title, {}, false, true, std::move(menu.items)});
    return m;
}

// ── tooltip, link preview ───────────────────────────────────────────────

/// A tooltip under the pointer (GTK puts it below, clamped into the window).
[[nodiscard]] inline Node tooltip_at(const Ui& u, std::string_view text_, Vec2 pointer) {
    const float w = std::min(u.advance(text_, u.L.ui_size, false) + 22.0f, 382.0f);
    const float x = std::clamp(pointer.x - w / 2, 4.0f, std::max(u.c.size.x - w - 4, 4.0f));
    const float y = pointer.y + 22 > u.c.size.y - 40 ? pointer.y - 34 : pointer.y + 22;
    return (node(tooltip(u, text_)) | absolute(x, y)).build();
}

/// The tooltip text the main window's gadgets show.
[[nodiscard]] inline std::string_view mode_tooltip(std::size_t i) {
    constexpr std::string_view t[] = {"Filter Colors", "No outside messages", "Topic Protection", "Invite Only",
                                      "Moderated", "Ban List", "", "", "Keyword", "User Limit"};
    return i < std::size(t) ? t[i] : std::string_view{};
}

struct PreviewImage {
    float width = 640, height = 427;   ///< the image's own size
    Rgb sky = hex(0x5b9bd5), ground = hex(0x4f7a3a), sun = hex(0xf6d55c);
};

/// The link preview: a picture fitted into 360px (never scaled up) in a
/// popover with a 1px @borders edge, its bottom centre just above `pointer`.
[[nodiscard]] inline Node url_preview(const Ui& u, const PreviewImage& img, Vec2 pointer) {
    const float k = std::min({1.0f, 360.0f / img.width, 360.0f / img.height});
    const float w = std::round(img.width * k), hgt = std::round(img.height * k);
    // no image decoding here: the picture is drawn (a landscape) at its size
    Node pic = (z(box() | size(w, hgt) | linear_gradient(img.sky, mix(img.sky, colors::white, 0.4f)),
                  box() | size(w * 0.18f, w * 0.18f) | pill | bg(img.sun) | absolute(w * 0.68f, hgt * 0.14f),
                  box() | size(w * 1.2f, hgt * 0.7f) | radius(w * 0.5f) | bg(mix(img.ground, colors::white, 0.15f))
                        | absolute(-w * 0.35f, hgt * 0.55f),
                  box() | size(w, hgt * 0.32f) | bg(img.ground) | absolute(0, hgt * 0.68f))
                | size(w, hgt) | clip).build();
    const float pw = w + 2 * 7, ph = hgt + 2 * 7;   // popover contents padding
    const float x = std::clamp(pointer.x - pw / 2, 2.0f, std::max(u.c.size.x - pw - 2, 2.0f));
    const float y = std::max(pointer.y - ph - 6, 2.0f);
    return (node(std::move(pic)) | pad(6) | bg(u.L.ui.bg) | border(1, u.L.ui.borders) | radius(6)
            | shadow(12, colors::black.fade(0.25f), {0, 2}) | absolute(x, y)).build();
}

}  // namespace nx::kit::ui
