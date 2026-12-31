// SPDX-License-Identifier: MIT
#include "hub.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <random>

namespace nx::client {
namespace {

using namespace std::chrono_literals;

constexpr auto longest_wait = std::chrono::seconds{5min};
constexpr int  deepest = 3;

std::string nonce() {
    static constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::random_device random;
    std::uniform_int_distribution<std::size_t> pick{0, letters.size() - 1};
    std::string out(24, 'a');
    for (char& c : out) c = letters[pick(random)];
    return out;
}

std::optional<std::uint16_t> port_of(std::string_view s) {
    std::uint16_t port = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), port);
    if (ec != std::errc{} || end != s.data() + s.size() || port == 0) return std::nullopt;
    return port;
}

std::string host_key(std::string_view host) {
    if (host.ends_with('.')) host.remove_suffix(1);
    return irc::fold(host, irc::CaseMapping::ascii);
}

}  // namespace

// ── STS ─────────────────────────────────────────────────────────────────

void StsBook::set(std::string_view host, std::uint16_t port, std::chrono::seconds lasts, Time now) {
    // a promise for longer than a year is renewed long before it's over
    lasts = std::min<std::chrono::seconds>(lasts, std::chrono::years{1});
    if (lasts <= 0s) rules_.erase(host_key(host));
    else rules_.insert_or_assign(host_key(host), Rule{port, now + lasts});
}

const StsBook::Rule* StsBook::find(std::string_view host, Time now) const {
    const auto it = rules_.find(host_key(host));
    return it != rules_.end() && it->second.until > now ? &it->second : nullptr;
}

// ── networks ────────────────────────────────────────────────────────────

NetId Hub::add(Plan plan) {
    const auto id = NetId{++last_id_};
    Network network{plan.settings, rules_};
    entries_.emplace(id, Entry{.plan = std::move(plan), .network = std::move(network), .options = {}, .outbox = {},
                               .why = {}});
    return id;
}

void Hub::remove(NetId id) {
    if (const auto it = entries_.find(id); it != entries_.end()) {
        it->second.outbox.close();
        entries_.erase(it);
    }
    if (focus_ && focus_->net == id) focus_.reset();
}

void Hub::plan(NetId id, Plan plan) {
    const auto it = entries_.find(id);
    if (it == entries_.end()) return;
    it->second.network.settings(plan.settings);
    if (it->second.plan.servers != plan.servers) it->second.server = 0;
    it->second.plan = std::move(plan);
    if (it->second.network.online()) pace(it->second);
}

/// A line every two seconds is what the strictest take; modern ones take more.
/// Bouncers have the history themselves and don't count: only what they pass on
/// waits. Ergo doesn't count the first 16 requests for it.
void Hub::pace(Entry& e) {
    if (!e.plan.paced) return e.outbox.pace({});
    net::Pace p = e.network.has("message-tags") ? net::Pace{1s, 8} : net::Pace{2s, 5};
    if (e.network.has("soju.im/bouncer-networks") || e.network.bouncer().kind == Bouncer::Kind::znc) p.free = net::Pace::all;
    else if (e.network.has("draft/persistence")) p.free = 16;
    e.outbox.pace(p);
}

void Hub::rules(std::shared_ptr<const Rules> r) {
    if (!r) return;
    rules_ = std::move(r);
    for (auto& [id, e] : entries_) e.network.rules(rules_);
}

void Hub::rules(NetId id, std::shared_ptr<const Rules> r) {
    if (const auto it = entries_.find(id); r && it != entries_.end()) it->second.network.rules(std::move(r));
}

void Hub::remember(NetId id, Time last_seen, std::function<Time(std::string_view, std::string_view)> newest_line) {
    const auto it = entries_.find(id);
    if (it == entries_.end()) return;
    it->second.network.last_seen(last_seen);
    it->second.network.newest_line(std::move(newest_line));
}

std::vector<NetId> Hub::networks() const {
    std::vector<NetId> out;
    for (const auto& [id, e] : entries_) out.push_back(id);
    return out;
}

const Network* Hub::network(NetId id) const {
    const auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : &it->second.network;
}

const Plan* Hub::plan(NetId id) const {
    const auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : &it->second.plan;
}

Hub::Phase Hub::phase(NetId id) const {
    const auto it = entries_.find(id);
    return it == entries_.end() ? Phase::off : it->second.phase;
}

// ── connections ─────────────────────────────────────────────────────────

void Hub::connect(NetId id, Time now) {
    const auto it = entries_.find(id);
    if (it == entries_.end()) return;
    auto& e = it->second;
    e.failures = 0;
    e.leaving = false;
    if (e.phase == Phase::off || e.phase == Phase::waiting) return dial(id, e, now);
    e.again = true;   // when this one is closed
    if (e.phase != Phase::closing) e.outbox.close("QUIT");
    e.phase = Phase::closing;
}

void Hub::dial(NetId id, Entry& e, Time now) {
    e.again = e.leaving = false;
    e.why.clear();
    if (e.plan.servers.empty()) {
        e.phase = Phase::off;
        return emit(id, now, happened::Told{e.plan.name + " has no server to connect to."});
    }
    if (e.plan.login_held || e.plan.proxy_held) {
        e.phase = Phase::off;
        return held_.push_back(id);
    }
    e.server %= e.plan.servers.size();
    const auto& server = e.plan.servers[e.server];

    auto& o = e.options = {};
    o.host = server.host;
    o.port = server.port;
    o.tls = server.tls;
    o.tls_options = e.plan.tls;
    o.bind_host = e.plan.bind_host;
    o.proxy = e.plan.proxy;
    o.ident = e.plan.settings.login.user;
    e.encoding = Encoding::named(e.plan.encoding).value_or(Encoding{});
    if (const auto* rule = sts_.find(server.host, now)) {
        // it's what the promise is for: no plain text, and no made-up certificate
        if (!o.tls) o.port = rule->port;
        o.tls = true;
        o.tls_options.accept_invalid = false;
    }
    e.outbox = net::Outbox{};
    e.number = ++last_number_;
    e.phase = Phase::connecting;
    emit(id, now, happened::Connecting{o.host, {}, o.port});
}

void Hub::disconnect(NetId id, std::string_view why, Time now) {
    const auto it = entries_.find(id);
    if (it == entries_.end()) return;
    auto& e = it->second;
    const auto was = e.phase;
    e.leaving = true;
    e.again = false;
    if (was == Phase::waiting) {
        e.phase = Phase::off;
        emit(id, now, happened::Disconnected{{}, 0s});
    } else if (was == Phase::connecting || was == Phase::open) {
        e.phase = Phase::closing;
        const auto line = why.empty() ? irc::compose("QUIT", {}) : irc::compose("QUIT", {why});
        e.outbox.close(was == Phase::open ? line.value_or("QUIT") : std::string{});
    }
}

void Hub::quit(std::string_view why, Time now) {
    for (const auto id : networks()) {
        const auto& usual = entries_.at(id).plan.settings.quit_message;
        disconnect(id, why.empty() ? std::string_view{usual} : why, now);
    }
}

std::vector<Hub::Link> Hub::links() const {
    std::vector<Link> out;
    for (const auto& [id, e] : entries_)
        if (e.phase == Phase::connecting || e.phase == Phase::open || e.phase == Phase::closing)
            out.push_back({e.number, e.options, e.outbox});
    return out;
}

std::optional<NetId> Hub::net_of(std::uint32_t number) const {
    const auto it = std::ranges::find_if(entries_, [&](const auto& entry) { return entry.second.number == number; });
    return it == entries_.end() ? std::nullopt : std::optional{it->first};
}

void Hub::join_later(NetId id, std::string_view channel) {
    const auto it = entries_.find(id);
    if (it != entries_.end()) it->second.network.want(channel);
}

std::string Hub::decode(std::uint32_t number, std::string_view line) const {
    for (const auto& [id, e] : entries_)
        if (e.number == number) return e.encoding.decode(line);
    return to_utf8(line);
}

void Hub::on_link(std::uint32_t number, net::LinkEvent event, Time now) {
    const auto it = std::ranges::find_if(entries_, [&](const auto& entry) { return entry.second.number == number; });
    if (it == entries_.end()) return;   // of one that's gone
    const auto id = it->first;
    auto& e = it->second;

    if (auto* gone = std::get_if<net::Closed>(&event)) return closed(id, e, std::move(gone->why), now);
    if (e.phase == Phase::closing && !std::holds_alternative<net::Lines>(event)) return;

    if (auto* trying = std::get_if<net::Connecting>(&event)) {
        emit(id, now, happened::Connecting{e.options.host, std::move(trying->address), e.options.port});
    } else if (auto* opened = std::get_if<net::Opened>(&event)) {
        e.phase = Phase::open;
        happened::Connected news{std::move(opened->address), {}, {}};
        if (opened->tls) {
            news.tls = opened->tls->version + ", " + opened->tls->cipher;
            news.problem = opened->tls->problem;
        }
        const auto& to = news.address;
        const bool local = to.starts_with("127.") || to == "::1";
        const Connection c{opened->tls.has_value(), opened->tls && opened->tls->problem.empty(), nonce(), local};
        emit(id, now, std::move(news));
        run(id, e, e.network.opened(c, now), now);
    } else if (auto* lines = std::get_if<net::Lines>(&event)) {
        for (const auto& line : lines->lines) {
            if (e.phase == Phase::closing && !e.leaving) break;   // "come back over TLS": what follows could be anyone's
            run(id, e, e.network.line(line, now), now);
        }
    }
}

void Hub::closed(NetId id, Entry& e, std::string why, Time now) {
    const bool was_online = e.network.online();
    run(id, e, e.network.closed(now), now);
    if (why.empty()) why = e.why;   // it was us
    if (e.again) {
        emit(id, now, happened::Disconnected{std::move(why), 0s});
        return dial(id, e, now);
    }
    if (e.leaving || !e.plan.reconnect) {
        e.phase = Phase::off;
        return emit(id, now, happened::Disconnected{e.leaving ? std::string{} : std::move(why), 0s});
    }
    // the same one first, if it worked; else the next
    if (was_online) e.failures = 0;
    else ++e.server;
    const auto wait = std::min(longest_wait, std::max(1s, e.plan.retry) * (1 << std::min(e.failures, 6)));
    ++e.failures;
    e.phase = Phase::waiting;
    e.retry_at = now + wait;
    emit(id, now, happened::Disconnected{std::move(why), wait});
}

void Hub::tick(Time now) {
    for (auto& [id, e] : entries_) {
        if (e.phase == Phase::waiting) {
            // the clock went back: don't wait for it to catch up
            if (now >= e.retry_at || e.retry_at - now > longest_wait) dial(id, e, now);
        } else if (e.phase == Phase::open) {
            run(id, e, e.network.tick(now), now);
        }
    }
}

void Hub::network_back(Time now) {
    for (auto& [id, e] : entries_) {
        if (e.phase == Phase::waiting) {
            e.failures = 0;
            dial(id, e, now);
        } else if (e.phase == Phase::open) {
            run(id, e, e.network.probe(now), now);
        }
    }
}

/// What a network wants done.
void Hub::run(NetId id, Entry& e, Step step, Time now) {
    if (step.forget_queue) e.outbox.clear();
    for (auto& o : step.send) e.outbox.send(o.lane, e.encoding.encode(o.line), o.focused);
    for (auto& event : step.events) {
        if (const auto* news = std::get_if<happened::LoginNews>(&event.what)) login_news(e, news->what, now);
        events_.push_back({id, std::move(event)});
    }
    if (step.hang_up) {
        if (step.hang_up->why.empty() && !e.again) {   // /quit
            e.leaving = true;
            if (e.phase == Phase::waiting) {
                e.phase = Phase::off;
                emit(id, now, happened::Disconnected{{}, 0s});
            }
        }
        if (e.phase == Phase::connecting || e.phase == Phase::open) {
            e.why = std::move(step.hang_up->why);
            e.outbox.close(e.phase == Phase::open ? std::move(step.hang_up->last) : std::string{});
            e.phase = Phase::closing;
        }
    }
    // these may add or change networks: `e` is no good after them
    const auto unhandled = std::move(step.unhandled);
    for (const auto& command : unhandled) {
        const Tab tab{id, focus_ && focus_->net == id ? focus_->buffer : BufferId::server};
        if (!typed(typing_in_.value_or(tab), command, now))
            typed_.push_back({typing_in_.value_or(tab), command.name, command.args});
    }
}

void Hub::login_news(Entry& e, const irc::LoginEvent& news, Time now) {
    const auto& host = e.options.host;
    if (const auto* up = std::get_if<irc::event::StsUpgrade>(&news)) {
        // the promise itself is only good once heard over TLS
        e.options.port = up->port;
        sts_.set(host, up->port, 60s, now);
        e.again = true;
    } else if (const auto* policy = std::get_if<irc::event::StsPolicy>(&news)) {
        sts_.set(host, e.options.port, std::chrono::seconds{std::min<std::uint64_t>(policy->seconds, 1u << 30)}, now);
    } else if (std::holds_alternative<irc::event::Welcome>(news)) {
        e.failures = 0;
        pace(e);   // from here on: servers don't count the login
    }
}

// ── what's typed ────────────────────────────────────────────────────────

void Hub::input(Tab tab, std::string_view typed, Time now) {
    const auto before = std::exchange(typing_in_, tab);
    with(tab.net, now, [&](Network& n) { return n.input(tab.buffer, typed, now); });
    typing_in_ = before;
}

void Hub::focus(std::optional<Tab> tab, Time now) {
    if (focus_ && (!tab || tab->net != focus_->net))
        with(focus_->net, now, [&](Network& n) { return n.focus(std::nullopt, now); });
    focus_ = tab;
    if (tab) with(tab->net, now, [&](Network& n) { return n.focus(tab->buffer, now); });
}

/// The commands about connections, and about many tabs at once.
bool Hub::typed(Tab tab, const Unhandled& command, Time now) {
    const auto& name = command.name;
    const std::string_view args = command.args;

    if (name == "charset") {
        const auto it = entries_.find(tab.net);
        if (it == entries_.end()) return true;
        auto& e = it->second;
        if (!args.empty()) {
            if (const auto encoding = Encoding::named(args)) e.encoding = *encoding, e.plan.encoding = encoding->name();
            else return emit(tab.net, now, happened::Told{"This system doesn't know the encoding " + std::string{args}}), true;
        }
        emit(tab.net, now, happened::Told{"The text encoding here is " + e.encoding.name()});
        events_.back().event.where = tab.buffer;
    } else if (name == "discon") {
        disconnect(tab.net, {}, now);
    } else if (name == "reconnect" && args.empty()) {
        connect(tab.net, now);
    } else if (name == "reconnect" && irc::same_name(args, "ALL", irc::CaseMapping::ascii)) {
        for (const auto id : networks())
            if (const auto p = phase(id); p == Phase::open || p == Phase::waiting) connect(id, now);
    } else if (name == "gate") {
        auto rest = args;
        const std::string host{next_word(rest)};
        if (host.empty()) return emit(tab.net, now, happened::Told{"Usage: /gate <host> [<port>]"}), true;
        return typed(tab, {"server", "-insecure " + host + " " + (rest.empty() ? "23" : std::string{next_word(rest)})}, now);
    } else if (name == "server" || name == "newserver" || name == "reconnect" || name == "servchan") {
        auto rest = args;
        std::string channel;
        if (name == "servchan") {   // <host> <port> <channel>
            const auto last = rest.rfind(' ');
            channel = last == rest.npos ? "" : rest.substr(last + 1);
            rest = rest.substr(0, std::min(last, rest.size()));
        }
        const bool only_open = rest.starts_with("-noconnect");
        if (only_open) (void)next_word(rest);
        const auto to = parse_server(rest);
        if (!to || (name == "servchan" && channel.empty())) {
            emit(tab.net, now, happened::Told{"Usage: /" + name + " [-insecure|-ssl|-ssl-noverify] <host> " +
                                              (name == "servchan" ? "<port> <channel>" : "[<port>] [<password>]")});
            events_.back().event.where = tab.buffer;
            return true;
        }
        // a name from the Network List: that one, as it's set up
        for (const auto& [id, e] : entries_)
            if (irc::same_name(e.plan.name, to->server.host, irc::CaseMapping::ascii)) {
                if (!only_open) connect(id, now);
                return true;
            }
        auto plan = entries_.at(tab.net).plan;
        plan.name = to->server.host;
        plan.servers = {to->server};
        plan.tls = {.accept_invalid = to->accept_invalid, .client_cert = {}, .ca_file = plan.tls.ca_file};
        // this network's login and channels are nobody else's business
        auto& login = plan.settings.login;
        login.server_password = to->password;
        login.sasl = irc::LoginConfig::Sasl::off;
        login.sasl_required = false;
        login.account.clear();
        login.password.clear();
        plan.settings.identify.clear();
        plan.settings.q_account.clear();
        plan.settings.q_password.clear();
        plan.settings.channels.clear();
        plan.settings.commands.clear();
        plan.login_held = false;
        if (!channel.empty()) plan.settings.channels.push_back({channel, {}});
        const auto id = add(std::move(plan));
        if (!only_open) connect(id, now);
    } else if (name == "recv") {
        with(tab.net, now, [&](Network& n) { return n.line(args, now); });
    } else if (name == "allchan" || name == "allchanl" || name == "allserv") {
        if (args.empty() || depth_ >= deepest) return true;
        std::vector<Tab> tabs;
        for (const auto& [id, e] : entries_) {
            if (!e.network.online() || (name == "allchanl" && id != tab.net)) continue;
            if (name == "allserv") tabs.push_back({id, BufferId::server});
            else
                for (const auto& [buffer, b] : e.network.buffers())
                    if (b.joined) tabs.push_back({id, buffer});
        }
        ++depth_;
        for (const auto& t : tabs) input(t, "/" + command.args, now);
        --depth_;
    } else if (name == "doat") {   // <#channel,list,/network> <command>
        auto rest = args;
        auto where = next_word(rest);
        if (rest.empty() || depth_ >= deepest) {
            emit(tab.net, now, happened::Told{"Usage: /doat <channel,list,/network> <command>"});
            events_.back().event.where = tab.buffer;
            return true;
        }
        std::vector<Tab> tabs;
        while (!where.empty()) {
            auto item = next_item(where, ',');
            const auto channel = next_item(item, '/');   // what's left is the network
            for (const auto& [id, e] : entries_) {
                if (item.empty() ? id != tab.net : !irc::same_name(e.plan.name, item, irc::CaseMapping::ascii)) continue;
                if (channel.empty()) tabs.push_back({id, BufferId::server});
                for (const auto& [buffer, b] : e.network.buffers())
                    if (!channel.empty() && buffer != BufferId::server && e.network.support().same(b.name, channel)) tabs.push_back({id, buffer});
            }
        }
        const std::string line = "/" + std::string{rest};
        ++depth_;
        for (const auto& t : tabs) input(t, line, now);
        --depth_;
    } else if (name == "close" && args == "-m") {
        for (const auto id : networks()) {
            std::vector<BufferId> chats;
            for (const auto& [buffer, b] : network(id)->buffers())
                if (b.kind == Buffer::Kind::query) chats.push_back(buffer);
            for (const auto buffer : chats) close({id, buffer}, now);
        }
    } else {
        return false;
    }
    return true;
}

std::optional<ServerArgs> parse_server(std::string_view args) {
    ServerArgs out;
    bool plain = false;
    for (;;) {
        auto rest = args;
        const auto word = next_word(rest);
        if (word == "-insecure") plain = true;
        else if (word == "-ssl") plain = false;
        else if (word == "-ssl-noverify") plain = false, out.accept_invalid = true;
        else break;
        args = rest;
    }
    auto host = next_word(args);
    std::string_view port;
    // host:port, [2001:db8::1]:port, and a bare IPv6 address
    if (host.starts_with('[')) {
        const auto end = host.find(']');
        if (end == host.npos) return std::nullopt;
        port = host.substr(end + 1);
        if (port.starts_with(':')) port.remove_prefix(1);
        else if (!port.empty()) return std::nullopt;
        host = host.substr(1, end - 1);
    } else if (std::ranges::count(host, ':') == 1) {
        port = host.substr(host.find(':') + 1);
        host = host.substr(0, host.find(':'));
    }
    if (host.empty() || host.starts_with('-')) return std::nullopt;
    if (port.empty()) {
        auto rest = args;
        const auto word = next_word(rest);
        if (port_of(word.starts_with('+') ? word.substr(1) : word)) {
            port = word;
            args = rest;
        }
    }
    if (port.starts_with('+')) {   // HexChat's way to say TLS
        plain = false;
        port.remove_prefix(1);
    }
    out.server = {std::string{host}, static_cast<std::uint16_t>(plain ? 6667 : 6697), !plain};
    if (!port.empty()) {
        const auto number = port_of(port);
        if (!number) return std::nullopt;
        out.server.port = *number;
    }
    out.password = next_word(args);
    return out;
}

}  // namespace nx::client
