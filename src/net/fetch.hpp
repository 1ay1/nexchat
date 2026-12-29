// SPDX-License-Identifier: MIT
#pragma once
// nx::net::fetch — one page or picture from the web, for a link someone else
// wrote: only from public addresses, never more than was asked for, and not for
// ever. Blocks: call it from a task.

#include <chrono>
#include <cstddef>
#include <stop_token>
#include <string>
#include <string_view>

#include "proxy.hpp"
#include "socket.hpp"

namespace nx::net {

struct FetchOptions {
    Proxy                proxy;
    std::size_t          most = 8 * 1024 * 1024;   ///< more is an error
    std::chrono::seconds patience{8};              ///< for all of it
    int                  redirects = 3;
    bool                 local = false;            ///< this computer and the LAN are fine too
};
struct Fetched {
    int         status = 0;
    std::string type;                              ///< "image/png", in small letters
    std::string body;
};

[[nodiscard]] Result<Fetched> fetch(std::string url, const FetchOptions& options, const std::stop_token& stop = {});

/// http://host:port/path
struct Url {
    bool           tls = true;
    std::string    host;                           ///< an IPv6 address without its [ ]
    unsigned short port = 443;
    std::string    path = "/";
};
[[nodiscard]] Result<Url> parse_url(std::string_view s);
/// Not this computer, the LAN, or what's for something else.
[[nodiscard]] bool is_public(const Address& a);

}  // namespace nx::net
