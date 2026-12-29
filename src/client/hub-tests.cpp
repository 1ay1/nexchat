// SPDX-License-Identifier: MIT
// nx::client::Hub: with links played by hand, then as a jaal program with real
// ones, against a server in this process.
#include "hub_stream.hpp"

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include <jaal/host/headless.hpp>

#include <netinet/in.h>
#include <sys/time.h>
#include <unistd.h>

using namespace nx::client;
namespace net = nx::net;
namespace ev = nx::client::happened;
using namespace std::chrono_literals;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x)))

static Plan plan(std::string name, std::vector<Server> servers) {
    Plan p;
    p.name = std::move(name);
    p.settings.login.nicks = {"me"};
    p.settings.login.user = "me";
    p.settings.login.realname = "Me";
    p.servers = std::move(servers);
    return p;
}

template <class E> static const E* last(const std::vector<Hub::NetEvent>& events) {
    const E* out = nullptr;
    for (const auto& e : events)
        if (const auto* what = std::get_if<E>(&e.event.what)) out = what;
    return out;
}

static Time now{std::chrono::seconds{1'800'000'000}};

static std::uint32_t number(const Hub& h, std::size_t i = 0) { return h.links().at(i).number; }
static void lines(Hub& h, std::uint32_t link, std::vector<std::string> l) { h.on_link(link, net::Lines{std::move(l)}, now); }
static void welcome(Hub& h, std::uint32_t link, bool tls = false) {
    h.on_link(link, net::Opened{"127.0.0.1", tls ? std::optional{net::TlsInfo{}} : std::nullopt}, now);
    lines(h, link, {":irc.test CAP * LS :", ":irc.test 001 me :Welcome", ":irc.test 422 me :No MOTD"});
}

static void server_args() {
    const auto is = [](std::string_view typed, Server s, bool invalid = false, std::string_view password = "") {
        const auto a = parse_server(typed);
        return a && a->server == s && a->accept_invalid == invalid && a->password == password;
    };
    CHECK(is("irc.test", {"irc.test", 6697, true}));
    CHECK(is("-insecure irc.test", {"irc.test", 6667, false}));
    CHECK(is("-ssl-noverify irc.test 7000 pw", {"irc.test", 7000, true}, true, "pw"));
    CHECK(is("irc.test:7000", {"irc.test", 7000, true}));
    CHECK(is("irc.test +7000", {"irc.test", 7000, true}));
    CHECK(is("[2001:db8::1]:7000", {"2001:db8::1", 7000, true}));
    CHECK(is("2001:db8::1 7000", {"2001:db8::1", 7000, true}));
    CHECK(is("irc.test pw", {"irc.test", 6697, true}, false, "pw"));
    CHECK(!parse_server("") && !parse_server("irc.test:99999") && !parse_server("-what irc.test") && !parse_server("[::1"));
}

static void coming_back() {
    Hub h;
    const auto id = h.add(plan("Test", {{"one.test", 6667, false}, {"two.test", 6697, true}}));
    CHECK(h.links().empty());
    h.connect(id, now);
    CHECK(h.links().size() == 1 && h.links()[0].options.host == "one.test" && !h.links()[0].options.tls);

    // it never worked: the next one, and longer each time
    h.on_link(number(h), net::Closed{"refused"}, now);
    CHECK(h.links().empty() && h.phase(id) == Hub::Phase::waiting);
    CHECK(last<ev::Disconnected>(h.take_events())->again_in == 10s);
    h.tick(now += 9s);
    CHECK(h.links().empty());
    h.tick(now += 1s);
    CHECK(h.links().size() == 1 && h.links()[0].options.host == "two.test" && h.links()[0].options.tls);
    h.on_link(number(h), net::Closed{"refused"}, now);
    CHECK(last<ev::Disconnected>(h.take_events())->again_in == 20s);

    // it worked: the same one, soon
    h.connect(id, now);
    CHECK(h.links()[0].options.host == "one.test");
    const auto first = number(h);
    welcome(h, first);
    CHECK(h.network(id)->online());
    h.on_link(first, net::Closed{"reset"}, now);
    const auto events = h.take_events();
    CHECK(last<ev::Disconnected>(events)->again_in == 10s && last<ev::Disconnected>(events)->why == "reset");
    h.tick(now += 10s);
    CHECK(h.links()[0].options.host == "one.test" && number(h) != first);
    h.on_link(first, net::Closed{"late"}, now);   // the old one has nothing to say here
    CHECK(h.phase(id) == Hub::Phase::connecting);

    // /reconnect: gone, then back at once
    welcome(h, number(h));
    h.input({id}, "/reconnect", now);
    CHECK(h.phase(id) == Hub::Phase::closing && h.links().size() == 1);
    h.on_link(number(h), net::Closed{}, now);
    CHECK(h.phase(id) == Hub::Phase::connecting);

    // a silent server: we hang up, and come back
    welcome(h, number(h));
    for (int i = 0; i < 130 && h.phase(id) == Hub::Phase::open; ++i) h.tick(now += 1s);
    CHECK(h.phase(id) == Hub::Phase::closing);
    h.on_link(number(h), net::Closed{}, now);
    CHECK(h.phase(id) == Hub::Phase::waiting && !last<ev::Disconnected>(h.take_events())->why.empty());

    // another network: what waits is dialled at once, what doesn't answer is given up soon
    h.network_back(now);
    CHECK(h.phase(id) == Hub::Phase::connecting);
    welcome(h, number(h));
    h.network_back(now);
    lines(h, number(h), {":irc.test PONG irc.test :nx"});
    for (int i = 0; i < 10; ++i) h.tick(now += 1s);
    CHECK(h.phase(id) == Hub::Phase::open);
    h.network_back(now);
    for (int i = 0; i < 10; ++i) h.tick(now += 1s);
    CHECK(h.phase(id) == Hub::Phase::closing);
    h.on_link(number(h), net::Closed{}, now);
    CHECK(h.phase(id) == Hub::Phase::waiting);

    // /quit stays away, also while waiting
    h.input({id}, "/quit", now);
    CHECK(h.phase(id) == Hub::Phase::off);
    h.connect(id, now);
    welcome(h, number(h));
    h.input({id}, "/quit bye", now);
    h.on_link(number(h), net::Closed{}, now);
    CHECK(h.phase(id) == Hub::Phase::off && last<ev::Disconnected>(h.take_events())->again_in == 0s);
    h.tick(now += 10min);
    CHECK(h.links().empty());
}

static void sts() {
    Hub h;
    auto p = plan("Test", {{"Irc.Test", 6667, false}});
    p.tls.accept_invalid = true;
    const auto id = h.add(p);
    h.connect(id, now);
    h.on_link(number(h), net::Opened{"127.0.0.1", {}}, now);
    lines(h, number(h), {":irc.test CAP * LS :sts=port=6697"});
    CHECK(h.phase(id) == Hub::Phase::closing);
    h.on_link(number(h), net::Closed{}, now);
    const auto o = h.links().at(0).options;
    CHECK(o.tls && o.port == 6697 && !o.tls_options.accept_invalid);

    h.on_link(number(h), net::Opened{"127.0.0.1", net::TlsInfo{}}, now);
    lines(h, number(h), {":irc.test CAP * LS :sts=duration=86400", ":irc.test 001 me :Welcome"});
    CHECK(h.sts().find("irc.test", now + 23h) && !h.sts().find("irc.test", now + 25h));
    CHECK(h.sts().find("irc.test.", now)->port == 6697);
    // a clean break, and still over TLS an hour later
    h.disconnect(id, {}, now);
    h.on_link(number(h), net::Closed{}, now);
    h.connect(id, now += 1h);
    CHECK(h.links().at(0).options.tls && h.links()[0].options.port == 6697);
}

static void many() {
    Hub h;
    auto secret = plan("One", {{"one.test"}});
    secret.settings.login.sasl = nx::irc::LoginConfig::Sasl::password;
    secret.settings.login.password = "hunter2";
    secret.settings.identify = "NS IDENTIFY hunter2";
    const auto one = h.add(secret), two = h.add(plan("Two", {{"two.test"}}));
    h.connect(one, now);
    h.connect(two, now);
    welcome(h, number(h, 0));
    welcome(h, number(h, 1));
    lines(h, number(h, 0), {":me!m@m JOIN #a"});
    lines(h, number(h, 1), {":me!m@m JOIN #b", ":me!m@m JOIN #c"});
    (void)h.take_events();

    const auto said = [&] {
        int n = 0;
        for (const auto& e : h.take_events()) n += std::holds_alternative<ev::Said>(e.event.what);
        return n;
    };
    h.input({one}, "/allchan say hi", now);
    CHECK(said() == 3);
    h.input({two}, "/allchanl say hi", now);
    CHECK(said() == 2);
    h.input({one}, "/allchan allchan allchan allchan allchan say hi", now);   // and it ends
    (void)h.take_events();

    const Tab a{one, h.network(one)->buffer("#a")->id};
    h.input(a, "/set gui_theme frost", now);
    const auto typed = h.take_typed();
    CHECK(typed.size() == 1 && typed[0].tab == a && typed[0].name == "set");

    // another server gets none of this one's secrets
    h.input({one}, "/server three.test", now);
    CHECK(h.networks().size() == 3);
    const auto* three = h.plan(h.networks().back());
    CHECK(three->name == "three.test" && three->settings.login.password.empty() && three->settings.identify.empty());
    h.input({one}, "/newserver -noconnect four.test", now);
    CHECK(h.networks().size() == 4 && h.phase(h.networks().back()) == Hub::Phase::off);
    h.input({one}, "/server Two", now);   // one we know
    CHECK(h.networks().size() == 4);

    h.quit("bye", now);
    for (const auto& l : h.links()) h.on_link(l.number, net::Closed{}, now);
    CHECK(h.links().empty());
}

static void charset() {
    Hub h;
    const auto id = h.add(plan("Test", {{"one.test", 6667, false}}));
    h.connect(id, now);
    welcome(h, number(h));
    const auto told = [&] {
        const auto events = h.take_events();
        const auto* t = last<ev::Told>(events);
        return t ? t->text : std::string{};
    };
    const auto privet = [&] {   // "При" in CP1251
        lines(h, number(h), {h.decode(number(h), ":bob!b@h PRIVMSG me :\xcf\xf0\xe8")});
        const auto events = h.take_events();
        const auto* s = last<ev::Said>(events);
        return s && s->text == "При";
    };
    (void)h.take_events();
    h.input({id}, "/charset", now);
    CHECK(told().contains("UTF-8") && !privet());
    h.input({id}, "/charset KLINGON-1", now);
    CHECK(told().contains("KLINGON-1") && !privet());
    h.input({id}, "/charset CP1251", now);
    CHECK(told().contains("1251") && privet());
    h.connect(id, now);   // again: it stays
    h.on_link(number(h), net::Closed{}, now);
    welcome(h, number(h));
    CHECK(privet());
}

// ── for real ────────────────────────────────────────────────────────────

/// Takes two connections, one after the other, and drops the first.
struct TinyServer {
    int           listener = ::socket(AF_INET, SOCK_STREAM, 0);
    std::uint16_t port = 0;
    std::string   heard;
    std::jthread  thread;

    TinyServer() {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(listener, reinterpret_cast<sockaddr*>(&a), sizeof a);
        ::listen(listener, 4);
        socklen_t length = sizeof a;
        ::getsockname(listener, reinterpret_cast<sockaddr*>(&a), &length);
        port = ntohs(a.sin_port);
        const timeval limit{5, 0};
        setsockopt(listener, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
        thread = std::jthread([this, limit] {
            for (int i = 0; i < 2; ++i) {
                const int fd = ::accept(listener, nullptr, nullptr);
                if (fd < 0) return;
                setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
                serve(fd, i == 0);
                ::close(fd);
            }
        });
    }
    ~TinyServer() {
        thread.join();
        ::close(listener);
    }

    void serve(int fd, bool drop) {
        std::string in;
        const auto say = [&](std::string s) {
            s += "\r\n";
            (void)!::send(fd, s.data(), s.size(), 0);
        };
        for (char b[4096];;) {
            const auto n = ::recv(fd, b, sizeof b, 0);
            if (n <= 0) return;
            in.append(b, static_cast<std::size_t>(n));
            for (std::size_t end; (end = in.find("\r\n")) != in.npos; in.erase(0, end + 2)) {
                const auto line = in.substr(0, end);
                heard += line + "\n";
                if (line.starts_with("CAP LS")) say(":t CAP * LS :echo-message");
                if (line.starts_with("CAP REQ")) say(":t CAP * ACK :echo-message");
                if (line == "CAP END") say(":t 001 me :Hi"), say(":t 422 me :No MOTD");
                if (line.starts_with("JOIN #c")) {
                    say(":me!m@h JOIN #c"), say(":t 353 me = #c :me @op"), say(":t 366 me #c :End");
                    if (drop) ::shutdown(fd, SHUT_WR);   // close() could take back what we just said
                }
                if (line.starts_with("PRIVMSG #c ")) say(":me!m@h " + line);
                if (line.starts_with("QUIT")) return;
            }
        }
    }
};

struct App {
    struct FromLink { std::uint32_t number; net::LinkEvent event; };
    struct Tick {};
    using Msg = std::variant<FromLink, Tick>;
    using Cmd = jaal::Cmd<Msg>;
    using Sub = jaal::Sub<Msg>;
    struct Model {
        Hub hub;
        std::vector<Hub::NetEvent> log;
        int joins = 0;
    };
    static Msg from_link(int number, net::LinkEvent e) { return FromLink{static_cast<std::uint32_t>(number), std::move(e)}; }
    static inline std::uint16_t port = 0;

    static Cmd init(Model& m) {
        auto p = plan("Real", {{"127.0.0.1", port, false}});
        p.settings.channels = {{"#c", ""}};
        p.retry = 1s;
        m.hub.connect(m.hub.add(std::move(p)), wall_clock());
        return {};
    }
    static Cmd update(Model& m, FromLink l) {
        m.hub.on_link(l.number, std::move(l.event), wall_clock());
        return look(m);
    }
    static Cmd update(Model& m, Tick) {
        m.hub.tick(wall_clock());
        return look(m);
    }
    /// Dropped after the first join; the second time, say something and go.
    static Cmd look(Model& m) {
        for (auto& e : m.hub.take_events()) {
            const Tab tab{e.net, e.event.where};
            if (std::holds_alternative<ev::MembersKnown>(e.event.what) && ++m.joins == 2)
                m.hub.input(tab, "hello", wall_clock());
            if (std::holds_alternative<ev::Said>(e.event.what)) m.hub.quit("done", wall_clock());
            m.log.push_back(std::move(e));
        }
        return {};
    }
    static Sub subscribe(const Model& m) { return hub_subs<from_link, Sub>(m.hub, Msg{Tick{}}); }
};

static void for_real() {
    std::string heard;
    {
        TinyServer server;
        App::port = server.port;
        jaal::headless<App> h;
        for (const auto until = std::chrono::steady_clock::now() + 15s; std::chrono::steady_clock::now() < until;) {
            h.run_until_idle(50ms);
            h.advance(50ms);   // its clock is ours to move
            if (h.model().joins == 2 && h.model().hub.links().empty()) break;
        }
        const auto* said = last<ev::Said>(h.model().log);
        CHECK(said && said->text == "hello" && said->own);
        CHECK(h.model().hub.links().empty());
        server.thread.join();
        server.thread = std::jthread{[] {}};
        heard = server.heard;
    }
    CHECK(heard.contains("PRIVMSG #c :hello\n") && heard.ends_with("QUIT :done\n"));
}

int main() {
    std::signal(SIGPIPE, SIG_IGN);
    server_args();
    coming_back();
    sts();
    many();
    charset();
    for_real();
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures != 0;
}
