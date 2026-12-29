// SPDX-License-Identifier: MIT
#pragma once
// nx::irc — what this server supports (005), and what follows from it: when
// two names are the same, what a channel is, which modes take an argument.
// Until the server says otherwise, RFC 1459 holds.

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "message.hpp"

namespace nx::irc {

enum class CaseMapping : std::uint8_t { ascii, rfc1459, rfc1459_strict };

[[nodiscard]] constexpr char fold(char c, CaseMapping m) noexcept {
    // the brackets are capitals too: []\ of {}|, and in rfc1459 ^ of ~
    const char last = m == CaseMapping::ascii ? 'Z' : m == CaseMapping::rfc1459 ? '^' : ']';
    return c >= 'A' && c <= last ? static_cast<char>(c + 32) : c;
}
[[nodiscard]] std::string fold(std::string_view s, CaseMapping m);
[[nodiscard]] bool same_name(std::string_view a, std::string_view b, CaseMapping m) noexcept;

struct ModeChange {
    bool             adding;
    char             mode;
    std::string_view arg;   ///< "" for none
    friend bool operator==(const ModeChange&, const ModeChange&) = default;
};

class ISupport {
public:
    ISupport();

    /// Take in one 005 line.
    void apply(const Message& m);

    [[nodiscard]] bool has(std::string_view key) const { return tokens_.contains(key); }
    [[nodiscard]] std::optional<std::string_view> get(std::string_view key) const;
    /// A number, or `fallback` when it's missing or isn't one.
    [[nodiscard]] int number(std::string_view key, int fallback) const;

    [[nodiscard]] CaseMapping casemapping() const noexcept { return casemapping_; }
    [[nodiscard]] bool same(std::string_view a, std::string_view b) const noexcept {
        return same_name(a, b, casemapping_);
    }
    [[nodiscard]] bool is_channel(std::string_view name) const noexcept {
        return !name.empty() && chantypes_.contains(name.front());
    }

    /// Member prefixes, highest first: modes "ov", symbols "@+".
    [[nodiscard]] std::string_view prefix_modes() const noexcept { return prefix_modes_; }
    [[nodiscard]] std::string_view prefix_symbols() const noexcept { return prefix_symbols_; }
    [[nodiscard]] bool takes_arg(char mode, bool adding) const noexcept;
    /// A list of masks (bans), not something the channel is.
    [[nodiscard]] bool is_list(char mode) const noexcept { return chanmodes_[0].contains(mode); }
    /// "+ov-k" and its arguments, one change per letter.
    [[nodiscard]] std::vector<ModeChange> parse_modes(std::string_view modes,
                                                      std::span<const std::string_view> args) const;

private:
    void derive();

    std::map<std::string, std::string, std::less<>> tokens_;
    CaseMapping casemapping_ = CaseMapping::rfc1459;
    std::string chantypes_, prefix_modes_, prefix_symbols_;
    std::array<std::string, 4> chanmodes_;   ///< CHANMODES=A,B,C,D
};

}  // namespace nx::irc
