// SPDX-License-Identifier: MIT
#pragma once
// The session bus, as both programs have it: one connection, a jaal
// subscription, and who waits for which answer.

#include <cstdlib>
#include <functional>
#include <map>
#include <string>
#include <string_view>

#include "../dbus/stream.hpp"

namespace nx::next::session {

/// NEXCHAT_SELFTEST=desktop is the one test that has a bus (tests/desktop-bus.sh).
inline bool desktop_test() {
    const char* t = std::getenv("NEXCHAT_SELFTEST");
    return t && std::string_view{t} == "desktop";
}

/// "" to do without it.
inline const std::string& address() {
    static const std::string a = (std::getenv("NEXCHAT_SELFTEST") || std::getenv("NEXCHAT_SHOT")) && !desktop_test() ? "" : dbus::session_address();
    return a;
}

inline const dbus::Bus& bus() {
    static const dbus::Bus b;
    return b;
}

using Answer = std::function<void(const dbus::Message&)>;
inline std::map<std::uint32_t, Answer>& waiting() {
    static std::map<std::uint32_t, Answer> w;
    return w;
}

/// `then` gets the reply or the error. False: there's nobody to ask.
inline bool ask(dbus::Message m, Answer then) {
    if (address().empty()) return false;
    const auto serial = bus().send(std::move(m));
    if (serial) waiting()[serial] = std::move(then);
    return serial != 0;
}
inline void tell(dbus::Message m) {
    if (!address().empty()) (void)bus().send(std::move(m));
}

/// True: it was the answer to something.
inline bool answered(const dbus::Message& m) {
    if (m.type != dbus::Message::Type::reply && m.type != dbus::Message::Type::error) return false;
    if (auto it = waiting().extract(m.reply_to)) it.mapped()(m);
    return true;
}

/// "name" has an owner now, or (`to` is empty) none any more.
inline std::string owner_rule(std::string_view name) {
    return "type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" + std::string{name} + "'";
}
inline bool owner_changed(const dbus::Message& m, std::string_view name) {
    return m.type == dbus::Message::Type::signal && m.sender == "org.freedesktop.DBus" && m.member == "NameOwnerChanged" && m.text(0) == name;
}

}  // namespace nx::next::session
