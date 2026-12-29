// SPDX-License-Identifier: MIT
#pragma once
// ircfmt.hpp — mIRC formatting codes to styled runs
//
// The codes a chat box draws (and text events emit through %B %C %H %O ...):
//   ^B 0x02 bold      ^C 0x03 colour fg[,bg]   ^O 0x0f reset
//   ^V 0x16 reverse   ^] 0x1d italic           ^^ 0x1e strikethrough
//   ^_ 0x1f underline ^H 0x08 hidden           ^F 0x06 blink (ignored)
//   ^D 0x04 hex colour RRGGBB[,RRGGBB]
// A line is "left\tright": the part before the tab goes in the nick
// column (right-aligned to the indent), the rest is the message.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nx::kit::irc {

struct Run {
    std::string text;
    int  fg = -1;            ///< palette slot, -1: the default text colour
    int  bg = -1;
    std::uint32_t fg_rgb = 0, bg_rgb = 0;   ///< ^D colours, when has_*_rgb
    bool has_fg_rgb = false, has_bg_rgb = false;
    bool bold = false, italic = false, underline = false, strike = false, reverse = false;
    bool hidden = false;

    [[nodiscard]] bool same_style(const Run& o) const {
        return fg == o.fg && bg == o.bg && bold == o.bold && italic == o.italic &&
               underline == o.underline && strike == o.strike && reverse == o.reverse &&
               hidden == o.hidden && has_fg_rgb == o.has_fg_rgb && fg_rgb == o.fg_rgb &&
               has_bg_rgb == o.has_bg_rgb && bg_rgb == o.bg_rgb;
    }
};

namespace detail {
inline int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
inline bool read_hex6(std::string_view s, std::size_t& i, std::uint32_t& out) {
    if (i + 6 > s.size()) return false;
    std::uint32_t v = 0;
    for (std::size_t k = 0; k < 6; ++k) {
        const int h = hexval(s[i + k]);
        if (h < 0) return false;
        v = v << 4 | static_cast<std::uint32_t>(h);
    }
    out = v;
    i += 6;
    return true;
}
}  // namespace detail

/// Split `s` into runs of one style each. Hidden text (^H) is kept as runs
/// with hidden=true so callers can choose; strip_hidden drops it.
[[nodiscard]] inline std::vector<Run> parse_irc(std::string_view s, bool strip_hidden = true) {
    std::vector<Run> out;
    Run cur;
    const auto flush = [&] {
        if (cur.text.empty()) return;
        if (!(strip_hidden && cur.hidden)) {
            if (!out.empty() && out.back().same_style(cur)) out.back().text += cur.text;
            else out.push_back(cur);
        }
        cur.text.clear();
    };
    for (std::size_t i = 0; i < s.size();) {
        const char ch = s[i];
        switch (ch) {
            case '\002': flush(); cur.bold = !cur.bold; ++i; break;
            case '\035': flush(); cur.italic = !cur.italic; ++i; break;
            case '\037': flush(); cur.underline = !cur.underline; ++i; break;
            case '\036': flush(); cur.strike = !cur.strike; ++i; break;
            case '\026': flush(); cur.reverse = !cur.reverse; ++i; break;
            case '\010': flush(); cur.hidden = !cur.hidden; ++i; break;
            case '\006': ++i; break;
            case '\017': {
                flush();
                const bool hid = cur.hidden;   // ^O doesn't end hidden text
                cur = Run{};
                cur.hidden = hid;
                ++i;
                break;
            }
            case '\003': {
                flush();
                ++i;
                int fg = -1, bg = -1, n = 0;
                while (i < s.size() && n < 2 && s[i] >= '0' && s[i] <= '9') {
                    fg = (fg < 0 ? 0 : fg * 10) + (s[i] - '0');
                    ++i; ++n;
                }
                if (fg >= 0 && i + 1 < s.size() && s[i] == ',' && s[i + 1] >= '0' && s[i + 1] <= '9') {
                    ++i; n = 0;
                    while (i < s.size() && n < 2 && s[i] >= '0' && s[i] <= '9') {
                        bg = (bg < 0 ? 0 : bg * 10) + (s[i] - '0');
                        ++i; ++n;
                    }
                }
                if (fg < 0) { cur.fg = cur.bg = -1; cur.has_fg_rgb = cur.has_bg_rgb = false; break; }
                // 32..98 fold onto the 32 palette slots; 99 is "default"
                cur.fg = fg == 99 ? -1 : fg % 32;
                cur.has_fg_rgb = false;
                if (bg >= 0) { cur.bg = bg == 99 ? -1 : bg % 32; cur.has_bg_rgb = false; }
                break;
            }
            case '\004': {
                flush();
                ++i;
                std::uint32_t v = 0;
                if (detail::read_hex6(s, i, v)) {
                    cur.fg_rgb = v; cur.has_fg_rgb = true; cur.fg = -1;
                    if (i < s.size() && s[i] == ',') {
                        std::size_t j = i + 1;
                        if (detail::read_hex6(s, j, v)) { i = j; cur.bg_rgb = v; cur.has_bg_rgb = true; cur.bg = -1; }
                    }
                } else {
                    cur.has_fg_rgb = cur.has_bg_rgb = false;
                }
                break;
            }
            default:
                cur.text += ch;
                ++i;
        }
    }
    flush();
    return out;
}

/// The text without any codes (what a search or the width estimate sees).
[[nodiscard]] inline std::string strip_irc(std::string_view s) {
    std::string r;
    for (const Run& run : parse_irc(s)) r += run.text;
    return r;
}

/// "left\tright" -> {left, right}; no tab: {"", s}
struct Split { std::string_view left, right; };
[[nodiscard]] inline Split split_tab(std::string_view s) {
    const auto t = s.find('\t');
    if (t == std::string_view::npos) return {{}, s};
    return {s.substr(0, t), s.substr(t + 1)};
}

/// The number of UTF-8 characters (cells in a monospace font).
[[nodiscard]] inline int utf8_len(std::string_view s) {
    int n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

}  // namespace nx::kit::irc
