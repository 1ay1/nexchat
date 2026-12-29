// SPDX-License-Identifier: MIT
#pragma once
// nx::irc — one line of the protocol.
//
//   @time=...;msgid=abc :alice!~a@host PRIVMSG #nexchat :hello there
//
// parse() copies nothing: a Message is views into the line, good for as long
// as the line is. compose() is the only way to build a line to send, and it
// refuses what would break out of it (CR, LF, NUL, a space in the middle).

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace nx::irc {

/// `nick!user@host`, or a server's name (then it's all in `nick`).
struct Source {
    std::string_view nick, user, host;

    [[nodiscard]] static Source parse(std::string_view s) noexcept;
    [[nodiscard]] bool empty() const noexcept { return nick.empty(); }
    [[nodiscard]] bool is_server() const noexcept {
        return user.empty() && host.empty() && nick.contains('.');
    }
};

/// Message tags, still escaped: most lines have some and few are looked at.
class Tags {
public:
    Tags() = default;
    explicit Tags(std::string_view raw) noexcept : raw_(raw) {}

    [[nodiscard]] bool empty() const noexcept { return raw_.empty(); }
    [[nodiscard]] std::string_view raw() const noexcept { return raw_; }
    [[nodiscard]] bool has(std::string_view key) const noexcept { return find(key).has_value(); }
    /// The value, unescaped; "" for a tag without one, nothing for no tag.
    [[nodiscard]] std::optional<std::string> get(std::string_view key) const;

private:
    [[nodiscard]] std::optional<std::string_view> find(std::string_view key) const noexcept;
    std::string_view raw_;
};

[[nodiscard]] std::string unescape_tag(std::string_view v);
[[nodiscard]] std::string escape_tag(std::string_view v);

enum class ParseError : std::uint8_t { empty, no_command, bad_command };

struct Message {
    static constexpr std::size_t max_params = 15;   // RFC 2812 2.3

    Tags             tags;
    Source           source;
    std::string_view command;       ///< as sent; compare with is()
    int              numeric = 0;   ///< 1-999, or 0 for a named command

    [[nodiscard]] bool is(std::string_view name) const noexcept;
    [[nodiscard]] std::span<const std::string_view> params() const noexcept {
        return {params_.data(), count_};
    }
    /// "" past the end, so optional parameters need no check.
    [[nodiscard]] std::string_view param(std::size_t i) const noexcept {
        return i < count_ ? params_[i] : std::string_view{};
    }
    [[nodiscard]] std::string_view last() const noexcept {
        return count_ ? params_[count_ - 1] : std::string_view{};
    }

private:
    friend std::expected<Message, ParseError> parse(std::string_view) noexcept;
    std::array<std::string_view, max_params> params_{};
    std::size_t count_ = 0;
};

[[nodiscard]] std::expected<Message, ParseError> parse(std::string_view line) noexcept;

enum class ComposeError : std::uint8_t {
    bad_command,
    control_char,   ///< CR, LF or NUL: would start another line
    bad_middle,     ///< empty, has a space or starts with ':', and isn't the last
    too_many,
    too_long,       ///< over 510 bytes; the server would cut it
};
[[nodiscard]] std::string_view describe(ComposeError e) noexcept;

/// A line to send, without its CR LF.
[[nodiscard]] std::expected<std::string, ComposeError>
compose(std::string_view command, std::span<const std::string_view> params);
[[nodiscard]] inline std::expected<std::string, ComposeError>
compose(std::string_view command, std::initializer_list<std::string_view> params) {
    return compose(command, std::span{params.begin(), params.size()});
}

}  // namespace nx::irc
