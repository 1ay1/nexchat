// SPDX-License-Identifier: MIT
#pragma once
// What the desktop tells the window comes here as its messages (window.hpp),
// on its thread: over D-Bus on Linux, through the inbox elsewhere.

#if defined(__APPLE__) || defined(_WIN32)
#include "inbox.hpp"
#else
#include "session.hpp"
#endif
#ifdef _WIN32
#include "options.hpp"
#endif

namespace nx::next::desktop {

#if defined(__APPLE__) || defined(_WIN32)
struct Event {};        ///< there's something in the inbox
#else
using Event = dbus::BusEvent;
/// tray-linux.cpp's. True: it was for the icon or its menu.
bool tray_heard(const dbus::Message& m);
#endif

/// Light or dark before there's a window: it isn't first drawn in the other.
void look();
void heard(const Event& e);
#ifdef _WIN32
/// The settings are read: commands from other starts can be taken.
void start();
/// To the nexchat that's running, and the exit code; nothing if there's none.
std::optional<int> hand_over(const Options& o);
#endif

}  // namespace nx::next::desktop
