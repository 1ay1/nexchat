// SPDX-License-Identifier: MIT
#pragma once
// app/fonts.hpp — the program's font stack and its two fonts
//
//   app_fonts()          the one FontStack every window draws with
//   chat_font_families() the installed families for the chat, for the
//                        Preferences dropdown: the platform's monospace
//                        first, then the other monospace ones, then the rest
//   use_chat_font(name)  make `name` the chat font, live (a family loaded
//                        once is only re-selected after that)
//   ui_font_families()   the installed families for everything else
//   use_ui_font(name)    make `name` the window's font ("": the stack's own)
//   parse_font / installed_family   "Inter Semi-Bold 10" as a family that is
//                        installed and a size

#include <mayag/mayag.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace nx::kit::app {

using namespace mayag;

[[nodiscard]] inline std::shared_ptr<typo::FontStack> app_fonts() {
    static auto f = [] {
        auto s = typo::system::default_stack(typo::FontConfig{.mode = typo::RenderMode::hybrid, .atlas_size = 1024});
        (void)typo::system::attach_family(*s, FontFamily::mono);   // the platform's monospace, until a pref says
        return s;
    }();
    return f;
}

/// The chat font the platform picks when the user hasn't.
[[nodiscard]] inline std::string default_chat_font() {
    const auto& db = typo::system::Database::instance();
    if (const auto* e = db.first_available(typo::system::mono_font_families())) return e->family;
    return "Monospace";
}

namespace detail {
/// Families text can be set in: with outlines, not an emoji or symbol face,
/// not one the system hides. Sorted, each once.
[[nodiscard]] inline std::vector<std::string> text_families(bool mono) {
    std::vector<std::string> v;
    for (const auto& e : typo::system::Database::instance().entries())
        if (e.monospace == mono && e.outlines && !e.color && !e.family.empty() && e.family[0] != '.'
            && !e.family.contains("dings") && !e.family.contains("Symbol") && !e.family.contains("Emoji")
            && !e.family.contains("Icons") && !e.family.contains("Nerd Font")) v.push_back(e.family);      // Webdings says it's monospace
    std::ranges::sort(v);
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}
}  // namespace detail

/// The installed families for the chat: the default first, then the other
/// monospace ones (where columns line up), then every other.
[[nodiscard]] inline const std::vector<std::string>& chat_font_families() {
    static const std::vector<std::string> all = [] {
        std::vector<std::string> v;
        for (const auto& e : typo::system::Database::instance().entries())
            if (e.monospace && e.outlines && !e.color && !e.family.empty() && e.family[0] != '.'
                && !e.family.contains("dings")) v.push_back(e.family);      // Webdings says it's monospace
        std::ranges::sort(v);
        v.erase(std::unique(v.begin(), v.end()), v.end());
        const std::string d = default_chat_font();
        std::erase(v, d);
        v.insert(v.begin(), d);
        for (std::string& f : detail::text_families(false))
            if (std::ranges::find(v, f) == v.end()) v.push_back(std::move(f));
        return v;
    }();
    return all;
}

/// A font as a preference names it: "Inter 10", "Inter Semi-Bold 10", "Inter".
struct NamedFont { std::string family; float pt = 0; };     // pt 0: no size said
[[nodiscard]] inline NamedFont parse_font(std::string s) {
    const auto trim = [&] { while (!s.empty() && (s.back() == ' ' || s.back() == ',')) s.pop_back(); };
    NamedFont f;
    trim();
    if (const auto sp = s.find_last_of(" ,"); sp != std::string::npos) {
        char* end = nullptr;
        const double v = std::strtod(s.c_str() + sp + 1, &end);
        if (end != s.c_str() + sp + 1 && *end == 0 && v > 0) { f.pt = static_cast<float>(v); s.resize(sp); trim(); }
    }
    f.family = std::move(s);
    return f;
}
/// `name` as a family that's installed: itself, or without the style words
/// after it ("Inter Semi-Bold" is Inter). "": not installed.
[[nodiscard]] inline std::string installed_family(std::string name) {
    const auto& db = typo::system::Database::instance();
    while (!name.empty()) {
        const std::array<std::string_view, 1> one{name};
        if (const auto* e = db.first_available(one)) return e->family;
        const auto sp = name.rfind(' ');
        if (sp == std::string::npos) break;
        name.resize(sp);
    }
    return {};
}

/// The family the stack starts with: the platform's own, as mayag knows it.
[[nodiscard]] inline std::string default_ui_font() {
    const auto& db = typo::system::Database::instance();
    const auto list = typo::system::ui_font_families();
    if (const auto* e = db.first_available(list)) return e->family;
    return "Sans";
}
/// The installed families for the window's own text, sorted.
[[nodiscard]] inline const std::vector<std::string>& ui_font_families() {
    static const std::vector<std::string> all = [] {
        std::vector<std::string> v = detail::text_families(false);
        for (std::string& f : detail::text_families(true)) v.push_back(std::move(f));
        return v;
    }();
    return all;
}
/// What the window's text is set in now ("": the stack's own choice).
[[nodiscard]] inline std::string& ui_font_now() {
    static std::string f;
    return f;
}
/// Make `family` the window's font ("": back to the stack's own). True when it changed.
inline bool use_ui_font(const std::string& family) {
    static std::map<std::string, std::size_t> loaded;   // family -> its face in the stack
    std::string& current = ui_font_now();
    if (family == current) return false;
    typo::FontStack& s = *app_fonts();
    if (family.empty()) s.unset_family(FontFamily::ui);
    else if (const auto it = loaded.find(family); it != loaded.end()) {
        if (!s.select_family(FontFamily::ui, it->second)) return false;
        s.name_family(FontFamily::ui, family);
    } else {
        const std::array<std::string_view, 1> one{family};
        const auto got = typo::system::attach_family(s, FontFamily::ui, one);
        if (!got) return false;
        loaded[family] = got->face;
    }
    current = family;
    return true;
}

/// Make `family` the chat font (empty: the default). True when it changed.
inline bool use_chat_font(const std::string& family) {
    static std::string current = app_fonts()->family_name(FontFamily::mono);
    static std::map<std::string, std::size_t> loaded;   // family -> its face in the stack
    const std::string want = family.empty() ? default_chat_font() : family;
    if (want == current) return false;
    typo::FontStack& s = *app_fonts();
    if (const auto it = loaded.find(want); it != loaded.end()) {
        if (!s.select_family(FontFamily::mono, it->second)) return false;
        s.name_family(FontFamily::mono, want);
    } else {
        const std::array<std::string_view, 1> one{want};
        const auto got = typo::system::attach_family(s, FontFamily::mono, one);
        if (!got) return false;
        loaded[want] = got->face;
    }
    current = want;
    return true;
}

}  // namespace nx::kit::app
