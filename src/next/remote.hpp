// SPDX-License-Identifier: MIT
#pragma once
// nexchat for other programs, over D-Bus: io.github.nexchat.service, with the
// objects and methods HexChat's scripts know (org.hexchat.plugin at
// /org/hexchat/Remote). They're a plugin's functions (../plugin/api.cpp).

#include "options.hpp"
#include "session.hpp"

namespace nx::next::remote {

/// --existing: what `o` asks for, done by the nexchat that's running. How to
/// end then; nothing if there's none, and this one is to start.
[[nodiscard]] std::optional<int> hand_over(const Options& o);

/// The settings are read: from now on we're the one that's running.
void start();
/// True: it was for this.
bool heard(const dbus::Message& m);
/// The program ends: tell who has a hook.
void end();

}  // namespace nx::next::remote
