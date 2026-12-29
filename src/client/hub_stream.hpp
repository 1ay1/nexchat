// SPDX-License-Identifier: MIT
#pragma once
// nx::client — a Hub's connections and its clock, as jaal subscriptions:
//
//   static Msg from_link(int number, net::LinkEvent e) { return FromLink{number, std::move(e)}; }
//
//   static Sub subscribe(const Model& m) { return client::hub_subs<from_link, Sub>(m.hub, Msg{Tick{}}); }
//   static Cmd update(Model& m, FromLink l) { m.hub.on_link(l.number, std::move(l.event), now()); … }
//   static Cmd update(Model& m, Tick) { m.hub.tick(now()); … }

#include "../net/stream.hpp"
#include "hub.hpp"

namespace nx::client {

template <auto wrap, class Sub, class Msg>
[[nodiscard]] Sub hub_subs(const Hub& hub, Msg tick) {
    std::vector<Sub> all;
    all.push_back(Sub::every(std::chrono::milliseconds{1000}, std::move(tick)));
    for (auto& link : hub.links())
        all.push_back(net::link_stream<wrap, Sub, Msg>("link:" + std::to_string(link.number),
                                                       static_cast<int>(link.number), std::move(link.options),
                                                       std::move(link.outbox)));
    return Sub::batch(std::move(all));
}

}  // namespace nx::client
