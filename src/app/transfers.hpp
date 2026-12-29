// SPDX-License-Identifier: MIT
#pragma once
// nx::app — Core's file transfers and direct chats: ../dcc joined to the hub,
// the settings and what's typed. core.cpp only calls these.

#include <string_view>
#include <vector>

#include "core.hpp"

namespace nx::app {

/// The settings, as they are now.
void transfer_options(Core::Model& m);
/// A connection said something: where the server is.
void transfers_link(Core::Model& m, client::NetId net, const net::LinkEvent& event);
/// Requests that came, and direct chats whose tab was closed.
void transfers_see(Core::Model& m, const std::vector<client::Hub::NetEvent>& events);
/// /dcc, /send and what's said in a direct chat. False: it's none of those.
[[nodiscard]] bool transfers_typed(Core::Model& m, client::Tab tab, std::string_view name, std::string_view args);
void transfer_do(Core::Model& m, const Core::Transfer& t);
void transfer_wire(Core::Model& m, Core::FromWire w);
/// What came of all that: into `events`, to the servers, and the rest for the UI.
[[nodiscard]] std::vector<Core::Out> transfers_done(Core::Model& m, std::vector<client::Hub::NetEvent>& events);
/// Their connections.
[[nodiscard]] Core::Sub transfers_subs(const Core::Model& m);

}  // namespace nx::app
