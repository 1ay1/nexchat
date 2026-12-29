// SPDX-License-Identifier: MIT
#pragma once
// nx::dbus — the session bus as a jaal subscription, for as long as the
// program subscribes to its key.
//
//   static Msg wrap(dbus::BusEvent e) { return FromBus{std::move(e)}; }
//
//   Sub::batch(dbus::bus_stream<wrap, Sub, Msg>("bus", address, bus), ...)

#include <jaal/jaal.hpp>

#include "bus.hpp"

/// Its queue is behind a mutex; every copy may be used from any thread.
template <> inline constexpr bool jaal::sendable_opt_in<nx::dbus::Bus> = true;

namespace nx::dbus {

template <auto wrap, class Sub, class Msg>
[[nodiscard]] Sub bus_stream(std::string key, std::string address, Bus bus) {
    return Sub::stream(std::move(key),
        [](jaal::Sink<Msg> out, std::stop_token stop, std::string where, Bus box) {
            run_bus(where, box, stop, [&](BusEvent e) { out.send(wrap(std::move(e))); });
        },
        std::move(address), std::move(bus));
}

}  // namespace nx::dbus
