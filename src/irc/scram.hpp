// SPDX-License-Identifier: MIT
#pragma once
// nx::irc — SCRAM (RFC 5802, RFC 7677): log in without sending the password,
// and make the server prove it knows it too.
//
// The password is used as typed: no SASLprep, so one with characters that
// have several Unicode forms has to be typed the way it was registered.

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace nx::irc {

[[nodiscard]] std::string base64(std::string_view bytes);
/// Nothing for what isn't base64.
[[nodiscard]] std::expected<std::string, std::string_view> unbase64(std::string_view text);

/// QuakeNet's Q asks for proof of the password: what goes after
/// "CHALLENGEAUTH <account> " (HMAC-SHA-256, in hex).
[[nodiscard]] std::string challenge_answer(std::string_view account, std::string_view password, std::string_view challenge);

enum class ScramHash : std::uint8_t { sha1, sha256, sha512 };

class Scram {
public:
    /// PBKDF2 runs in the caller's thread, for as long as the server asks.
    static constexpr int max_iterations = 600'000;

    /// `nonce`: random, printable, without a comma; a new one for every login.
    Scram(ScramHash hash, std::string_view user, std::string password, std::string nonce);

    [[nodiscard]] std::string first() const { return "n,," + first_bare_; }
    /// The answer to the server's challenge, or why there is none.
    [[nodiscard]] std::expected<std::string, std::string_view> answer(std::string_view challenge);
    /// Check the server's last message. Only then is it who it says it is.
    [[nodiscard]] bool verify(std::string_view final);
    [[nodiscard]] bool verified() const noexcept { return verified_; }

private:
    ScramHash hash_;
    std::string password_, nonce_, first_bare_, server_signature_;
    bool verified_ = false;
};

}  // namespace nx::irc
