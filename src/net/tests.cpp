// SPDX-License-Identifier: MIT
// The connection against a server in this process, on 127.0.0.1.

#include "fetch.hpp"
#include "identd.hpp"
#include "stream.hpp"

#include <atomic>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <semaphore>
#include <thread>

#include <jaal/host/headless.hpp>

#include <netinet/in.h>
#include <poll.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <sys/time.h>
#include <unistd.h>

using namespace nx::net;
using namespace std::chrono_literals;
using namespace std::string_literals;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x)))

// ── a certificate for "localhost", signed by itself ─────────────────────

static std::string pem_file;

static void make_certificate() {
    EVP_PKEY* key = EVP_EC_gen("P-256");
    X509* cert = X509_new();
    X509_set_version(cert, 2);
    ASN1_INTEGER_set(X509_get_serialNumber(cert), 1);
    X509_gmtime_adj(X509_getm_notBefore(cert), -60);
    X509_gmtime_adj(X509_getm_notAfter(cert), 3600);
    X509_set_pubkey(cert, key);
    X509_NAME* name = X509_NAME_new();
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_UTF8, reinterpret_cast<const unsigned char*>("nexchat tést"), -1, -1, 0);
    X509_set_subject_name(cert, name);
    X509_set_issuer_name(cert, name);
    X509_NAME_free(name);
    X509_EXTENSION* san = X509V3_EXT_conf_nid(nullptr, nullptr, NID_subject_alt_name, "DNS:localhost");
    X509_add_ext(cert, san, -1);
    X509_EXTENSION_free(san);
    X509_sign(cert, key, EVP_sha256());

    char path[] = "/tmp/nx-net-XXXXXX";
    std::FILE* f = fdopen(mkstemp(path), "w");
    PEM_write_X509(f, cert);
    PEM_write_PrivateKey(f, key, nullptr, nullptr, 0, nullptr, nullptr);
    std::fclose(f);
    pem_file = path;
    X509_free(cert);
    EVP_PKEY_free(key);
}

// ── the server: one connection, blocking, given up on after five seconds ─

struct Peer {
    int fd = -1;
    SSL* ssl = nullptr;
    std::string in;

    void write(std::string_view s) {
        while (!s.empty()) {
            const auto n = ssl ? SSL_write(ssl, s.data(), static_cast<int>(s.size())) : ::send(fd, s.data(), s.size(), 0);
            if (n <= 0) return;
            s.remove_prefix(static_cast<std::size_t>(n));
        }
    }
    bool more() {
        char b[4096];
        const auto n = ssl ? SSL_read(ssl, b, sizeof b) : ::recv(fd, b, sizeof b, 0);
        if (n <= 0) return false;
        in.append(b, static_cast<std::size_t>(n));
        return true;
    }
    std::string bytes(std::size_t n) {
        while (in.size() < n && more()) {}
        auto out = in.substr(0, n);
        in.erase(0, n);
        return out;
    }
    std::string line() {   // "" at the end
        for (;;) {
            if (const auto end = in.find("\r\n"); end != in.npos) {
                auto out = in.substr(0, end);
                in.erase(0, end + 2);
                return out;
            }
            if (!more()) return {};
        }
    }
    bool tls() {
        SSL_CTX* ctx = SSL_CTX_new(TLS_server_method());
        SSL_CTX_use_certificate_file(ctx, pem_file.c_str(), SSL_FILETYPE_PEM);
        SSL_CTX_use_PrivateKey_file(ctx, pem_file.c_str(), SSL_FILETYPE_PEM);
        SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, [](int, X509_STORE_CTX*) { return 1; });
        ssl = SSL_new(ctx);
        SSL_CTX_free(ctx);
        SSL_set_fd(ssl, fd);
        return SSL_accept(ssl) == 1;
    }
};

struct Server {
    int listener;
    std::uint16_t port;
    std::atomic<bool> reached = false;
    std::jthread thread;

    explicit Server(std::function<void(Peer&)> talk, int family = AF_INET, std::uint16_t on_port = 0)
        : listener(::socket(family, SOCK_STREAM, 0)), port(on_port) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        sockaddr_in6 a6{};
        a6.sin6_family = AF_INET6;
        a6.sin6_port = htons(port);
        a6.sin6_addr = in6addr_loopback;
        if (family == AF_INET6) ::bind(listener, reinterpret_cast<sockaddr*>(&a6), sizeof a6);
        else ::bind(listener, reinterpret_cast<sockaddr*>(&a), sizeof a);
        ::listen(listener, 8);
        if (!port) {
            socklen_t length = sizeof a;
            ::getsockname(listener, reinterpret_cast<sockaddr*>(&a), &length);
            port = ntohs(a.sin_port);
        }
        const timeval limit{5, 0};
        thread = std::jthread([this, talk = std::move(talk), limit] {
            Peer p;
            pollfd somebody{listener, POLLIN, 0};   // macOS has no SO_RCVTIMEO for accept()
            if (::poll(&somebody, 1, 5000) != 1) return;
            p.fd = ::accept(listener, nullptr, nullptr);
            if (p.fd < 0) return;
            reached = true;
            setsockopt(p.fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
            setsockopt(p.fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
            talk(p);
            SSL_free(p.ssl);
            ::close(p.fd);
        });
    }
    ~Server() {
        thread.join();
        ::close(listener);
    }
};

// ── the client: the link on its thread, and what it said ────────────────

struct Client {
    Outbox out;
    std::mutex mutex;
    std::condition_variable news;
    std::vector<LinkEvent> events;
    std::vector<Unread> unread;       // held on to, if `busy`
    std::atomic<bool> busy = false;
    std::jthread thread;

    explicit Client(LinkOptions o) {
        thread = std::jthread([this, o = std::move(o)](std::stop_token stop) {
            run_link(o, out, stop, [this](LinkEvent e) {
                const std::lock_guard lock{mutex};
                if (auto* l = std::get_if<Lines>(&e))
                    if (auto its = std::exchange(l->unread, {}); busy) unread.push_back(std::move(its));
                events.push_back(std::move(e));
                news.notify_all();
            });
        });
    }
    template <class E> std::optional<E> wait(std::chrono::milliseconds limit = 5s) {
        std::unique_lock lock{mutex};
        std::optional<E> found;
        news.wait_for(lock, limit, [&] {
            for (const auto& e : events)
                if (const auto* x = std::get_if<E>(&e)) found = *x;
            return found.has_value();
        });
        return found;
    }
    std::string why() {
        const auto c = wait<Closed>();
        return c ? c->why : "(never closed)";
    }
    std::vector<std::string> lines() {
        const std::lock_guard lock{mutex};
        std::vector<std::string> all;
        for (const auto& e : events)
            if (const auto* l = std::get_if<Lines>(&e)) all.append_range(l->lines);
        return all;
    }
    bool wait_lines(std::size_t n) {
        std::unique_lock lock{mutex};
        return news.wait_for(lock, 5s, [&] {
            std::size_t have = 0;
            for (const auto& e : events)
                if (const auto* l = std::get_if<Lines>(&e)) have += l->lines.size();
            return have >= n;
        });
    }
};

static LinkOptions to(const Server& s, bool tls = false) {
    LinkOptions o;
    o.host = "localhost";
    o.port = s.port;
    o.tls = tls;
    if (tls) o.tls_options.ca_file = pem_file;
    return o;
}

// ── the tests ───────────────────────────────────────────────────────────

static void queue() {
    SendQueue q;
    const Time t{1h};
    q.pace({2000ms, 3});
    for (const char* s : {"1", "2", "3", "4", "5"}) q.push(Lane::talk, s);
    CHECK(q.pop(t) == "1" && q.pop(t) == "2" && q.pop(t) == "3" && !q.pop(t));
    CHECK(q.ready_at() == t + 2s && !q.pop(t + 1999ms) && q.pop(t + 2s) == "4" && !q.pop(t + 2s));
    q.push(Lane::books, "who");
    q.push(Lane::command, "typed");
    q.push(Lane::talk, "here", true);
    q.push(Lane::urgent, "PONG");
    CHECK(q.pop(t + 2s) == "PONG");   // it waits for nobody
    CHECK(q.pop(t + 20s) == "typed" && q.pop(t + 20s) == "here" && q.pop(t + 20s) == "5" && !q.pop(t + 20s));
    CHECK(q.pop(t + 40s) == "who" && q.empty() && !q.ready_at());

    q.pace({2000ms, 1, Pace::all});   // a bouncer's history: past those that wait, and they wait no longer for it
    for (const char* s : {"a", "b"}) q.push(Lane::talk, s), q.push(Lane::show, s + "-old"s);
    CHECK(q.pop(t + 60s) == "a" && q.pop(t + 60s) == "a-old" && q.ready_at() < t + 60s && q.pop(t + 60s) == "b-old");
    CHECK(!q.pop(t + 60s) && q.ready_at() == t + 62s && q.pop(t + 62s) == "b" && q.empty());

    q.pace({1000ms, 5, 1});           // one is free; and what nobody typed leaves room for what someone does
    for (const char* s : {"1", "2", "3", "4", "5"}) q.push(Lane::show, s);
    for (const char* s : {"1", "2", "3", "4"}) CHECK(q.pop(t + 90s) == s);
    CHECK(!q.pop(t + 90s) && q.ready_at() == t + 91s);
    q.push(Lane::talk, "hi");
    CHECK(q.pop(t + 90s) == "hi" && !q.pop(t + 90s) && q.pop(t + 92s) == "5" && q.empty());
}

static void proxies() {
    using K = Proxy::Kind;
    const auto fresh = [](K k, std::string user = "") {
        return ProxyHandshake{{k, "p", 1, std::move(user), "pw"}, "irc.test", 0x1a0b};
    };
    auto s5 = fresh(K::socks5, "me");
    CHECK(s5.start() == "\x05\x02\x00\x02"s);
    CHECK(s5.feed("\x05") == "" && s5.feed("\x02") == "\x01\x02me\x02pw"s);
    CHECK(s5.feed("\x01\x00"s) == "\x05\x01\x00\x03\x08irc.test\x1a\x0b"s && !s5.done());
    CHECK(s5.feed("\x05\x00\x00\x01"s) == "" && s5.feed("\1\2\3\4\0\0:hi"s) == "" && s5.done() && s5.rest() == ":hi");
    auto anonymous = fresh(K::socks5);
    CHECK(anonymous.start() == "\x05\x01\x00"s && !anonymous.feed("\x05\xff"));
    auto refused = fresh(K::socks5);
    CHECK(refused.start() && refused.feed("\x05\x00"s));
    CHECK(refused.feed("\x05\x05\x00\x01\0\0\0\0\0\0"s).error() == "proxy: connection refused");

    auto s4 = fresh(K::socks4, "me");
    CHECK(s4.start() == "\x04\x01\x1a\x0b\0\0\0\1me\0irc.test\0"s);
    CHECK(s4.feed("\0\x5a\0\0\0\0\0\0"s) == "" && s4.done());
    ProxyHandshake v4{{K::socks4, "p", 1, "", ""}, "1.2.3.4", 1};
    CHECK(v4.start() == "\x04\x01\x00\x01\1\2\3\4\0"s && !v4.feed("\0\x5b\0\0\0\0\0\0"s));

    auto http = fresh(K::http, "me");
    CHECK(http.start() == "CONNECT irc.test:6667 HTTP/1.1\r\nHost: irc.test:6667\r\n"
                          "Proxy-Authorization: Basic bWU6cHc=\r\n\r\n");
    CHECK(http.feed("HTTP/1.1 200 OK\r\nX: y\r\n") == "" && !http.done());
    CHECK(http.feed("\r\n:hi") == "" && http.done() && http.rest() == ":hi");
    auto no = fresh(K::http);
    CHECK(no.start() && no.feed("HTTP/1.1 407 Login first\r\n\r\n").error() == "proxy: 407 Login first");
    auto junk = fresh(K::http);
    CHECK(junk.start() && !junk.feed(std::string(20'000, 'x')));

    ProxyHandshake evil{{K::http, "p", 1, "", ""}, "a\r\nX: y", 1};
    CHECK(!evil.start());
}

static void talk(bool tls) {
    std::vector<std::string> heard;
    {
        Server s{[&](Peer& p) {
            if (tls) CHECK(p.tls());
            p.write("NOTICE * :one\r\nNOTI");
            CHECK(p.line() == "NICK me");
            p.write("CE * :two\n\r\n\r\nPING :x\r\n");
            for (std::string l; !(l = p.line()).empty();) heard.push_back(l);
            p.write("ERROR :Bye\r\n");
        }};
        Client c{to(s, tls)};
        const auto opened = c.wait<Opened>();
        CHECK(opened && opened->address == "127.0.0.1" && opened->tls.has_value() == tls);
        if (tls && opened && opened->tls) {
            CHECK(opened->tls->problem.empty() && opened->tls->version.starts_with("TLSv1."));
            CHECK(opened->tls->subject.contains("nexchat tést") && opened->tls->sha256.size() == 64);
            CHECK(opened->tls->not_after - opened->tls->not_before == 3660s);
        }
        c.out.send(Lane::talk, "NICK me");
        CHECK(c.wait_lines(3));
        c.out.pace({1h, 3});
        for (int i = 0; i < 9; ++i) c.out.send(Lane::talk, "PRIVMSG #c :" + std::to_string(i));
        c.out.close("QUIT :gone");   // after what may still go, instead of the rest
        c.out.send(Lane::talk, "too late");
        CHECK(c.why().empty());
        CHECK((c.lines() == std::vector<std::string>{"NOTICE * :one", "NOTICE * :two", "PING :x", "ERROR :Bye"}));
    }
    CHECK((heard == std::vector<std::string>{"PRIVMSG #c :0", "PRIVMSG #c :1", "PRIVMSG #c :2", "QUIT :gone"}));
}

static void certificates() {
    const auto once = [](std::function<void(LinkOptions&)> change) {
        Server s{[](Peer& p) {
            if (p.tls()) p.write("OK "s + (SSL_get0_peer_certificate(p.ssl) ? "known" : "stranger") + "\r\n");
        }};
        auto o = to(s, true);
        change(o);
        Client c{o};
        const auto why = c.why();
        const auto opened = c.wait<Opened>(0ms);
        return std::tuple{why, opened ? opened->tls->problem : "(not opened)", c.lines()};
    };
    const auto [w1, p1, l1] = once([](auto& o) { o.tls_options.ca_file.clear(); });
    CHECK(w1.starts_with("certificate: self") && p1 == "(not opened)" && l1.empty());
    const auto [w2, p2, l2] = once([](auto& o) { o.tls_options = {.accept_invalid = true, .client_cert = {}, .ca_file = {}}; });
    CHECK(p2.starts_with("self") && l2 == std::vector{"OK stranger"s});
    const auto [w3, p3, l3] = once([](auto& o) { o.host = "127.0.0.1"; });
    CHECK(w3.starts_with("certificate: IP address mismatch") && l3.empty());
    const auto [w4, p4, l4] = once([](auto& o) { o.tls_options.client_cert = pem_file; });
    CHECK(p4.empty() && l4 == std::vector{"OK known"s});
    const auto [w5, p5, l5] = once([](auto& o) { o.tls_options.client_cert = "/nowhere.pem"; });
    CHECK(w5.starts_with("client certificate /nowhere.pem: "));
}

static void trouble() {
    // nobody there
    {
        std::uint16_t port;
        { Server s{[](Peer&) {}}; port = s.port; Client c{to(s)}; c.why(); }
        LinkOptions o;
        o.host = "127.0.0.1";
        o.port = port;
        CHECK(Client{o}.why() == system_error(ECONNREFUSED));
        o.host = "no-such-host.invalid";
        Client nobody{o};
        const auto closed = nobody.wait<Closed>(35s);   // as long as the resolver may take
        CHECK(closed && closed->why.starts_with("no-such-host.invalid: "));
    }
    // there, and silent: the time runs out, or we lose patience
    for (const int how : {0, 1, 2}) {
        Server s{[](Peer& p) { while (p.more()) {} }};
        auto o = to(s, true);
        if (how == 0) o.timeout = 200ms;
        Client c{o};
        c.wait<Connecting>();
        while (!s.reached) std::this_thread::yield();
        const auto start = std::chrono::steady_clock::now();
        if (how == 1) c.out.close();
        if (how == 2) c.thread.request_stop();
        CHECK(c.why() == (how == 0 ? "TLS: timed out" : ""));
        CHECK(std::chrono::steady_clock::now() - start < 1s);
    }
    // one of its addresses accepts and says nothing: the other one is asked
    if (const auto found = look_up("localhost", 1); found && found->front().family() == AF_INET6) {
        Server good{[](Peer& p) { if (p.tls()) p.write("HELLO\r\n"); }};
        Server silent{[](Peer& p) { while (p.more()) {} }, AF_INET6, good.port};
        auto o = to(good, true);
        o.timeout = 900ms;
        Client c{o};
        const auto opened = c.wait<Opened>();
        CHECK(opened && opened->address == "127.0.0.1" && silent.reached);
        CHECK(c.why() == "the server closed the connection" && c.lines() == std::vector{"HELLO"s});
    } else std::puts("localhost is IPv4 only: the silent address is not tested");
    // online, then: hung up on, not IRC, told to stop
    for (const int how : {0, 1, 2}) {
        Server s{[how](Peer& p) {
            p.write("HELLO\r\nhalf");
            if (how == 1) p.write(std::string(100'000, 'x'));
            if (how) while (p.more()) {}
        }};
        Client c{to(s)};
        CHECK(c.wait_lines(1));
        if (how == 2) c.thread.request_stop();
        const auto why = c.why();
        CHECK(why == (how == 0 ? "the server closed the connection" : how == 1 ? "the server sent a line that is too long" : ""));
        CHECK(c.lines() == std::vector{"HELLO"s});
    }
    // it doesn't answer our goodbye
    {
        std::binary_semaphore done{0};
        Server s{[&](Peer& p) { p.write("HELLO\r\n"); (void)done.try_acquire_for(5s); }};
        Client c{to(s)};
        CHECK(c.wait_lines(1));
        const auto start = std::chrono::steady_clock::now();
        c.out.close();
        CHECK(c.why().empty() && std::chrono::steady_clock::now() - start < 3s);
        done.release();
    }
}

static void volume(bool tls) {
    constexpr int count = 200'000;
    const std::string line(100, 'y');
    std::size_t heard = 0;
    {
        Server s{[&](Peer& p) {
            if (tls) p.tls();
            std::string all;
            for (int i = 0; i < count; ++i) (all += "PRIVMSG #c :") += std::to_string(i) + "\r\n";
            p.write(all);
            std::this_thread::sleep_for(50ms);   // let its writes pile up
            while (!p.line().empty()) ++heard;
        }};
        Client c{to(s, tls)};
        for (int i = 0; i < 50'000; ++i) c.out.send(Lane::talk, line);
        CHECK(c.wait_lines(count));
        const auto got = c.lines();
        CHECK(got.size() == count && got.back() == "PRIVMSG #c :" + std::to_string(count - 1));
        while (c.out.waiting()) std::this_thread::yield();
        c.out.close();
        CHECK(c.why().empty());
    }
    CHECK(heard == 50'000);
}

/// Nobody takes the lines: the server is left waiting, and we don't fill up.
static void behind(bool tls) {
    constexpr std::size_t count = 200'000;
    std::binary_semaphore begin{0};
    Server s{[&](Peer& p) {
        if (tls) p.tls();
        (void)begin.try_acquire_for(5s);
        std::string all;
        for (std::size_t i = 0; i < count; ++i) (all += "PRIVMSG #c :") += std::to_string(i) + "\r\n";
        p.write(all);
        CHECK(p.line() == "PONG");
    }};
    Client c{to(s, tls)};
    CHECK(c.wait<Opened>());
    c.busy = true;
    begin.release();
    CHECK(c.wait_lines(1000));
    std::this_thread::sleep_for(100ms);
    CHECK(c.lines().size() < 10'000);
    c.out.send(Lane::urgent, "PONG");      // that goes out all the same
    for (const auto until = std::chrono::steady_clock::now() + 1s; c.out.waiting() && std::chrono::steady_clock::now() < until;) std::this_thread::yield();
    CHECK(!c.out.waiting() && c.lines().size() < 10'000);
    c.busy = false;
    {
        const std::lock_guard lock{c.mutex};
        c.unread.clear();
    }
    CHECK(c.wait_lines(count));
    CHECK(c.lines().back() == "PRIVMSG #c :" + std::to_string(count - 1));
    c.out.close();
}

static void through_a_proxy() {
    Server s{[](Peer& p) {
        CHECK(p.bytes(3) == "\x05\x01\x00"s);
        p.write("\x05\x00"s);
        CHECK(p.bytes(4 + 1 + 9 + 2).substr(5, 9) == "localhost");
        p.write("\x05\x00\x00\x01\0\0\0\0\0\0"s);
        CHECK(p.tls());
        p.write("HELLO\r\n");
    }};
    auto o = to(s, true);
    o.port = 6697;
    o.proxy = {Proxy::Kind::socks5, "127.0.0.1", s.port, "", ""};
    Client c{o};
    CHECK(c.why() == "the server closed the connection" && c.lines() == std::vector{"HELLO"s});
}

// ── as a jaal program has it ────────────────────────────────────────────

struct App {
    struct Got { int id; LinkEvent event; };
    struct Leave {};
    using Msg = std::variant<Got, Leave>;
    using Cmd = jaal::Cmd<Msg>;
    using Sub = jaal::Sub<Msg>;
    struct Model {
        bool up = true;
        Outbox out;
        std::vector<std::string> log;
    };
    static inline std::uint16_t port = 0;

    static Msg wrap(int id, LinkEvent e) { return Got{id, std::move(e)}; }
    static Cmd update(Model& m, Got g) {
        if (std::holds_alternative<Opened>(g.event)) m.out.send(Lane::talk, "NICK me");
        if (auto* l = std::get_if<Lines>(&g.event)) m.log.append_range(std::move(l->lines));
        return {};
    }
    static Cmd update(Model& m, Leave) {
        m.up = false;
        return {};
    }
    static Sub subscribe(const Model& m) {
        if (!m.up) return Sub::none();
        LinkOptions o;
        o.host = "127.0.0.1";
        o.port = port;
        o.tls = false;
        return link_stream<wrap, Sub, Msg>("link:7", 7, std::move(o), m.out);
    }
};

static void as_a_subscription() {
    bool ended = false;
    {
        Server s{[&](Peer& p) {
            p.write("echo " + p.line() + "\r\n");
            ended = p.line().empty();
        }};
        App::port = s.port;
        jaal::headless<App> h;
        for (const auto until = std::chrono::steady_clock::now() + 5s;
             h.model().log.empty() && std::chrono::steady_clock::now() < until;)
            h.run_until_idle(50ms);
        CHECK(h.model().log == std::vector{"echo NICK me"s});
        h.send(App::Leave{});   // no longer subscribed: hung up
        h.run_until_idle(1s);
    }
    CHECK(ended);
}

static void ident() {
    Server s{[](Peer& p) { (void)p.line(); }};
    auto fd = start_connect(look_up("127.0.0.1", s.port)->front(), nullptr);
    CHECK(fd.has_value());
    sockaddr_in me{};
    socklen_t length = sizeof me;
    ::getsockname(fd->get(), reinterpret_cast<sockaddr*>(&me), &length);
    const auto ports = std::to_string(ntohs(me.sin_port)) + " , " + std::to_string(s.port);
    pollfd up{fd->get(), POLLOUT, 0};
    CHECK(::poll(&up, 1, 5000) == 1);
    {
        const Identified ours{fd->get(), "a:yush\n"};
        CHECK(ident_answer(ports).ends_with(" : USERID : UNIX : ayush\r\n"));
        CHECK(ident_answer(std::to_string(ntohs(me.sin_port)) + ",1").ends_with("ERROR : NO-USER\r\n"));
    }
    CHECK(ident_answer(ports).ends_with("ERROR : NO-USER\r\n"));
    for (const char* bad : {"", "x", "1", "0,0", "99999,1", "1,"}) CHECK(ident_answer(bad).ends_with("INVALID-PORT\r\n"));
    identify(4711, "bot");

    Server probe{[](Peer&) {}};   // a port that's free
    const auto port = static_cast<unsigned short>(probe.port + 1);
    {
        auto poke = start_connect(look_up("127.0.0.1", probe.port)->front(), nullptr);
        up = {poke->get(), POLLOUT, 0};
        CHECK(::poll(&up, 1, 5000) == 1);
    }
    std::stop_source stop;
    std::jthread server{[&] { CHECK(run_identd(port, stop.get_token())); }};
    std::string answer;
    for (int tries = 0; tries < 100 && answer.empty(); ++tries) {
        auto ask = start_connect(look_up("127.0.0.1", port)->front(), nullptr);
        pollfd ready{ask->get(), POLLOUT, 0};
        if (!ask || ::poll(&ready, 1, 1000) != 1 || connect_error(ask->get()) != 0) {
            std::this_thread::sleep_for(10ms);
            continue;
        }
        CHECK(::send(ask->get(), "4711, 6667\r\n", 12, 0) == 12);
        ready.events = POLLIN;
        char b[100];
        if (::poll(&ready, 1, 2000) == 1) answer.assign(b, static_cast<std::size_t>(std::max<ssize_t>(::recv(ask->get(), b, sizeof b, 0), 0)));
    }
    CHECK(answer == "4711, 6667 : USERID : UNIX : bot\r\n");
    stop.request_stop();
}

static void web() {
    CHECK(parse_url("HTTPS://a.test/x?y#z")->path == "/x?y" && parse_url("http://[::1]:81?q")->path == "/?q" && parse_url("http://[::1]:81")->host == "::1");
    for (const char* bad : {"", "http", "https", "http:/", "ftp://a.test/", "https://", "https://a b/", "https://a.test/\r\nX: y", "https://a.test:99999/", "https://a.test:0/", "https://me@a.test/", "https://[::1/"})
        CHECK(!parse_url(bad));
    for (const char* here : {"127.0.0.1", "10.1.2.3", "192.168.0.1", "172.16.9.9", "169.254.169.254", "100.64.0.1", "0.0.0.0", "224.0.0.1", "::1", "::", "fe80::1", "fd00::1",
                             "::ffff:127.0.0.1", "64:ff9b::7f00:1", "2002:7f00:1::", "ff02::1"})
        CHECK(!is_public(look_up(here, 80)->front()));
    for (const char* there : {"1.1.1.1", "172.32.0.1", "2606:4700:4700::1111", "::ffff:1.1.1.1"}) CHECK(is_public(look_up(there, 80)->front()));

    CHECK(parse_proxy("socks5://me:pw@[::1]:99").host == "::1" && parse_proxy("socks5h://me:pw@p.test").password == "pw" && parse_proxy("socks5h://p.test").port == 1080);
    CHECK(parse_proxy("p.test:3128").kind == Proxy::Kind::http && parse_proxy("ftp://p.test").kind == Proxy::Kind::none && parse_proxy("http://p.test:x").kind == Proxy::Kind::none);
    ::setenv("all_proxy", "socks5://p.test:1", 1), ::setenv("no_proxy", "localhost, .in.test", 1);
    CHECK(system_proxy("irc.test").host == "p.test" && system_proxy("a.in.test").host.empty() && system_proxy("notin.test").host == "p.test");
    ::setenv("all_proxy", "https://p.test:1", 1);
    CHECK(system_proxy("irc.test").kind != Proxy::Kind::none);       // not around it
    ::unsetenv("all_proxy"), ::unsetenv("no_proxy");
    CHECK(system_proxy("irc.test").kind == Proxy::Kind::none);
    CHECK(parse_proxy("SOCKS5://me:p%40s%23w%@p.test").password == "p@s#w%" && parse_proxy("SOCKS5://p.test").kind == Proxy::Kind::socks5);

    const auto from = [](std::string_view answer, FetchOptions o = {.local = true}) {
        Server s{[&](Peer& p) {
            while (!p.line().empty()) {}
            p.write(answer);
        }};
        return fetch("http://127.0.0.1:" + std::to_string(s.port) + "/a.png", o);
    };
    const auto good = from("HTTP/1.1 200 OK\r\nContent-Type: Image/PNG; x=y\r\nContent-Length: 3\r\n\r\nabcdef");
    CHECK(good && good->body == "abc" && good->type == "image/png");
    const auto chunks = from("HTTP/1.1 200 OK\r\ntransfer-encoding: chunked\r\n\r\n3;x\r\nabc\r\n10\r\n0123456789abcdef\r\n0\r\n\r\n");
    CHECK(chunks && chunks->body == "abc0123456789abcdef");
    CHECK(from("HTTP/1.0 200 OK\r\n\r\nto the end")->body == "to the end");
    CHECK(from("HTTP/1.1 404 No\r\n\r\nsorry")->status == 404);
    CHECK(!from("HTTP/1.1 200 OK\r\nContent-Length: 30\r\n\r\nshort"));
    CHECK(from("HTTP/1.1 200 OK\r\n\r\n0123456789", {.most = 5, .local = true}).error() == "too big");
    CHECK(from("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nffffffffffffffff\r\n", {.local = true}).error() == "too big");
    CHECK(from("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n" + std::string(100'000, '1'), {.local = true}).error() == "a garbled answer");
    CHECK(!from("SSH-2.0-x\r\n\r\n") && !from(std::string(40'000, 'x')) && !from(""));
    CHECK(fetch("http://127.0.0.1:1/", {}).error() == "not a public address");
    CHECK(fetch("http://localhost:1/", {.proxy = {Proxy::Kind::socks5, "127.0.0.1", 1, {}, {}}}).error() == "not a public address");
    {
        Server end{[](Peer& p) {
            CHECK(p.line() == "GET /b HTTP/1.1");
            while (!p.line().empty()) {}
            p.write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok");
        }};
        const auto there = from("HTTP/1.1 302 Go\r\nLocation: http://127.0.0.1:" + std::to_string(end.port) + "/b\r\n\r\n");
        CHECK(there && there->body == "ok");
    }
    {
        Server slow{[](Peer& p) { while (!p.line().empty()) {} p.write("HTTP/1.1 200 OK\r\n"); (void)p.more(); }};
        CHECK(fetch("http://127.0.0.1:" + std::to_string(slow.port), {.patience = 1s, .local = true}).error() == "it takes too long");
    }
    {
        Server untrusted{[](Peer& p) { (void)p.tls(); }};
        CHECK(!fetch("https://127.0.0.1:" + std::to_string(untrusted.port) + "/", {.local = true}));
    }
}

int main() {
    std::signal(SIGPIPE, SIG_IGN);   // the server's; the link sees to its own
    make_certificate();
    queue();
    proxies();
    talk(false);
    talk(true);
    certificates();
    trouble();
    volume(false);
    volume(true);
    behind(false);
    behind(true);
    through_a_proxy();
    as_a_subscription();
    web();
    ident();
    std::filesystem::remove(pem_file);
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
