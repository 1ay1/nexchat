// SPDX-License-Identifier: MIT
#pragma once
// nx::dcc — the words of a CTCP DCC request. All of it comes from strangers.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace nx::dcc {

/// A file name to use here, whatever they called it: no folders, nothing that
/// can't be seen, not hidden, and not long. Never "".
[[nodiscard]] std::string safe_name(std::string_view offered);

/// "2130706433", "127.0.0.1" and "::1" as an address to connect to. Never a
/// name: looking one up would tell its owner about us.
[[nodiscard]] std::optional<std::string> read_address(std::string_view word);
/// The other way: IPv4 is one number, IPv6 is as it is.
[[nodiscard]] std::string write_address(const std::string& address);
/// On a network of its own: a home's, an office's, or this computer.
[[nodiscard]] bool is_private(const std::string& address);
/// Not nowhere (0.0.0.0) and not everyone (multicast).
[[nodiscard]] bool can_connect(const std::string& address);

struct Request {
    enum class Type : std::uint8_t { send, resume, accept, chat } type = Type::send;
    std::string   name;               ///< as they wrote it
    std::string   address;            ///< send, chat
    std::uint16_t port = 0;           ///< 0: passive, and there's a token
    std::uint64_t size = 0;           ///< send: how long. resume, accept: from where
    std::string   token;
};

/// What follows "DCC ". Nothing if it makes no sense.
[[nodiscard]] std::optional<Request> parse_request(std::string_view words);
/// The same back, with "DCC " before it.
[[nodiscard]] std::string write_request(const Request& r);

}  // namespace nx::dcc
