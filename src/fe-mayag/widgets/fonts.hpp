#pragma once
// app/fonts.hpp — the program's font stack and the chat font choice
//
//   app_fonts()          the one FontStack every window draws with
//   chat_font_families() the installed monospace families, for the
//                        Preferences dropdown (the platform default first)
//   use_chat_font(name)  make `name` the chat font, live (a family loaded
//                        once is only re-selected after that)

#include <mayag/mayag.hpp>

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ircpp::app {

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

/// Every installed monospace family, sorted, the default first.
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
        return v;
    }();
    return all;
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

}  // namespace ircpp::app
