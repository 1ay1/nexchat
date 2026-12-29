// SPDX-License-Identifier: MIT
// Our first choice of nick was in use when we connected: take it once it's
// free. A QUIT or NICK of whoever has it tells, and MONITOR or ISON.
#include <algorithm>

#include "network.hpp"

namespace nx::client {
namespace {
using namespace std::chrono_literals;
constexpr auto first_wait = 60s;   // after a try; twice as long after each
constexpr int  most_tries = 6;     // in one connection
}  // namespace

void Network::regain_begin() {
    lost_ = {};
    // a bouncer's nick is the bouncer's to change
    if (!login_ || !login_->first_nick_taken() || bouncer_.is_bouncer() || settings_.login.nicks.empty()) return;
    auto wanted = settings_.login.nicks.front();
    if (const auto longest = support_.number("NICKLEN", 0); longest > 0) wanted = wanted.substr(0, static_cast<std::size_t>(longest));
    if (!is_me(wanted)) lost_.nick = std::move(wanted);
}

void Network::regain_signal(bool free) {
    lost_.free = free;
    regain();
}

void Network::regain() {
    if (lost_.nick.empty() || !lost_.free || lost_.asked || !ready_ || now_ < lost_.next || lost_.tries >= most_tries) return;
    lost_.free = false;
    lost_.asked = true;
    lost_.next = now_ + first_wait * (1 << lost_.tries++);
    send(net::Lane::chore, "NICK", {lost_.nick});
}

/// We have it, or another was chosen since.
void Network::regain_stop() {
    if (lost_.monitored && !is_friend(lost_.nick)) send(net::Lane::books, "MONITOR", {"-", lost_.nick});
    lost_ = {};
}

/// The answer to regain()'s NICK, not to one that was typed.
bool Network::regain_refused(const Message& m) {
    if (!lost_.asked || ctx_.answer_to) return false;
    const bool about_us = m.numeric == 438 || m.numeric == 447;   // too soon; not while in some channel
    if (!about_us && !is_lost(m.param(1))) return false;
    lost_.asked = false;
    lost_.free = m.numeric != 433 && m.numeric != 436;            // held for a while: later, then
    return true;
}

}  // namespace nx::client
