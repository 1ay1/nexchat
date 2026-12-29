// SPDX-License-Identifier: MIT
#pragma once
// nx::dcc — a transfer as a jaal subscription, as ../net/stream.hpp has a
// connection: up for as long as the program subscribes to its key.

#include <jaal/jaal.hpp>

#include <string>
#include <utility>

#include "../net/stream.hpp"
#include "wire.hpp"

/// Both are behind a mutex; every copy may be used from any thread.
template <> inline constexpr bool jaal::sendable_opt_in<nx::dcc::Control> = true;
template <> inline constexpr bool jaal::sendable_opt_in<nx::dcc::Throttle> = true;

namespace nx::dcc {

template <auto wrap, class Sub, class Msg>
[[nodiscard]] Sub wire_stream(std::string key, int id, WireOptions options, Control control) {
    return Sub::stream(std::move(key),
        [](jaal::Sink<Msg> out, std::stop_token stop, int which, WireOptions o, Control c) {
            run_wire(o, c, stop, [&](WireEvent e) { out.send(wrap(which, std::move(e))); });
        },
        id, std::move(options), std::move(control));
}

}  // namespace nx::dcc
