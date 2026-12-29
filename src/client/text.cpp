// SPDX-License-Identifier: MIT
#include "text.hpp"

#include <algorithm>
#include <charconv>
#include <format>

namespace nx::client {
namespace {

/// Exactly `count` digits off the front of `s`.
bool digits(std::string_view& s, std::size_t count, int& out) noexcept {
    if (s.size() < count) return false;
    out = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        out = out * 10 + (s[i] - '0');
    }
    s.remove_prefix(count);
    return true;
}

bool skip(std::string_view& s, char c) noexcept {
    if (!s.starts_with(c)) return false;
    s.remove_prefix(1);
    return true;
}

constexpr bool is_digit(char c) noexcept { return c >= '0' && c <= '9'; }
constexpr bool is_hex(char c) noexcept {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
/// Part of a word: letters, digits, and anything that isn't ASCII.
constexpr bool in_word(char c) noexcept {
    return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           static_cast<unsigned char>(c) >= 0x80;
}
constexpr bool inside_character(char c) noexcept { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

}  // namespace

std::string_view next_word(std::string_view& rest) noexcept {
    rest.remove_prefix(std::min(rest.find_first_not_of(' '), rest.size()));
    const auto word = rest.substr(0, rest.find(' '));
    rest.remove_prefix(word.size());
    rest.remove_prefix(std::min(rest.find_first_not_of(' '), rest.size()));
    return word;
}

std::string_view next_item(std::string_view& rest, char separator) noexcept {
    const auto item = rest.substr(0, rest.find(separator));
    rest.remove_prefix(std::min(item.size() + 1, rest.size()));
    return item;
}

std::optional<Time> parse_time(std::string_view s) noexcept {
    namespace ch = std::chrono;
    int year, month, day, hour, minute, second, ms = 0;
    if (!digits(s, 4, year) || !skip(s, '-') || !digits(s, 2, month) || !skip(s, '-') || !digits(s, 2, day) ||
        !skip(s, 'T') || !digits(s, 2, hour) || !skip(s, ':') || !digits(s, 2, minute) || !skip(s, ':') ||
        !digits(s, 2, second))
        return std::nullopt;
    if (skip(s, '.')) {
        int scale = 100;
        for (; !s.empty() && is_digit(s.front()); s.remove_prefix(1), scale /= 10) ms += (s.front() - '0') * scale;
    }
    if (s != "Z") return std::nullopt;
    const ch::year_month_day date{ch::year{year}, ch::month(static_cast<unsigned>(month)),
                                  ch::day(static_cast<unsigned>(day))};
    // servers can say anything; what's far off is more than the system's clock functions take
    if (!date.ok() || year < 1970 || year > 2199 || hour > 23 || minute > 59 || second > 60) return std::nullopt;
    return ch::sys_days{date} + ch::hours{hour} + ch::minutes{minute} + ch::seconds{second} + ch::milliseconds{ms};
}

std::string format_time(Time t) {
    return std::format("{:%FT%T}Z", t);
}

Time parse_unix(std::string_view s) noexcept {
    long long n = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    // up to 2199, as above
    if (ec != std::errc{} || end != s.data() + s.size() || n < 0 || n > 7'258'118'399) return {};
    return Time{std::chrono::seconds{n}};
}

bool mask_matches(std::string_view mask, std::string_view text, irc::CaseMapping m) noexcept {
    // where to go on from when the text after the last * doesn't fit
    std::size_t i = 0, j = 0, star = mask.npos, from = 0;
    while (j < text.size()) {
        if (i < mask.size() && mask[i] == '*') {
            star = i++;
            from = j;
        } else if (i < mask.size() && (mask[i] == '?' || irc::fold(mask[i], m) == irc::fold(text[j], m))) {
            ++i, ++j;
        } else if (star != mask.npos) {
            i = star + 1;
            j = ++from;
        } else {
            return false;
        }
    }
    while (i < mask.size() && mask[i] == '*') ++i;
    return i == mask.size();
}

std::string plain_text(std::string_view s) { return strip_codes(s, true, true); }

std::string strip_codes(std::string_view s, bool colours, bool attributes) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto from = i;
        const auto take = [&](std::size_t most, auto ok) {
            std::size_t n = 0;
            while (n < most && i + 1 < s.size() && ok(s[i + 1])) ++i, ++n;
            return n;
        };
        switch (s[i]) {
            case '\x03':
                if (take(2, is_digit) && i + 2 < s.size() && s[i + 1] == ',' && is_digit(s[i + 2])) {
                    ++i;
                    take(2, is_digit);
                }
                break;
            case '\x04':
                if (take(6, is_hex) && i + 2 < s.size() && s[i + 1] == ',' && is_hex(s[i + 2])) {
                    ++i;
                    take(6, is_hex);
                }
                break;
            case '\x02': case '\x0f': case '\x11': case '\x16': case '\x1d': case '\x1e': case '\x1f':
                if (!attributes) out += s[i];
                continue;
            default:
                out += s[i];
                continue;
        }
        if (!colours) out += s.substr(from, i + 1 - from);
    }
    return out;
}

/// How many bytes the character at the front has; 0 if it isn't one.
static std::size_t character(std::string_view s) noexcept {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const unsigned c = byte(0);
    const std::size_t n = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
    if (n == 0 || n > s.size()) return 0;
    for (std::size_t i = 1; i < n; ++i)
        if ((byte(i) & 0xc0) != 0x80) return 0;
    // too long for what it is, half a pair, or past the last
    if (n > 2 && ((c == 0xe0 && byte(1) < 0xa0) || (c == 0xed && byte(1) >= 0xa0) || (c == 0xf0 && byte(1) < 0x90) || (c == 0xf4 && byte(1) >= 0x90))) return 0;
    return n;
}

std::string to_utf8(std::string_view s) {
    // what 0x80 to 0x9f are in Windows-1252
    static constexpr char16_t high[32] = {0x20ac, 0x81, 0x201a, 0x192, 0x201e, 0x2026, 0x2020, 0x2021, 0x2c6, 0x2030, 0x160, 0x2039, 0x152, 0x8d, 0x17d, 0x8f,
                                          0x90, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x2dc, 0x2122, 0x161, 0x203a, 0x153, 0x9d, 0x17e, 0x178};
    std::size_t good = 0;
    while (good < s.size()) {
        const auto n = character(s.substr(good));
        if (n == 0) break;
        good += n;
    }
    if (good == s.size()) return std::string{s};
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        if (const auto n = character(s.substr(i))) {
            out += s.substr(i, n);
            i += n;
            continue;
        }
        const auto byte = static_cast<unsigned char>(s[i++]);
        const unsigned c = byte < 0xa0 ? high[byte - 0x80] : byte;
        if (c >= 0x800) out += static_cast<char>(0xe0 | c >> 12), out += static_cast<char>(0x80 | (c >> 6 & 0x3f));
        else out += static_cast<char>(0xc0 | c >> 6);
        out += static_cast<char>(0x80 | (c & 0x3f));
    }
    return out;
}

std::vector<std::string_view> cut(std::string_view text, std::size_t limit) {
    std::vector<std::string_view> out;
    limit = std::max<std::size_t>(limit, 4);   // any character fits
    while (text.size() > limit) {
        std::size_t at = limit;
        while (at > limit - 4 && inside_character(text[at])) --at;
        if (at == 0 || inside_character(text[at])) at = limit;   // not UTF-8: anywhere will do
        if (const auto space = text.substr(0, at).rfind(' '); space != text.npos && space >= limit * 2 / 3)
            at = space + 1;
        out.push_back(text.substr(0, at));
        text.remove_prefix(at);
    }
    if (!text.empty() || out.empty()) out.push_back(text);
    return out;
}

bool has_word(std::string_view text, std::string_view word) noexcept {
    if (word.empty()) return false;
    constexpr auto ascii = irc::CaseMapping::ascii;
    for (std::size_t i = 0; i + word.size() <= text.size(); ++i) {
        if (i > 0 && in_word(text[i - 1]) && in_word(word.front())) continue;
        const auto end = i + word.size();
        if (end < text.size() && in_word(text[end]) && in_word(word.back())) continue;
        if (irc::same_name(text.substr(i, word.size()), word, ascii)) return true;
    }
    return false;
}

bool Rules::ignored(const irc::Source& who, Kind kind, irc::CaseMapping m) const {
    if (ignores.empty()) return false;
    std::string full;
    full.append(who.nick).append("!").append(who.user).append("@").append(who.host);
    bool yes = false;
    for (const auto& ignore : ignores) {
        if (!(ignore.kinds & kind) || !mask_matches(ignore.mask, full, m)) continue;
        if (ignore.except) return false;
        yes = true;
    }
    return yes;
}

bool Rules::mentions(std::string_view text, std::string_view our_nick, std::string_view from,
                     irc::CaseMapping m) const {
    const auto plain = plain_text(text);
    if (!has_word(plain, our_nick) &&
        std::ranges::none_of(words, [&](const auto& w) { return has_word(plain, w); }))
        return false;
    return std::ranges::none_of(not_from, [&](const auto& mask) { return mask_matches(mask, from, m); });
}

}  // namespace nx::client
