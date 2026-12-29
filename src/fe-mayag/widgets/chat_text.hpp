// SPDX-License-Identifier: MIT
#pragma once
// chat_text.hpp — a line of chat as rows of text
//
// Where each row of a message begins, and where each character of it is.
// Drawing, a line's height, the selection and the pointer all read the same
// answer, so what's drawn is what was measured.
//
//   * the chat font is monospace, but not everything is in it: an emoji, a
//     kanji, an accent put on by a code of its own have their own widths
//   * a row ends at a space; between two kanji or emoji; and, in a word longer
//     than a row (a link), after a / or the like
//   * the punctuation that closes a phrase never begins a row

#include "base.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nx::kit::ui {

namespace detail {

[[nodiscard]] inline char32_t cp_at(std::string_view s, std::size_t i, std::size_t& next) noexcept {
    const auto b = [&](std::size_t k) { return k < s.size() ? static_cast<unsigned char>(s[k]) : 0u; };
    const unsigned c = b(i);
    const int n = c < 0x80 ? 1 : c >> 5 == 6 ? 2 : c >> 4 == 14 ? 3 : c >> 3 == 30 ? 4 : 1;
    char32_t v = n == 1 ? c : n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
    next = i + 1;
    for (int k = 1; k < n && (b(next) & 0xC0) == 0x80; ++k, ++next) v = v << 6 | (b(next) & 0x3F);
    // a byte that begins nothing: with the one before it, as utf8_len() counts
    while (next < s.size() && (b(next) & 0xC0) == 0x80) ++next;
    return v;
}

[[nodiscard]] constexpr bool within(char32_t c, char32_t a, char32_t b) noexcept { return c >= a && c <= b; }

/// Drawn on the character before it.
[[nodiscard]] constexpr bool is_mark(char32_t c) noexcept {
    if (c < 0x300) return false;
    if (within(c, 0x900, 0xD7F)) {      // the scripts of India share a plan, 128 codes each
        const char32_t k = c & 0x7F;
        return k <= 0x03 || within(k, 0x3A, 0x3C) || within(k, 0x3E, 0x4F) || within(k, 0x51, 0x57) || within(k, 0x62, 0x63);
    }
    return within(c, 0x300, 0x36F) || within(c, 0x591, 0x5C7) || within(c, 0x64B, 0x65F) || c == 0x670 || c == 0xE31 || within(c, 0xE34, 0xE3A)
        || within(c, 0xE47, 0xE4E) || within(c, 0x1AB0, 0x1AFF) || within(c, 0x1DC0, 0x1DFF) || within(c, 0x20D0, 0x20FF)
        || within(c, 0xFE00, 0xFE0F) || within(c, 0xFE20, 0xFE2F) || within(c, 0x1F3FB, 0x1F3FF) || within(c, 0xE0020, 0xE007F);
}
/// Letters that change with their neighbours: a word is as wide as it is, not
/// as its letters are.
[[nodiscard]] constexpr bool is_joining(char32_t c) noexcept {
    return within(c, 0x590, 0x109F) || within(c, 0x1780, 0x18AF) || within(c, 0xFB1D, 0xFDFF) || within(c, 0xFE70, 0xFEFF);
}
/// A row may end before and after it.
[[nodiscard]] constexpr bool is_loose(char32_t c) noexcept {
    return within(c, 0x2E80, 0x9FFF) || within(c, 0xAC00, 0xD7AF) || within(c, 0xF900, 0xFAFF) || within(c, 0xFF00, 0xFF60)
        || within(c, 0x1F1E6, 0x1FAFF) || within(c, 0x20000, 0x3FFFD);
}
[[nodiscard]] inline bool begins_no_row(char32_t c) noexcept {
    static constexpr std::u32string_view all = U",.!?:;)]}'\"\u2019\u201d\u2026\u3001\u3002\uff0c\uff0e\u30fb\uff1a\uff1b\uff1f\uff01\uff09\uff3d\uff5d"
                                               U"\u3009\u300b\u300d\u300f\u3011\u3015\u30fc\u3005\u3041\u3043\u3045\u3047\u3049\u3063\u3083\u3085\u3087"
                                               U"\u30a1\u30a3\u30a5\u30a7\u30a9\u30c3\u30e3\u30e5\u30e7";
    return all.find(c) != all.npos;
}
[[nodiscard]] inline bool ends_no_row(char32_t c) noexcept {
    static constexpr std::u32string_view all = U"([{\u2018\u201c\uff08\uff3b\uff5b\u3008\u300a\u300c\u300e\u3010\u3014";
    return all.find(c) != all.npos;
}

}  // namespace detail

/// The widths of the chat font: a cell, and what isn't one. The pointer asks
/// between frames, when there's no font to ask: it gets what the last frame
/// measured.
struct ChatFont {
    float size = 0, cell = 8;
    std::unordered_map<std::string, float> wide{};
    std::function<float(std::string_view)> measure{};     // only while a frame is laid out

    [[nodiscard]] float width(std::string_view s) {
        if (const auto it = wide.find(std::string{s}); it != wide.end()) return it->second;
        if (!measure) return 2 * cell;
        if (wide.size() > 20000) wide.clear();
        return wide[std::string{s}] = measure(s);
    }
};
[[nodiscard]] inline ChatFont& chat_font() {
    static ChatFont f;
    return f;
}
/// For the length of a frame.
struct ChatFontFrame {
    explicit ChatFontFrame(const Ui& u) {
        ChatFont& f = chat_font();
        const float cell = std::max(u.cell(), 1.0f);
        if (f.size != u.L.text_size || f.cell != cell) f.wide.clear();
        f.size = u.L.text_size;
        f.cell = cell;
        f.measure = [&u](std::string_view s) { return u.advance(s, u.L.text_size, true); };
    }
    ~ChatFontFrame() { chat_font().measure = {}; }
    ChatFontFrame(const ChatFontFrame&) = delete;
    ChatFontFrame& operator=(const ChatFontFrame&) = delete;
};

/// Plain text laid out in rows. Positions are codepoints, as the selection's.
struct TextRows {
    std::string plain;
    std::vector<std::size_t> byte;      ///< where each codepoint begins; one more: the end
    std::vector<float> x;               ///< its place if it were all one row; one more: the end
    std::vector<char> head;             ///< 0: a part of the character before it
    std::vector<int> starts{0};         ///< the first codepoint of each row

    [[nodiscard]] int size() const noexcept { return static_cast<int>(byte.size()) - 1; }
    [[nodiscard]] int rows() const noexcept { return static_cast<int>(starts.size()); }
    [[nodiscard]] int row_end(int r) const noexcept { return r + 1 < rows() ? starts[static_cast<std::size_t>(r) + 1] : size(); }
    [[nodiscard]] float at(int cp) const noexcept { return x[static_cast<std::size_t>(cp)]; }
    [[nodiscard]] float width() const noexcept { return x.back(); }
    [[nodiscard]] std::string_view text(int a, int b) const noexcept {
        return std::string_view{plain}.substr(byte[static_cast<std::size_t>(a)], byte[static_cast<std::size_t>(b)] - byte[static_cast<std::size_t>(a)]);
    }
    /// The place nearest `dx` along row r, never inside a character.
    [[nodiscard]] int nearest(int r, float dx) const noexcept {
        const int a = starts[static_cast<std::size_t>(r)], b = row_end(r);
        int best = a;
        for (int k = a; k <= b; ++k)
            if ((k == b || head[static_cast<std::size_t>(k)] != 0) && std::abs(at(k) - at(a) - dx) < std::abs(at(best) - at(a) - dx)) best = k;
        return best;
    }
};

[[nodiscard]] inline TextRows text_rows(std::string plain, float width) {
    using namespace detail;
    ChatFont& f = chat_font();
    TextRows t;
    t.plain = std::move(plain);
    const std::string_view s = t.plain;
    std::vector<char32_t> cps;
    cps.reserve(s.size());
    for (std::size_t i = 0, next = 0; i < s.size(); i = next) { t.byte.push_back(i); cps.push_back(cp_at(s, i, next)); }
    t.byte.push_back(s.size());
    const int n = static_cast<int>(cps.size());
    const auto cp = [&](int i) { return cps[static_cast<std::size_t>(i)]; };
    t.x.assign(static_cast<std::size_t>(n) + 1, 0.0f);
    t.head.assign(static_cast<std::size_t>(n) + 1, 1);

    // where everything is
    for (int i = 0; i < n;) {
        const auto k = static_cast<std::size_t>(i);
        if (cp(i) < 0x80 && !(i + 1 < n && is_mark(cp(i + 1)))) { t.x[k + 1] = t.x[k] + f.cell; ++i; continue; }
        if (is_joining(cp(i))) {        // a word of it, measured as it grows
            int j = i;
            while (j < n && (is_joining(cp(j)) || is_mark(cp(j)) || cp(j) == 0x200D || cp(j) == 0x200C)) ++j;
            for (int m = i; m < j; ++m) {
                const auto q = static_cast<std::size_t>(m);
                if (m > i && (is_mark(cp(m)) || cp(m) == 0x200D || cp(m) == 0x200C)) t.head[q] = 0;
                t.x[q + 1] = t.x[k] + f.width(t.text(i, m + 1));
            }
            i = j;
            continue;
        }
        int j = i + 1;                  // one character, whatever it's made of
        if (within(cp(i), 0x1F1E6, 0x1F1FF) && j < n && within(cp(j), 0x1F1E6, 0x1F1FF)) ++j;      // a flag
        while (j < n && (is_mark(cp(j)) || cp(j) == 0x200D)) j += cp(j) == 0x200D && j + 1 < n ? 2 : 1;
        const float to = t.x[k] + f.width(t.text(i, j));
        for (int m = i + 1; m <= j; ++m) { t.x[static_cast<std::size_t>(m)] = to; if (m < j) t.head[static_cast<std::size_t>(m)] = 0; }
        i = j;
    }
    // and where the rows end
    const float room = std::max(width, f.cell) + 0.05f;
    const auto may_end = [&](int k) {           // before codepoint k, k > 0
        if (t.head[static_cast<std::size_t>(k)] == 0) return false;
        if (cp(k - 1) == ' ') return cp(k) != ' ';
        return (is_loose(cp(k - 1)) || is_loose(cp(k)) || is_mark(cp(k - 1))) && (is_loose(cp(k)) || is_loose(cp(k - 1)))
            && !begins_no_row(cp(k)) && !ends_no_row(cp(k - 1));
    };
    int row = 0;
    const auto begin = [&](int k) { row = k; t.starts.push_back(k); };
    for (int i = 0; i < n;) {
        int j = i + 1;
        while (j < n && !may_end(j)) ++j;
        int ink = j;
        while (ink > i && cp(ink - 1) == ' ') --ink;
        if (i > row && t.at(ink) - t.at(row) > room) begin(i);
        while (t.at(ink) - t.at(row) > room) {
            int k = row + 1;
            for (int q = k; q <= ink && t.at(q) - t.at(row) <= room; ++q) if (t.head[static_cast<std::size_t>(q)] != 0) k = q;
            while (k < ink && t.head[static_cast<std::size_t>(k)] == 0) ++k;
            // a link: at one of its joints, when that isn't far back
            for (int q = k; q > row + 1 && t.at(k) - t.at(q) < width * 0.35f; --q)
                if (std::u32string_view{U"/?&=-_.,;:#%+"}.find(cp(q - 1)) != std::u32string_view::npos && cp(q) != '/') { k = q; break; }
            if (k >= ink) break;
            begin(k);
        }
        i = j;
    }
    return t;
}

}  // namespace nx::kit::ui
