// SPDX-License-Identifier: MIT
#pragma once
// nx::client::Hub — every network at once, and their connections: which server
// to try, when to try again, TLS where a host insists on it (STS).
//
// It still does nothing by itself. A program keeps links() up (hub_stream.hpp
// does it with jaal), gives what they say to on_link(), calls tick() every
// second, and takes the events out:
//
//   const auto id = hub.add(plan);
//   hub.connect(id, now);
//   hub.input({id, BufferId::server}, "/join #nexchat", now);
//   for (auto& [net, event] : hub.take_events()) show(net, event);

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../net/link.hpp"
#include "encoding.hpp"
#include "network.hpp"

namespace nx::client {

struct Server {
    std::string   host;
    std::uint16_t port = 6697;
    bool          tls = true;
    bool          operator==(const Server&) const = default;
};

/// A network as the Network List has it.
struct Plan {
    std::string          name;
    Settings             settings;
    std::vector<Server>  servers;               ///< tried in this order
    net::TlsOptions      tls;
    net::Proxy           proxy;
    std::string          bind_host;
    std::string          encoding;              ///< "" for UTF-8
    bool                 paced = true;          ///< lines leave no faster than servers like
    bool                 reconnect = true;
    std::chrono::seconds retry{10};             ///< and longer each time it fails
    /// A password of it isn't known yet, the network's or the proxy's: it isn't
    /// dialled without, but goes to take_held().
    bool                 login_held = false, proxy_held = false;
};

/// Hosts that said "only over TLS", and until when.
class StsBook {
public:
    struct Rule {
        std::uint16_t port;
        Time          until;
    };
    void set(std::string_view host, std::uint16_t port, std::chrono::seconds lasts, Time now);
    [[nodiscard]] const Rule* find(std::string_view host, Time now) const;
    /// To be kept in a file, and given back with set().
    [[nodiscard]] const ByName<Rule>& rules() const noexcept { return rules_; }

private:
    ByName<Rule> rules_;
};

enum class NetId : std::uint32_t {};

struct Tab {
    NetId    net{};
    BufferId buffer = BufferId::server;
    auto     operator<=>(const Tab&) const = default;
};

class Hub {
public:
    enum class Phase : std::uint8_t { off, connecting, open, closing, waiting };

    /// A connection that should be up. `number` is new for each.
    struct Link {
        std::uint32_t    number;
        net::LinkOptions options;
        net::Outbox      outbox;
    };
    struct NetEvent {
        NetId net;
        Event event;
    };
    /// Typed, and neither the network's nor ours: for the program and its plugins.
    struct Typed {
        Tab         tab;
        std::string name, args;
    };

    NetId add(Plan plan);
    void  remove(NetId id);                         ///< hung up without a goodbye if it's still on
    void  plan(NetId id, Plan plan);                ///< counts from the next connection
    void  rules(std::shared_ptr<const Rules> r);    ///< on all of them, and those to come
    void  rules(NetId id, std::shared_ptr<const Rules> r);

    void connect(NetId id, Time now);               ///< now, whatever it's doing
    void disconnect(NetId id, std::string_view why, Time now);
    /// Everything off, with a goodbye; done when links() is empty.
    void quit(std::string_view why, Time now);

    [[nodiscard]] std::vector<Link> links() const;
    void on_link(std::uint32_t number, net::LinkEvent event, Time now);
    /// "#channel key", once it's connected.
    void join_later(NetId id, std::string_view channel);
    /// A line as it came, or went, in UTF-8.
    [[nodiscard]] std::string decode(std::uint32_t number, std::string_view line) const;
    /// Whose connection that is; nothing if it's gone.
    [[nodiscard]] std::optional<NetId> net_of(std::uint32_t number) const;
    void tick(Time now);
    /// The machine woke up, or is on another network: dial what waits, and see if the rest is still there.
    void network_back(Time now);
    void back(NetId id, Time now) { with(id, now, [&](Network& n) { return n.back(now); }); }

    void input(Tab tab, std::string_view typed, Time now);
    void focus(std::optional<Tab> tab, Time now);
    void typing(Tab tab, bool text, Time now) { with(tab.net, now, [&](Network& n) { return n.typing(tab.buffer, text, now); }); }
    void older(Tab tab, Time oldest, Time now) { with(tab.net, now, [&](Network& n) { return n.older(tab.buffer, oldest, now); }); }
    void close(Tab tab, Time now) { with(tab.net, now, [&](Network& n) { return n.close(tab.buffer, now); }); }
    void request(NetId id, std::string_view nick, std::string_view words, Time now) {
        with(id, now, [&](Network& n) { return n.request(nick, words, now); });
    }
    void direct(NetId id, std::string_view nick, std::string_view text, bool own, bool to_front, Time now) {
        with(id, now, [&](Network& n) { return n.direct(nick, text, own, to_front, now); });
    }
    void reply(Tab tab, std::string_view msgid, std::string_view text, Time now) {
        with(tab.net, now, [&](Network& n) { return n.reply(tab.buffer, msgid, text, now); });
    }
    void react(Tab tab, std::string_view msgid, std::string_view emoji, bool add, Time now) {
        with(tab.net, now, [&](Network& n) { return n.react(tab.buffer, msgid, emoji, add, now); });
    }

    [[nodiscard]] std::vector<NetEvent> take_events() { return std::exchange(events_, {}); }
    [[nodiscard]] std::vector<Typed>    take_typed() { return std::exchange(typed_, {}); }
    /// Asked to connect, and they can't yet: connect() them when their plan says so.
    [[nodiscard]] std::vector<NetId>    take_held() { return std::exchange(held_, {}); }

    [[nodiscard]] std::vector<NetId> networks() const;
    [[nodiscard]] const Network* network(NetId id) const;
    [[nodiscard]] const Plan* plan(NetId id) const;
    [[nodiscard]] Phase phase(NetId id) const;
    [[nodiscard]] StsBook& sts() noexcept { return sts_; }
    /// What's known from before: Network::last_seen and newest_line.
    void remember(NetId id, Time last_seen, std::function<Time(std::string_view, std::string_view)> newest_line);

private:
    struct Entry {
        Plan             plan;
        Network          network;
        Phase            phase = Phase::off;
        std::uint32_t    number = 0;            ///< of the connection
        net::LinkOptions options;
        net::Outbox      outbox;
        Encoding         encoding;
        std::size_t      server = 0;            ///< the one in use
        int              failures = 0;          ///< since it last worked
        bool             again = false;         ///< once closed, connect at once
        bool             leaving = false;       ///< we were asked to go
        std::string      why;                   ///< we hung up because of this
        Time             retry_at{};
    };

    template <class F> void with(NetId id, Time now, F&& ask) {
        if (const auto it = entries_.find(id); it != entries_.end()) run(id, it->second, ask(it->second.network), now);
    }
    void run(NetId id, Entry& e, Step step, Time now);
    void dial(NetId id, Entry& e, Time now);
    void closed(NetId id, Entry& e, std::string why, Time now);
    void emit(NetId id, Time now, What what) {
        events_.push_back({id, {BufferId::server, now, false, {}, std::move(what)}});
    }
    void login_news(Entry& e, const irc::LoginEvent& news, Time now);
    [[nodiscard]] bool typed(Tab tab, const Unhandled& command, Time now);

    static void pace(Entry& e);

    std::map<NetId, Entry>       entries_;
    std::shared_ptr<const Rules> rules_ = std::make_shared<const Rules>();
    StsBook                      sts_;
    std::uint32_t                last_id_ = 0, last_number_ = 0;
    std::optional<Tab>           focus_;
    std::optional<Tab>           typing_in_;     ///< while input() runs
    int                          depth_ = 0;     ///< of /allchan in /allserv in…
    std::vector<NetEvent>        events_;
    std::vector<Typed>           typed_;
    std::vector<NetId>           held_;
};

/// `/server [-insecure|-ssl|-ssl-noverify] <host>[:port] [[+]port]`. What's
/// left over is the password.
struct ServerArgs {
    Server      server;
    bool        accept_invalid = false;
    std::string password;
};
[[nodiscard]] std::optional<ServerArgs> parse_server(std::string_view args);

}  // namespace nx::client
