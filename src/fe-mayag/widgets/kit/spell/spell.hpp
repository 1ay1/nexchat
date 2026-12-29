// SPDX-License-Identifier: MIT
#pragma once
// spell.hpp — spell checking with the platform's own checker
//
// Checker is the platform's dictionary behind one small interface:
//
//   macOS    NSSpellChecker: the system's dictionaries, each line's language
//            read by NLLanguageRecognizer, and the personal dictionary every
//            other app shares (a word learned here is learned everywhere)
//   Windows  the Spell Checking API (ISpellCheckerFactory): one checker per
//            language you use; a word is wrong only if all of them say so
//   Linux    Enchant 2 (loaded at run time): Hunspell, Nuspell, Aspell or
//            Voikko, whichever dictionaries are installed
//   other    none (check() finds nothing)
//
// What gets checked is decided here, not by the platform: check_line()
// picks the words of an IRC line worth checking -- not a /command, a
// channel, a link, a hostmask, a nick in the channel, an ACRONYM, a
// camelCase name, a word with digits or underscores, or the word you are
// still typing -- and asks the checker about those only.

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace nx::kit::spell {

/// [from, to) in bytes of UTF-8 text.
using Range = std::pair<int, int>;

class Checker {
public:
    virtual ~Checker() = default;
    /// what's checking ("macOS", "Enchant (hunspell)", "off")
    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual bool available() const { return true; }
    /// the dictionaries installed (codes: "en_GB", "fr" ...)
    [[nodiscard]] virtual std::vector<std::string> languages() = 0;
    /// "" : find the language by itself (or follow the system's)
    virtual void set_language(std::string_view code) = 0;
    /// Which of `words` (ranges of `text`) are misspelled. The checker sees
    /// the whole line, so it can tell its language from the context.
    [[nodiscard]] virtual std::vector<Range> check(std::string_view text, std::span<const Range> words) = 0;
    /// what `word` might have meant, best first
    [[nodiscard]] virtual std::vector<std::string> suggest(std::string_view text, Range word) = 0;
    /// into the personal dictionary, for good
    virtual void learn(std::string_view word) = 0;
    /// accepted until nexchat quits
    virtual void ignore(std::string_view word) = 0;
};

/// The best checker this platform has (never null: a no-op when there is none).
[[nodiscard]] std::unique_ptr<Checker> make_native();

/// A checker that knows nothing (spelling off).
class Off final : public Checker {
public:
    [[nodiscard]] std::string name() const override { return "off"; }
    [[nodiscard]] bool available() const override { return false; }
    [[nodiscard]] std::vector<std::string> languages() override { return {}; }
    void set_language(std::string_view) override {}
    [[nodiscard]] std::vector<Range> check(std::string_view, std::span<const Range>) override { return {}; }
    [[nodiscard]] std::vector<std::string> suggest(std::string_view, Range) override { return {}; }
    void learn(std::string_view) override {}
    void ignore(std::string_view) override {}
};

namespace detail {

/// The codepoint at byte `i` and its length (bad UTF-8: the byte, length 1).
[[nodiscard]] inline std::pair<char32_t, int> decode(std::string_view s, std::size_t i) noexcept {
    const auto b = [&](std::size_t k) { return static_cast<unsigned char>(s[k]); };
    const unsigned char c = b(i);
    const int n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
    if (n == 1 || i + static_cast<std::size_t>(n) > s.size()) return {c, 1};
    char32_t cp = c & (0x7F >> n);
    for (int k = 1; k < n; ++k) {
        if ((b(i + static_cast<std::size_t>(k)) & 0xC0) != 0x80) return {c, 1};
        cp = (cp << 6) | (b(i + static_cast<std::size_t>(k)) & 0x3F);
    }
    return {cp, n};
}

/// A letter, for splitting words: ASCII letters, and the scripts from
/// Latin-1 up to (not into) the general punctuation and symbols; emoji and
/// symbols are not.
[[nodiscard]] constexpr bool letter(char32_t c) noexcept {
    if (c < 0x80) return std::isalpha(static_cast<int>(c)) != 0;
    if (c == 0xD7 || c == 0xF7) return false;   // × ÷
    return (c >= 0xC0 && c < 0x2000) || (c >= 0x3040 && c < 0xD800) || (c >= 0xF900 && c < 0xFE00);
}
/// Glue inside a token: digits, '_' and the like make it a name, not a word.
[[nodiscard]] constexpr bool word_glue(char32_t c) noexcept {
    return (c < 0x80 && std::isdigit(static_cast<int>(c)) != 0) || c == '_' || c == '\'' || c == 0x2019;
}

[[nodiscard]] inline bool iequal(std::string_view a, std::string_view b) noexcept {
    return a.size() == b.size() && std::ranges::equal(a, b, [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

}  // namespace detail

/// The words of `text` worth checking: see the top of the file. `known`:
/// words never to flag (the channel's nicks, channels, words ignored);
/// `caret`: where the caret is (the word it touches is still being typed;
/// -1: none).
[[nodiscard]] inline std::vector<Range> words_to_check(std::string_view text, std::span<const std::string> known, int caret = -1) {
    std::vector<Range> out;
    // the line, cut at whitespace (and mIRC codes) into chunks
    std::vector<Range> chunks;
    for (std::size_t i = 0; i < text.size();) {
        while (i < text.size() && static_cast<unsigned char>(text[i]) <= ' ') ++i;
        const std::size_t a = i;
        while (i < text.size() && static_cast<unsigned char>(text[i]) > ' ') ++i;
        if (i > a) chunks.emplace_back(static_cast<int>(a), static_cast<int>(i));
    }
    std::size_t first = 0;
    if (!chunks.empty() && text[static_cast<std::size_t>(chunks[0].first)] == '/' && !text.starts_with("//")) {
        // a command: never its name or arguments, only the free text of
        // those that take some (a channel in it is skipped below anyway)
        const std::string_view cmd = text.substr(static_cast<std::size_t>(chunks[0].first), static_cast<std::size_t>(chunks[0].second - chunks[0].first));
        const auto is = [&](std::initializer_list<std::string_view> names) {
            return std::ranges::any_of(names, [&](std::string_view n) { return detail::iequal(cmd, n); });
        };
        if (is({"/me", "/say", "/quit", "/away", "/topic", "/part", "/leave", "/amsg", "/ame"})) first = 1;
        else if (is({"/msg", "/notice", "/query", "/kick", "/describe"})) first = 2;   // after the target
        else return out;
    }
    for (std::size_t c = first; c < chunks.size(); ++c) {
        const auto [ca, cb] = chunks[c];
        const std::string_view chunk = text.substr(static_cast<std::size_t>(ca), static_cast<std::size_t>(cb - ca));
        if (chunk.find("://") != std::string_view::npos || chunk.starts_with("www.") || chunk.find('@') != std::string_view::npos
            || chunk.starts_with('#') || chunk.starts_with('&') || chunk.starts_with('<') || chunk.find('/') != std::string_view::npos
            || chunk.find('\\') != std::string_view::npos || chunk.find('=') != std::string_view::npos)
            continue;   // a link, an address, a channel, a path, code
        // the tokens of the chunk: letters with their glue
        for (std::size_t i = static_cast<std::size_t>(ca); i < static_cast<std::size_t>(cb);) {
            auto [cp, n] = detail::decode(text, i);
            if (!detail::letter(cp) && !detail::word_glue(cp)) { i += static_cast<std::size_t>(n); continue; }
            const std::size_t a = i;
            bool digits = false, under = false, upper_inside = false, lower = false;
            int upper = 0, letters = 0;
            while (i < static_cast<std::size_t>(cb)) {
                std::tie(cp, n) = detail::decode(text, i);
                if (!detail::letter(cp) && !detail::word_glue(cp)) break;
                if (cp < 0x80 && std::isdigit(static_cast<int>(cp))) digits = true;
                if (cp == '_') under = true;
                if (detail::letter(cp)) {
                    const bool up = cp < 0x80 ? std::isupper(static_cast<int>(cp)) != 0 : false;
                    if (up) { ++upper; if (letters > 0) upper_inside = true; }
                    else if (cp < 0x80) lower = true;
                    ++letters;
                }
                i += static_cast<std::size_t>(n);
            }
            // trailing apostrophes aren't the word's ("dogs'")
            std::size_t b = i;
            while (b > a && (text[b - 1] == '\'')) --b;
            if (b >= a + 3 && text.substr(b - 3, 3) == "\xE2\x80\x99") b -= 3;
            const std::string_view w = text.substr(a, b - a);
            if (letters < 2 || digits || under) continue;
            if (upper == letters) continue;            // an ACRONYM
            if (upper_inside && lower) continue;       // camelCase, iPhone, GitHub
            if (std::ranges::any_of(known, [&](const std::string& k) { return detail::iequal(k, w); })) continue;
            if (caret >= static_cast<int>(a) && caret <= static_cast<int>(i)) continue;   // still being typed
            out.emplace_back(static_cast<int>(a), static_cast<int>(b));
        }
    }
    return out;
}

/// The misspelled words of an IRC line: words_to_check(), asked of `c`.
[[nodiscard]] inline std::vector<Range> check_line(Checker& c, std::string_view text, std::span<const std::string> known, int caret = -1) {
    if (!c.available() || text.empty()) return {};
    const std::vector<Range> words = words_to_check(text, known, caret);
    if (words.empty()) return {};
    return c.check(text, words);
}

/// The misspelled word at byte `at` of `ranges`, if any.
[[nodiscard]] inline const Range* range_at(const std::vector<Range>& ranges, int at) noexcept {
    for (const Range& r : ranges) if (at >= r.first && at <= r.second) return &r;
    return nullptr;
}

/// A checker with its words in a list (tests; and the last resort).
class WordList final : public Checker {
public:
    explicit WordList(std::vector<std::string> good) : good_(std::move(good)) {}
    [[nodiscard]] std::string name() const override { return "word list"; }
    [[nodiscard]] std::vector<std::string> languages() override { return {"en"}; }
    void set_language(std::string_view) override {}
    [[nodiscard]] std::vector<Range> check(std::string_view text, std::span<const Range> words) override {
        std::vector<Range> bad;
        for (const Range& r : words) {
            const std::string_view w = text.substr(static_cast<std::size_t>(r.first), static_cast<std::size_t>(r.second - r.first));
            if (!std::ranges::any_of(good_, [&](const std::string& g) { return detail::iequal(g, w); })) bad.push_back(r);
        }
        return bad;
    }
    [[nodiscard]] std::vector<std::string> suggest(std::string_view text, Range r) override {
        // the listed words one edit away (a transposition counts as one)
        const std::string_view w = text.substr(static_cast<std::size_t>(r.first), static_cast<std::size_t>(r.second - r.first));
        std::vector<std::string> out;
        for (const std::string& g : good_)
            if (distance(w, g) <= 1) out.push_back(g);
        return out;
    }
    void learn(std::string_view w) override { good_.emplace_back(w); }
    void ignore(std::string_view w) override { good_.emplace_back(w); }

private:
    /// Optimal string alignment distance, case-blind.
    [[nodiscard]] static std::size_t distance(std::string_view a, std::string_view b) {
        const auto eq = [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); };
        std::vector<std::vector<std::size_t>> d(a.size() + 1, std::vector<std::size_t>(b.size() + 1));
        for (std::size_t i = 0; i <= a.size(); ++i) d[i][0] = i;
        for (std::size_t j = 0; j <= b.size(); ++j) d[0][j] = j;
        for (std::size_t i = 1; i <= a.size(); ++i)
            for (std::size_t j = 1; j <= b.size(); ++j) {
                d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (eq(a[i - 1], b[j - 1]) ? 0u : 1u)});
                if (i > 1 && j > 1 && eq(a[i - 1], b[j - 2]) && eq(a[i - 2], b[j - 1])) d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
            }
        return d[a.size()][b.size()];
    }

    std::vector<std::string> good_;
};

}  // namespace nx::kit::spell
