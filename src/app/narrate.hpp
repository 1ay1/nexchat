// SPDX-License-Identifier: MIT
#pragma once
// What to print when something happens on a network, the same in every UI: an
// event in, lines out. Nothing is remembered here, and nothing drawn.

#include <cstdint>
#include <string>
#include <vector>

#include "../client/network.hpp"
#include "prefs.hpp"

namespace nx::app {

struct Line {
    enum Kind : unsigned { happening = 0, message = 1, own = 2, action = 4, notice = 8, mention = 16 };   ///< bits
    enum class Weight : std::uint8_t { none, data, message, mention };                       ///< how loud its tab gets

    int                      event;             ///< a text event
    std::vector<std::string> args;
    unsigned                 kind = happening;
    Weight                   weight = Weight::data;
};

/// `network`: its state now, `name`: what it's called. Nothing for events
/// that only change what's drawn elsewhere (the member list, the topic bar).
[[nodiscard]] std::vector<Line> narrate(const client::Network& network, std::string_view name,
                                        const client::Event& e, const Prefs& prefs);

/// The colour a nick has everywhere: 19 to 29.
[[nodiscard]] int nick_colour(std::string_view nick) noexcept;
/// "Mon Dec 28 14:05:09 2026", here.
[[nodiscard]] std::string date(client::Time t);

}  // namespace nx::app
