// SPDX-License-Identifier: MIT
#pragma once
// nx::client — small jobs on text: times as IRCv3 writes them, masks, cutting
// long messages, and who a message mentions.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../irc/isupport.hpp"
#include "state.hpp"

namespace nx::client {

/// The next word of `rest`, and `rest` after it and its spaces.
[[nodiscard]] std::string_view next_word(std::string_view& rest) noexcept;
/// The item before `separator`, and `rest` after it.
[[nodiscard]] std::string_view next_item(std::string_view& rest, char separator) noexcept;

/// 2026-01-31T12:30:59.123Z
[[nodiscard]] std::optional<Time> parse_time(std::string_view s) noexcept;
[[nodiscard]] std::string format_time(Time t);
/// Now, for the program to pass on: nothing in here asks for it.
[[nodiscard]] inline Time wall_clock() { return std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now()); }
/// Seconds since 1970, as numerics have them; the epoch if it isn't a number.
[[nodiscard]] Time parse_unix(std::string_view s) noexcept;

/// `*` any text, `?` any one character; names compare as the server does.
[[nodiscard]] bool mask_matches(std::string_view mask, std::string_view text, irc::CaseMapping m) noexcept;

/// Colours, bold and the like taken out.
[[nodiscard]] std::string plain_text(std::string_view s);
[[nodiscard]] std::string strip_codes(std::string_view s, bool colours, bool attributes);
/// The same text; bytes that aren't UTF-8 are taken for Windows-1252.
[[nodiscard]] std::string to_utf8(std::string_view s);

/// `text` in pieces of at most `limit` bytes, cut at a space if there's one
/// in the last third and never inside a character. Joined, it's the same text.
[[nodiscard]] std::vector<std::string_view> cut(std::string_view text, std::size_t limit);

/// `word` stands in `text` by itself ("bob: hi", not "bobby").
[[nodiscard]] bool has_word(std::string_view text, std::string_view word) noexcept;

/// What to keep away and what to point out, on every network.
struct Rules {
    enum Kind : std::uint8_t { priv = 1, notice = 2, channel = 4, ctcp = 8, invite = 16, dcc = 128 };
    struct Ignore {
        std::string  mask;          ///< nick!user@host
        std::uint8_t kinds = 0;
        bool         except = false;   ///< never ignore these, whatever else matches
    };
    std::vector<Ignore>      ignores;
    std::vector<std::string> words;       ///< mentions, besides our nick
    std::vector<std::string> not_from;    ///< nick masks whose messages never mention us
    std::vector<std::string> friends;     ///< say when they come and go
    std::vector<std::string> answered;    ///< CTCPs the program answers itself

    [[nodiscard]] bool ignored(const irc::Source& who, Kind kind, irc::CaseMapping m) const;
    [[nodiscard]] bool mentions(std::string_view text, std::string_view our_nick,
                                std::string_view from, irc::CaseMapping m) const;
};

}  // namespace nx::client
