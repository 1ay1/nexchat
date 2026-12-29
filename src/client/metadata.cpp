// SPDX-License-Identifier: MIT
// What people and channels say about themselves (draft/metadata-2): a display
// name, pronouns, a status, a picture. Those we show are subscribed to; the
// rest is there for /metadata.
#include <algorithm>
#include <array>
#include <utility>

#include "network.hpp"

namespace nx::client {
namespace {

using namespace std::chrono_literals;

constexpr std::array<std::string_view, 5> shown{"display-name", "avatar", "pronouns", "status", "homepage"};
constexpr std::size_t most_targets = 20'000;   // what a server can make us keep
constexpr std::size_t most_keys = 32;
constexpr std::size_t most_waiting = 64;

std::string text(std::string_view s) { return std::string{s}; }

}  // namespace

std::string_view Network::about(std::string_view name, std::string_view what) const {
    const auto who = about_.find(key(name));
    if (who == about_.end()) return {};
    const auto it = who->second.find(what);
    return it == who->second.end() ? std::string_view{} : std::string_view{it->second};
}

/// Once the server's features are known, before joining: what comes with the
/// joins would be missed otherwise.
void Network::metadata_begin() {
    if (!ready_ || metadata_begun_ || !has("draft/metadata-2")) return;
    metadata_begun_ = true;
    send(net::Lane::books, "METADATA", {"*", "SUB", shown[0], shown[1], shown[2], shown[3], shown[4]});
    if (login_->value("draft/metadata-2").contains("max-keys=0")) return;   // it keeps none of ours
    for (const auto& [name, value] : {std::pair{"display-name", &settings_.display_name}, std::pair{"avatar", &settings_.avatar}})
        if (!value->empty()) send(net::Lane::books, "METADATA", {"*", "SET", name, *value});
}

void Network::learn(std::string_view target, std::string_view what, std::string_view value) {
    if (target == "*") target = nick_;
    if (target.empty() || what.empty() || about(target, what) == value) return;
    const auto name = key(target);
    if (value.empty()) {
        const auto it = about_.find(name);   // about() found it
        it->second.erase(it->second.find(what));
        if (it->second.empty()) about_.erase(it);
    } else {
        if (about_.size() >= most_targets && !about_.contains(name)) return;
        auto& known = about_[name];
        if (known.size() >= most_keys && !known.contains(what)) return;
        known.insert_or_assign(text(what), text(value));
    }
    const happened::AboutChanged news{text(target), text(what), text(value)};
    for (const auto id : shared_with(target)) emit(id, news);
}

/// Where /metadata was typed, for a server that doesn't label its answers.
std::optional<BufferId> Network::metadata_asker(std::string_view target) {
    if (ctx_.answer_to) return ctx_.label.starts_with("nxj") ? std::nullopt : ctx_.answer_to;
    const auto name = key(target);
    const auto it = std::ranges::find(metadata_asked_, name, &std::pair<std::string, BufferId>::first);
    if (it == metadata_asked_.end()) return {};
    const auto where = it->second;
    metadata_asked_.erase(it);
    return where;
}

void Network::ask_metadata(BufferId where, std::string_view target, std::string_view verb, std::string_view what,
                           std::string_view value) {
    if (!has("draft/metadata-2") || metadata_off_)
        return tell(where, "This server doesn't keep display names, avatars and the like.");
    if (!(settings_.answers_here && has("labeled-response") && has("batch"))) {
        metadata_asked_.emplace_back(key(target == "*" ? std::string_view{nick_} : target), where);
        if (metadata_asked_.size() > most_waiting) metadata_asked_.pop_front();
    }
    if (what.empty()) ask(where, "METADATA", {target, verb});
    else if (value.empty()) ask(where, "METADATA", {target, verb, what});
    else ask(where, "METADATA", {target, verb, what, value});
}

/// METADATA target key visibility :value
void Network::on_metadata(const Message& m) { learn(m.param(0), m.param(1), m.param(3)); }

/// 760-774
void Network::on_metadata_numeric(const Message& m) {
    const auto target = m.param(1), what = m.param(2);
    switch (m.numeric) {
        case 760: learn(target, what, m.param(4)); return server_says(m, false);   // in a WHOIS
        case 761: case 766:
            learn(target, what, m.numeric == 761 ? m.param(4) : std::string_view{});
            if (const auto ref = m.tags.get("batch"))
                if (const auto it = batches_.find(*ref); it != batches_.end()) ++it->second.count;
            if (const auto where = metadata_asker(target)) server_says(m, false, where);   // else our own, on connecting
            return;
        case 774: {   // too much to send now: ask again
            const auto wait = std::clamp<long long>(parse_unix(m.param(2)).time_since_epoch() / 1s, 1, 600);
            if (metadata_later_.size() < most_waiting || metadata_later_.contains(target))
                metadata_later_.insert_or_assign(text(target), now_ + (m.param(2).empty() ? 10s : std::chrono::seconds{wait}));
            return;
        }
        default:   // 770-772: subscriptions
            if (ctx_.answer_to) server_says(m, false);
    }
}

/// What someone who comes later has set. In a rush only the first few are asked
/// about: it's not worth what else waits to be sent.
void Network::metadata_joined(std::string_view nick) {
    if (!metadata_begun_ || metadata_off_) return;
    while (!metadata_joins_.empty() && now_ - metadata_joins_.front() > 10s) metadata_joins_.pop_front();
    if (metadata_joins_.size() >= 4) return;
    metadata_joins_.push_back(now_);
    send(net::Lane::books, "METADATA", {nick, "SYNC"});
}

void Network::metadata_tick() {
    std::erase_if(metadata_later_, [&](const auto& entry) {
        if (now_ < entry.second) return false;
        send(net::Lane::books, "METADATA", {entry.first, "SYNC"});
        return true;
    });
}

/// A bouncer can offer this for a network that has no such thing.
void Network::metadata_unknown() {
    metadata_off_ = true;
    metadata_later_.clear();
    auto asked = std::exchange(metadata_asked_, {});
    if (ctx_.answer_to) asked.emplace_back(std::string{}, *ctx_.answer_to);
    for (const auto& [target, where] : asked) tell(where, "This server doesn't keep display names, avatars and the like.");
}

/// FAIL METADATA: false if nobody but us asked for it.
bool Network::metadata_refused(const Message& m) {
    std::optional<BufferId> where = ctx_.answer_to;
    for (std::size_t i = 2; !where && i + 1 < m.params().size(); ++i) where = metadata_asker(m.param(i));
    if (!where && !metadata_asked_.empty() && m.param(1) != "KEY_INVALID") {   // it doesn't name whom it's about
        where = metadata_asked_.front().second;
        metadata_asked_.pop_front();
    }
    if (where || m.param(1) == "VALUE_INVALID") {
        server_says(m, true, where);
        return true;
    }
    return false;
}

}  // namespace nx::client
