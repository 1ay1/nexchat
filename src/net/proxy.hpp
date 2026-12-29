// SPDX-License-Identifier: MIT
#pragma once
// nx::net — asking a proxy for a connection. Bytes in, bytes out; the socket
// is link.cpp's.

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace nx::net {

struct Proxy {
    enum class Kind : std::uint8_t { none, wingate, socks4, socks5, http } kind = Kind::none;
    std::string   host;
    std::uint16_t port = 0;
    std::string   user, password;   ///< SOCKS5 and HTTP; SOCKS4 has a user only
};

/// What the environment says to use for `host`: ALL_PROXY, HTTPS_PROXY, but
/// not for what's in NO_PROXY.
[[nodiscard]] Proxy system_proxy(std::string_view host);
/// "socks5://user:pass@host:1080"; `none` if it isn't that.
[[nodiscard]] Proxy parse_proxy(std::string_view url);

/// The proxy looks the host name up, so the name isn't asked for here.
class ProxyHandshake {
public:
    ProxyHandshake(Proxy proxy, std::string host, std::uint16_t port);

    /// What to send first, or why it can't be asked for.
    [[nodiscard]] std::expected<std::string, std::string> start();
    /// Take what the proxy sent; the answer is what to send back.
    [[nodiscard]] std::expected<std::string, std::string> feed(std::string_view bytes);
    [[nodiscard]] bool done() const noexcept { return state_ == State::done; }
    /// What came after the proxy's answer: the server's first bytes.
    [[nodiscard]] const std::string& rest() const noexcept { return in_; }

private:
    enum class State : std::uint8_t { method, login, reply, done };
    [[nodiscard]] std::string socks5_request() const;

    Proxy         proxy_;
    std::string   host_;
    std::uint16_t port_;
    State         state_ = State::reply;
    std::string   in_;
};

}  // namespace nx::net
