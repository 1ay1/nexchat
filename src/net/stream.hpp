// SPDX-License-Identifier: MIT
#pragma once
// nx::net — a connection as a jaal subscription. It's up for as long as the
// program subscribes to its key; a new key is a new connection.
//
//   static Msg wrap(int id, net::LinkEvent e) { return FromLink{id, std::move(e)}; }
//
//   Sub::batch(net::link_stream<wrap, Sub, Msg>("link:1:4", 1, options, outbox), ...)

#include <jaal/jaal.hpp>

#include <string>
#include <utility>

#include "link.hpp"

/// Its queue is behind a mutex; every copy may be used from any thread.
template <> inline constexpr bool jaal::sendable_opt_in<nx::net::Outbox> = true;
/// It only counts, in an atomic.
template <> inline constexpr bool jaal::sendable_opt_in<nx::net::Unread> = true;

namespace nx::net {

template <auto wrap, class Sub, class Msg>
[[nodiscard]] Sub link_stream(std::string key, int id, LinkOptions options, Outbox outbox) {
    return Sub::stream(std::move(key),
        [](jaal::Sink<Msg> out, std::stop_token stop, int which, LinkOptions o, Outbox box) {
            run_link(o, box, stop, [&](LinkEvent e) { out.send(wrap(which, std::move(e))); });
        },
        id, std::move(options), std::move(outbox));
}

}  // namespace nx::net
