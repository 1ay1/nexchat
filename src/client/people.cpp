// SPDX-License-Identifier: MIT
// Who is where: buffers, channel members, and what the server says about them.
#include <algorithm>
#include <format>
#include <utility>

#include "network.hpp"

namespace nx::client {
namespace {

constexpr std::size_t who_limit = 500;               // ask about everyone in channels up to this size
constexpr std::string_view who_token = "152";

std::string text(std::string_view s) { return std::string{s}; }

}  // namespace

// ── buffers ─────────────────────────────────────────────────────────────

Buffer* Network::find(std::string_view name) {
    return const_cast<Buffer*>(std::as_const(*this).buffer(name));
}

Buffer& Network::open(std::string_view name, bool to_front) {
    if (auto* b = find(name)) {
        if (to_front) {
            front_ = b->id;
            emit(b->id, happened::BufferOpened{true});
        }
        return *b;
    }
    const auto id = BufferId{next_id_++};
    auto& b = buffers_[id];
    b.id = id;
    b.name = name;
    b.kind = support_.is_channel(name) ? Buffer::Kind::channel : Buffer::Kind::query;
    by_name_[key(name)] = id;
    b.newest = b.kept = kept(name);
    if (to_front) front_ = id;   // the UI says so too, but only after the lines that came with it
    emit(id, happened::BufferOpened{to_front});
    return b;
}

void Network::remove(BufferId id) {
    const auto it = buffers_.find(id);
    if (it == buffers_.end() || id == BufferId::server) return;
    leave_all(it->second);
    emit(id, happened::BufferClosed{});
    forget_name(it->second);
    buffers_.erase(it);
    if (focus_ == id) focus_.reset();
    if (typing_in_ == id) typing_in_.reset();
}

void Network::forget_name(const Buffer& b) {
    const auto it = by_name_.find(key(b.name));
    if (it == by_name_.end() || it->second != b.id) return;
    // another that became the same name (refold) has it to itself now
    const auto other = std::ranges::find_if(buffers_, [&](const auto& entry) {
        return entry.first != b.id && entry.first != BufferId::server && key(entry.second.name) == it->first;
    });
    if (other == buffers_.end()) by_name_.erase(it);
    else it->second = other->first;
}

void Network::rename(Buffer& b, std::string_view name) {
    forget_name(b);
    b.name = name;
    by_name_[key(name)] = b.id;
}

/// The server compares names differently from what we thought.
void Network::refold(irc::CaseMapping from) {
    by_name_.clear();
    for (const auto& [id, b] : buffers_)
        if (id != BufferId::server) by_name_.try_emplace(key(b.name), id);   // two are one now: the older goes on
    ByName<Person> people;
    ByName<std::string> moved;
    for (auto& [old, person] : people_) {
        moved[irc::fold(person.nick, from)] = key(person.nick);
        person.channels = 0;
        auto name = key(person.nick);
        people.emplace(std::move(name), std::move(person));
    }
    people_ = std::move(people);
    for (auto& [id, b] : buffers_) {
        ByName<std::string> members;
        for (auto& [old, modes] : b.members)
            if (const auto it = moved.find(old); it != moved.end() && members.emplace(it->second, std::move(modes)).second)
                ++people_.at(it->second).channels;
        b.members = std::move(members);
    }
    about_.clear();   // before anyone has said anything
}

// ── people ──────────────────────────────────────────────────────────────

Person* Network::find_person(std::string_view nick) {
    return const_cast<Person*>(std::as_const(*this).person(nick));
}

Person& Network::enter(Buffer& channel, std::string_view nick, std::string_view modes) {
    auto name = key(nick);
    auto& person = people_[name];
    person.nick = nick;
    const auto [it, added] = channel.members.try_emplace(std::move(name), modes);
    if (added) ++person.channels;
    else it->second = modes;
    return person;
}

void Network::leave(Buffer& channel, std::string_view nick) {
    const auto name = key(nick);
    if (!channel.members.erase(name)) return;
    if (const auto it = people_.find(name); it != people_.end() && --it->second.channels <= 0) forget_person(it);
}

void Network::leave_all(Buffer& channel) {
    for (const auto& [name, modes] : channel.members)
        if (const auto it = people_.find(name); it != people_.end() && --it->second.channels <= 0) forget_person(it);
    if (channel.kind == Buffer::Kind::channel) about_.erase(key(channel.name));
    channel.members.clear();
    channel.names_known = false;
}

void Network::update_person(const irc::Source& who) {
    if (who.host.empty()) return;
    if (auto* p = find_person(who.nick)) {
        p->user = who.user;
        p->host = who.host;
    }
}

/// The channels they're in, and our chat with them.
std::vector<BufferId> Network::shared_with(std::string_view nick) const {
    std::vector<BufferId> out;
    const auto name = key(nick);
    for (const auto& [id, b] : buffers_)
        if (b.members.contains(name) || (b.kind == Buffer::Kind::query && key(b.name) == name)) out.push_back(id);
    return out;
}

// ── coming and going ────────────────────────────────────────────────────

void Network::on_join(const Message& m) {
    const auto& who = m.source;
    const auto channel = m.param(0);
    if (channel.empty() || who.empty()) return;
    const bool extended = m.params().size() >= 3;
    const std::string account = extended && m.param(1) != "*" ? std::string{m.param(1)} : m.tags.get("account").value_or("");
    const bool me = is_me(who.nick);

    if (me) {
        leaving_.erase(key(channel));
        auto& b = open(channel, joins_typed_.erase(key(channel)) > 0);
        leave_all(b);
        if (auto typed = keys_typed_.extract(key(channel))) b.key = std::move(typed.mapped());
        b.name = channel;   // spelled as the server does
        b.joined = b.wanted = true;
        b.modes.clear();
        b.topic.clear();
        b.topic_by.clear();
    }
    auto* b = find(channel);
    if (!b) return;
    auto& person = enter(*b, who.nick, "");
    person.user = who.user;
    person.host = who.host;
    if (extended || !account.empty()) person.account = account;
    if (extended) person.realname = m.param(2);

    if (ctx_.split) ctx_.split->nicks[b->id].emplace_back(who.nick);
    else emit(b->id, happened::Joined{text(who.nick), text(who.user), text(who.host), text(account),
                                      text(extended ? m.param(2) : ""), me});
    if (!me && !ctx_.split) metadata_joined(who.nick);
    if (!me) return;
    b->asked_modes = b->asked_made = true;
    send(net::Lane::books, "MODE", {channel}, {}, b->id);
    fetch_history(*b);
}

Time Network::kept(std::string_view name) const {
    if (!newest_line_) return {};
    const auto newest = newest_line_(support_.get("NETWORK").value_or(""), name);
    // lines from when we weren't on are no news: no later than we were. Those
    // since we came are: its tab was closed, and is back
    return last_seen_ == Time{} || newest >= opened_at_ ? newest : std::min(newest, last_seen_);
}

void Network::fetch_history(Buffer& b, Time since) {
    if (settings_.history <= 0) return;
    if (has_playback()) {
        ask_playback(b.name, since);
        return;
    }
    if (!has_history()) return;
    int count = settings_.history;
    const int most = support_.number("CHATHISTORY", 0);
    if (most > 0) count = std::min(count, most);
    if (since == Time{}) {
        latest_[key(b.name)] = now_;
        send(net::Lane::show, "CHATHISTORY", {"LATEST", b.name, "*", std::to_string(count)}, {}, b.id);
        return;
    }
    if (most > 0) count = std::min(most, 1000);   // all of it is wanted: in as few pages as they give
    catching_[key(b.name)] = {.page = count, .from = since, .asked = now_};
    send(net::Lane::show, "CHATHISTORY", {"AFTER", b.name, "timestamp=" + format_time(since), std::to_string(count)}, {}, b.id);
}

bool Network::next_page(const Batch& b) {
    constexpr int enough = 20'000;   // no tab keeps more, and a server mustn't keep us at it for ever
    const auto it = catching_.find(key(b.params.front()));
    if (it == catching_.end()) return false;
    auto& c = it->second;
    c.lines += b.lines;
    c.said += b.said;
    if (c.page == 0 || b.end || b.lines < c.page || c.lines >= enough) return false;
    const auto types = support_.get("MSGREFTYPES");
    std::string after;
    if (!b.last_id.empty() && (!types || types->contains("msgid"))) {
        after = "msgid=" + b.last_id;
    } else if (b.last > c.from) {
        // more may have been said at that very time (some keep whole seconds): that again
        after = "timestamp=" + format_time(b.last - std::chrono::milliseconds{1});
        c.again = true;
        c.edge = b.edge;
    } else if (std::exchange(c.again, false)) {
        after = "timestamp=" + format_time(b.last);   // a page of nothing else
    } else {
        return false;
    }
    c.from = std::max(c.from, b.last);
    c.asked = now_;
    send(net::Lane::show, "CHATHISTORY", {"AFTER", b.params.front(), after, std::to_string(c.page)}, {}, b.where);
    return true;
}

bool Network::catching_up(BufferId where) const {
    const auto* b = buffer(where);
    if (!b) return false;
    const auto name = key(b->name);
    const auto c = catching_.find(name);
    const auto l = latest_.find(name);
    return (c != catching_.end() && still(c->second.asked)) || (l != latest_.end() && still(l->second));
}

Time Network::last_seen() const noexcept {
    if (!online()) return last_seen_;
    auto t = last_heard_;
    if (targets_asked_ && still(*targets_asked_)) t = std::min(t, last_seen_);
    for (const auto& [name, asked] : latest_)
        if (still(asked)) t = std::min(t, last_seen_);
    for (const auto& [name, c] : catching_)
        if (still(c.asked)) t = std::min(t, c.from);
    return t;
}

void Network::on_part(const Message& m) {
    const auto nick = m.source.nick;
    const bool me = is_me(nick);
    if (me && leaving_.erase(key(m.param(0)))) return;
    auto* b = find(m.param(0));
    if (!b) return;
    emit(b->id, happened::Parted{text(nick), text(m.param(1)), me});
    if (me) {
        leave_all(*b);
        b->joined = b->wanted = false;
    } else {
        leave(*b, nick);
    }
}

void Network::on_quit(const Message& m) {
    const auto nick = m.source.nick;
    if (is_me(nick)) return;   // the connection goes too, and says so
    for (const auto id : shared_with(nick)) {
        auto& b = buffers_.at(id);
        if (ctx_.split) ctx_.split->nicks[id].emplace_back(nick);
        else emit(id, happened::Quit{text(nick), text(m.param(0))});
        leave(b, nick);
    }
    if (is_lost(nick)) regain_signal(true);
}

void Network::on_kick(const Message& m) {
    auto* b = find(m.param(0));
    if (!b) return;
    const auto nick = m.param(1);
    const bool me = is_me(nick);
    emit(b->id, happened::Kicked{text(nick), text(m.source.nick), text(m.param(2)), me});
    if (!me) return leave(*b, nick);
    leave_all(*b);
    b->joined = b->wanted = false;
    if (!settings_.rejoin_kicked) return;
    if (b->key.empty()) send(net::Lane::chore, "JOIN", {b->name}, {}, b->id);
    else send(net::Lane::chore, "JOIN", {b->name, b->key}, {}, b->id);
}

void Network::on_nick(const Message& m) {
    const auto from = m.source.nick, to = m.param(0);
    if (from.empty() || to.empty()) return;
    const bool me = is_me(from);
    const auto where = shared_with(from);
    const auto old = key(from), now = key(to);

    if (old != now) {
        // whoever had that name is gone, and we weren't told
        if (find_person(to))
            for (auto& [id, b] : buffers_) leave(b, to);
        if (auto node = people_.extract(old)) {
            node.key() = now;
            people_.insert(std::move(node));
        }
        about_.erase(now);
        if (auto node = about_.extract(old)) {
            node.key() = now;
            about_.insert(std::move(node));
        }
        for (auto& [id, b] : buffers_)
            if (auto node = b.members.extract(old)) {
                node.key() = now;
                b.members.insert(std::move(node));
            }
    }
    if (auto* p = find_person(to)) p->nick = to;
    if (me) nick_ = to;

    const happened::NickChanged what{text(from), text(to), me};
    if (me) emit(BufferId::server, what);
    for (const auto id : where) emit(id, what);
    // the chat with them goes on, unless there's one under the new name
    if (auto* query = find(from); query && query->kind == Buffer::Kind::query && !me && (old == now || !find(to))) {
        rename(*query, to);
        emit(query->id, happened::Renamed{text(from), {}});
    }
    if (me) regain_stop();
    else if (old != now && is_lost(from)) regain_signal(true);
}

// ── channels ────────────────────────────────────────────────────────────

void Network::on_mode(const Message& m) {
    const auto target = m.param(0);
    if (m.params().size() < 2) return;
    std::string all;
    for (const auto p : m.params().subspan(1)) all.append(all.empty() ? "" : " ").append(p);

    auto* b = support_.is_channel(target) ? find(target) : nullptr;
    emit(b ? b->id : BufferId::server, happened::ModeChanged{text(m.source.nick), text(target), std::move(all)});
    if (!b) {
        // NickServ knows us now: no need to wait any longer
        if (join_at_ && is_me(target) && m.param(1).starts_with('+') && m.param(1).contains('r')) join_wanted();
        return;
    }
    const auto order = support_.prefix_modes();
    for (const auto& change : support_.parse_modes(m.param(1), m.params().subspan(2))) {
        if (order.contains(change.mode)) {
            const auto it = b->members.find(key(change.arg));
            if (it == b->members.end()) continue;
            auto& modes = it->second;
            std::erase(modes, change.mode);
            if (change.adding)
                modes.insert(std::ranges::find_if(modes, [&](char c) { return order.find(c) > order.find(change.mode); }),
                             change.mode);
        } else if (!support_.is_list(change.mode)) {
            if (change.adding) b->modes[change.mode] = change.arg;
            else b->modes.erase(change.mode);
            if (change.mode == 'k') b->key = change.adding ? text(change.arg) : std::string{};
        }
    }
}

void Network::on_topic(const Message& m) {
    auto* b = find(m.param(0));
    if (!b) return;
    b->topic = m.param(1);
    b->topic_by = m.source.nick;
    b->topic_at = ctx_.when;
    emit(b->id, happened::TopicChanged{b->topic_by, b->topic});
}

void Network::on_invite(const Message& m) {
    const auto nick = m.param(0), channel = m.param(1);
    const bool me = is_me(nick);
    if (me && rules_->ignored(m.source, Rules::invite, support_.casemapping())) return;
    const auto* b = me ? nullptr : find(channel);
    emit(b ? b->id : BufferId::server, happened::Invited{text(m.source.nick), text(nick), text(channel)});
}

void Network::on_rename(const Message& m) {
    const auto from = m.param(0), to = m.param(1);
    auto* b = find(from);
    if (!b || to.empty() || (find(to) && find(to) != b)) return;
    rename(*b, to);
    emit(b->id, happened::Renamed{text(from), text(m.source.nick), text(m.param(2))});
}

// ── what's known about someone ──────────────────────────────────────────

void Network::on_away(const Message& m) {
    const auto nick = m.source.nick;
    const bool away = !m.param(0).empty();
    if (auto* p = find_person(nick)) p->away = away;
    for (const auto id : shared_with(nick)) emit(id, happened::AwayChanged{text(nick), text(m.param(0)), away});
}

void Network::on_account(const Message& m) {
    const auto nick = m.source.nick;
    const auto account = m.param(0) == "*" ? std::string_view{} : m.param(0);
    if (auto* p = find_person(nick)) p->account = account;
    if (is_me(nick)) account_ = account;
    for (const auto id : shared_with(nick)) emit(id, happened::AccountChanged{text(nick), text(account)});
}

void Network::on_chghost(const Message& m) {
    const auto nick = m.source.nick;
    if (auto* p = find_person(nick)) {
        p->user = m.param(0);
        p->host = m.param(1);
    }
    for (const auto id : shared_with(nick)) emit(id, happened::HostChanged{text(nick), text(m.param(0)), text(m.param(1))});
}

void Network::on_setname(const Message& m) {
    const auto nick = m.source.nick;
    if (auto* p = find_person(nick)) p->realname = m.param(0);
    for (const auto id : shared_with(nick)) emit(id, happened::RealnameChanged{text(nick), text(m.param(0))});
}

/// 353 and 366, after a join or because someone asked.
void Network::on_names(const Message& m) {
    const bool end = m.numeric == 366;
    auto* b = find(m.param(end ? 1 : 2));
    const bool again = b && b->joined && b->names_known;   // someone typed /names
    if (!b || !b->joined || again) server_says(m, false);
    if (!b || !b->joined || (again && end)) return;

    if (!end) {
        const auto before = b->members.size();
        for (auto rest = m.param(3); !rest.empty();) {
            auto name = next_word(rest);
            std::string modes;
            for (std::size_t at; !name.empty() && (at = support_.prefix_symbols().find(name.front())) != name.npos;
                 name.remove_prefix(1))
                modes += support_.prefix_modes()[at];
            const auto who = irc::Source::parse(name);
            if (who.empty()) continue;
            auto& person = enter(*b, who.nick, modes);
            if (!who.host.empty()) {
                person.user = who.user;
                person.host = who.host;
            }
        }
        if (again && b->members.size() != before) emit(b->id, happened::MembersKnown{});
        return;
    }
    b->names_known = true;
    emit(b->id, happened::MembersKnown{});
    if (b->members.size() > who_limit) return;
    quiet_who_.insert(key(b->name));
    if (support_.has("WHOX")) send(net::Lane::books, "WHO", {b->name, "%tcuhnfar," + text(who_token)}, {}, b->id);
    else send(net::Lane::books, "WHO", {b->name}, {}, b->id);
}

/// 352, 354 and 315.
void Network::on_who(const Message& m) {
    const bool whox = m.numeric == 354;
    if (whox && m.param(1) != who_token) return server_says(m, false);
    const auto channel = m.param(whox ? 2 : 1);
    const bool ours = quiet_who_.contains(key(channel)) && !ctx_.answer_to;

    if (m.numeric == 315) {
        if (!ours) return server_says(m, false);
        quiet_who_.erase(key(channel));
        if (const auto* b = find(channel)) emit(b->id, happened::MembersKnown{});
        return;
    }
    const auto nick = m.param(5), flags = m.param(6);
    if (auto* p = find_person(nick)) {
        const bool was_away = p->away, was_bot = p->bot;
        p->user = m.param(whox ? 3 : 2);
        p->host = m.param(whox ? 4 : 3);
        p->away = flags.starts_with('G');
        const auto bot = support_.get("BOT").value_or("");
        p->bot = !bot.empty() && flags.contains(bot.front());
        if (!ours && (p->away != was_away || p->bot != was_bot))   // of ours, once at the end
            for (const auto id : shared_with(nick))
                if (buffers_.at(id).kind == Buffer::Kind::channel) emit(id, happened::MembersKnown{});
        if (whox) {
            p->account = m.param(7) == "0" ? std::string_view{} : m.param(7);
            p->realname = m.param(8);
        } else {
            auto rest = m.param(7);   // "hops realname"
            (void)next_item(rest, ' ');
            p->realname = rest;
        }
    }
    if (!ours) server_says(m, false);
}

}  // namespace nx::client
