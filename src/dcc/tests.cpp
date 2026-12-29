// SPDX-License-Identifier: MIT
// nx::dcc: the words of a request, the list, and real transfers between two
// of us over the loopback.
#include "transfers.hpp"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <set>
#include <thread>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace nx;
using namespace nx::dcc;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
using State = Item::State;
using Kind = Item::Kind;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x)))

static const NetId home_net{1};
static const Tab tab{home_net, client::BufferId::server};

/// A person: their Transfers, and its wires on threads, as the program has them.
struct Person {
    std::string      nick;
    fs::path         home;
    Options          options;
    Transfers        list;
    std::vector<Out> outs;                         ///< all but what was sent
    std::vector<std::string> sent;

    std::mutex       lock;
    std::deque<std::pair<int, WireEvent>> events;
    std::map<int, std::jthread> wires;

    Person(std::string name, const fs::path& root) : nick(std::move(name)), home(root / nick) {
        fs::create_directories(home);
        options.folder = home.string();
        options.offers = Options::Offers::save;
        options.auto_chat = true;
        options.timeout = 10s;
        options.stall = 10s;
        apply();
        list.server(home_net, "127.0.0.1");
        list.own_host(home_net, "127.0.0.1");
    }
    void apply() { list.options(options); }

    void step(Person* other) {
        std::deque<std::pair<int, WireEvent>> got;
        {
            const std::lock_guard hold{lock};
            got.swap(events);
        }
        for (auto& [id, e] : got) list.on_wire(id, std::move(e));
        for (auto& out : list.take_outs()) {
            if (auto* s = std::get_if<Send>(&out)) {
                sent.push_back(s->words);
                if (other && s->nick == other->nick) other->list.request(tab, nick, std::string_view{s->words}.substr(4));
            } else {
                outs.push_back(std::move(out));
            }
        }
        std::set<int> up;
        for (auto& line : list.lines()) {
            up.insert(line.id);
            if (wires.contains(line.id)) continue;
            wires.emplace(line.id, [this, l = std::move(line)](std::stop_token stop) {
                run_wire(l.options, l.control, stop, [&](WireEvent e) {
                    const std::lock_guard hold{lock};
                    events.emplace_back(l.id, std::move(e));
                });
            });
        }
        std::erase_if(wires, [&](const auto& w) { return !up.contains(w.first); });
    }

    [[nodiscard]] bool told(std::string_view event) const {
        return std::ranges::any_of(outs, [&](const Out& o) { const auto* t = std::get_if<Tell>(&o); return t && t->event == event; });
    }
    [[nodiscard]] std::vector<std::string> heard(bool own = false) const {
        std::vector<std::string> all;
        for (const auto& o : outs)
            if (const auto* s = std::get_if<Spoken>(&o); s && s->own == own) all.push_back(s->text);
        return all;
    }
    [[nodiscard]] State state(std::size_t i = 0) const { return i < list.items().size() ? list.items()[i].state : State::waiting; }
    [[nodiscard]] bool all(State s) const { return !list.items().empty() && std::ranges::all_of(list.items(), [&](const Item& i) { return i.state == s; }); }
};

/// Both go on until `done`. False: it never was.
static bool until(Person& a, Person& b, const std::function<bool()>& done, std::chrono::milliseconds most = 15s) {
    for (const auto end = std::chrono::steady_clock::now() + most; std::chrono::steady_clock::now() < end;) {
        a.step(&b);
        b.step(&a);
        if (done()) return true;
        std::this_thread::sleep_for(1ms);
    }
    return false;
}

static std::string bytes(std::size_t n, unsigned seed = 1) {
    std::string s(n, '\0');
    for (auto& c : s) c = static_cast<char>((seed = seed * 1103515245 + 12345) >> 16);
    return s;
}
static std::string read(const fs::path& p) {
    std::ifstream in{p, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, {}};
}
static fs::path write(const fs::path& p, std::string_view text) {
    std::ofstream{p, std::ios::binary} << text;
    return p;
}

struct Root {
    fs::path path;
    Root() {
        static int n = 0;
        path = fs::temp_directory_path() / ("nx-dcc-" + std::to_string(::getpid()) + "-" + std::to_string(++n));
        fs::create_directories(path);
    }
    ~Root() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

/// A stranger's end of a connection, without our manners.
struct Raw {
    int           fd = ::socket(AF_INET, SOCK_STREAM, 0);
    std::uint16_t port = 0;
    Raw() {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a);
        ::listen(fd, 4);
        socklen_t length = sizeof a;
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &length);
        port = ntohs(a.sin_port);
    }
    ~Raw() { ::close(fd); }
};

// ── words ───────────────────────────────────────────────────────────────

static void names() {
    CHECK(safe_name("photo.jpg") == "photo.jpg");
    CHECK(safe_name("../../etc/passwd") == "passwd");
    CHECK(safe_name("C:\\Windows\\evil.exe") == "evil.exe");
    CHECK(safe_name("/") == "file" && safe_name("") == "file" && safe_name("..") == "file");
    CHECK(safe_name(".bashrc") == "bashrc");
    CHECK(safe_name(" . .x ") == "x");
    CHECK(safe_name("a\nb\x1b[31mc\x7f") == "ab[31mc");
    CHECK(safe_name(std::string_view{"a\0b", 3}) == "ab");
    CHECK(safe_name("photo\u202egpj.exe") == "photogpj.exe");
    CHECK(safe_name("\xff\xfe.txt") == "__.txt");
    CHECK(safe_name("é ü.txt") == "é ü.txt");
    const auto longest = safe_name(std::string(5000, 'x') + ".tar");
    CHECK(longest.size() == 200 && longest.ends_with(".tar"));
    std::string wide;
    for (int i = 0; i < 300; ++i) wide += "é";
    CHECK(safe_name(wide).size() == 200 && safe_name(wide + "x").ends_with("é"));
    CHECK(numbered("a.tar", 2) == "a (2).tar" && numbered("a", 3) == "a (3)" && numbered(".a", 2) == ".a (2)");
}

static void addresses() {
    CHECK(read_address("2130706433") == "127.0.0.1");
    CHECK(read_address("127.0.0.1") == "127.0.0.1");
    CHECK(read_address("2001:db8::1") == "2001:db8::1");
    CHECK(read_address("::ffff:192.0.2.1") == "192.0.2.1");
    CHECK(!read_address("example.org") && !read_address("4294967296") && !read_address("") && !read_address("-1"));
    CHECK(write_address("192.0.2.1") == "3221225985" && write_address("2001:db8::1") == "2001:db8::1");
    for (const auto* a : {"10.1.2.3", "127.0.0.1", "172.16.0.1", "172.31.255.255", "192.168.1.1", "169.254.1.1", "100.64.0.1", "::1", "fe80::1", "fd00::1"})
        CHECK(is_private(a));
    for (const auto* a : {"192.0.2.1", "172.32.0.1", "11.0.0.1", "8.8.8.8", "2001:db8::1", ""}) CHECK(!is_private(a));
    CHECK(!can_connect("0.0.0.0") && !can_connect("0.0.0.199") && !can_connect("224.0.0.1") && !can_connect("255.255.255.255"));
    CHECK(!can_connect("::") && !can_connect("ff02::1") && can_connect("192.0.2.1") && can_connect("2001:db8::1"));
}

static void requests() {
    const auto same = [](std::string_view words) {
        const auto r = parse_request(words);
        return r && write_request(*r) == "DCC " + std::string{words};
    };
    CHECK(same("SEND photo.jpg 3221225985 4000 1234"));
    CHECK(same("SEND \"my photo.jpg\" 3221225985 4000 5000000000"));
    CHECK(same("SEND photo.jpg 199 0 1234 77"));
    CHECK(same("SEND photo.jpg 2001:db8::1 4000 1234"));
    CHECK(same("RESUME photo.jpg 4000 100") && same("ACCEPT photo.jpg 0 100 77"));
    CHECK(same("CHAT chat 3221225985 4000") && same("CHAT chat 199 0 12"));
    CHECK(parse_request("send x 3221225985 4000 1")->type == Request::Type::send);
    for (const auto* bad : {"", "SEND", "SEND x", "SEND x 1 2", "SEND x 3221225985 70000 1", "SEND x 3221225985 4000 -1",
                            "SEND x 3221225985 4000 99999999999999999999", "SEND x 3221225985 4000 9223372036854775808", "SEND x host.example 4000 1",
                            "SEND x 0 4000 1", "SEND x 3221225985 0 1", "SEND \"x 3221225985 4000 1", "SEND \"\" 3221225985 4000 1", "CHAT chat", "XMIT x 1 2 3"})
        CHECK(!parse_request(bad));
    CHECK(write_request({Request::Type::send, "a \"b\"", "192.0.2.1", 1, 2, ""}) == "DCC SEND \"a _b_\" 3221225985 1 2");
}

static void counters() {
    constexpr std::uint64_t gb = 1ull << 30;
    static_assert(unwrap_ack(0, 1024) == 1024);
    static_assert(unwrap_ack(4 * gb - 10, 20) == 4 * gb + 20);
    static_assert(unwrap_ack(4 * gb, 0) == 4 * gb);
    static_assert(unwrap_ack(9 * gb, static_cast<std::uint32_t>(9 * gb + 5)) == 9 * gb + 5);
    std::uint64_t at = 0;                          // 20 GB, a block at a time
    for (std::uint64_t sent = 0; sent < 20 * gb; at = unwrap_ack(at, static_cast<std::uint32_t>(sent += 64 << 20))) CHECK(at == sent);
    CHECK(at == 20 * gb);

    const Throttle t{1000};
    const auto start = std::chrono::steady_clock::now();
    CHECK(t.take(5000, start) == 250);             // what a pause may save up
    CHECK(t.take(5000, start) == 0);
    CHECK(t.take(5000, start + 100ms) == 100);
    t.give_back(50);
    CHECK(t.take(5000, start + 100ms) == 50);
    t.limit(0);
    CHECK(t.take(5000, start + 100ms) == 5000);
}

// ── the list ────────────────────────────────────────────────────────────

static void offers() {
    const Root root;
    Person a{"alice", root.path};
    const auto last = [&] { return a.list.items().back(); };
    a.options.offers = Options::Offers::ask;
    a.options.auto_chat = false;
    a.apply();
    a.list.server(home_net, "192.0.2.7");

    a.list.request(tab, "bob", "SEND ../x.txt 3221225985 4000 10");
    a.step(nullptr);
    CHECK(a.list.items().size() == 1 && last().file == "x.txt" && last().state == State::waiting && last().peer == "192.0.2.1");
    CHECK(a.told("DCC SEND Offer") && a.list.lines().empty());
    CHECK(std::ranges::count_if(a.outs, [](const Out& o) { return std::holds_alternative<Ask>(o); }) == 1);
    a.list.request(tab, "bob", "SEND ../x.txt 3221225985 4000 10");
    CHECK(a.list.items().size() == 1);             // said twice

    a.list.request(tab, "bob", "SEND nonsense");
    a.step(nullptr);
    CHECK(a.told("DCC Malformed") && a.list.items().size() == 1);

    // saved without asking, but not from an address in here
    a.options.offers = Options::Offers::save;
    a.apply();
    a.outs.clear();
    a.list.request(tab, "bob", "SEND y.txt 3232235777 4000 10");
    CHECK(last().state == State::waiting && a.list.lines().empty());
    a.step(nullptr);
    CHECK(std::ranges::any_of(a.outs, [](const Out& o) { const auto* q = std::get_if<Ask>(&o); return q && q->question.contains("192.168.1.1"); }));
    a.list.server(home_net, "192.168.1.5");             // the server is in here too
    a.list.request(tab, "bob", "SEND z.txt 3232235777 4000 10");
    CHECK(last().state == State::connecting && a.list.lines().size() == 1);
    a.list.abort(last().id);
    CHECK(last().state == State::aborted && a.list.lines().empty());

    a.options.offers = Options::Offers::listed;
    a.apply();
    for (int i = 0; i < 50; ++i) a.list.request(tab, "mallory", "SEND f" + std::to_string(i) + " 3221225985 4000 10");
    CHECK(std::ranges::count(a.list.items(), std::string{"mallory"}, &Item::nick) == 8 && last().file == "f49");
    a.list.clear();
    CHECK(std::ranges::none_of(a.list.items(), &Item::ended));

    a.list.renamed(home_net, "Mallory", "mal");
    CHECK(last().nick == "mal");
    a.list.renamed(home_net, "mal", "mallory");
    CHECK(a.list.command(tab, "get mallory f49") && last().state == State::connecting);
    CHECK(a.list.command(tab, "close get mallory f49") && last().state == State::aborted);
    CHECK(!a.list.command(tab, "close") && !a.list.command(tab, "close it bob") && !a.list.command(tab, "send") && !a.list.command(tab, "dance"));
    CHECK(!a.list.command(tab, "send -maxcps=lots bob x"));
    a.outs.clear();
    CHECK(a.list.command(tab, "get nobody") && a.list.command(tab, "send bob") && a.list.command(tab, "list"));
    a.step(nullptr);
    CHECK(a.told("No DCC") && a.told("DCC Header"));
    CHECK(std::ranges::any_of(a.outs, [](const Out& o) { const auto* c = std::get_if<Choose>(&o); return c && c->command == "dcc send bob"; }));

    // through a proxy nobody can come to us
    a.options.proxy = {net::Proxy::Kind::socks5, "127.0.0.1", 1, "", ""};
    a.apply();
    a.list.request(tab, "bob", "SEND p.txt 199 0 10 5");
    a.list.accept(last().id);
    CHECK(last().state == State::failed);
    const auto file = write(a.home / "mine.txt", "mine");
    CHECK(a.list.command(tab, "send bob " + file.string()) && last().wire.reach == WireOptions::Reach::answer);
}

// ── files, for real ─────────────────────────────────────────────────────

static void send_one(std::string_view command, std::size_t size, bool fast) {
    const Root root;
    Person a{"alice", root.path}, b{"bob", root.path};
    a.options.fast_send = fast;
    a.apply();
    const auto data = bytes(size);
    const auto file = write(root.path / "my photo.jpg", data);
    CHECK(a.list.command(tab, std::string{command} + " bob " + file.string()));
    CHECK(until(a, b, [&] { return a.all(State::done) && b.all(State::done); }));
    CHECK(read(b.home / "my photo.jpg") == data);
    CHECK(a.told("DCC Offer") && a.told("DCC SEND Connect") && a.told("DCC SEND Complete"));
    CHECK(b.told("DCC SEND Offer") && b.told("DCC RECV Connect") && b.told("DCC RECV Complete"));
    CHECK(a.list.items().size() == 1 && b.list.items().size() == 1);
    CHECK(b.list.items()[0].pos == size && a.list.items()[0].pos == size);
    struct stat s{};
    CHECK(::stat((b.home / "my photo.jpg").c_str(), &s) == 0 && (s.st_mode & 0777) == 0600);
    CHECK(std::distance(fs::directory_iterator{b.home}, fs::directory_iterator{}) == 1);   // no .part left
}

static void files() {
    send_one("send", 3'000'000, true);
    send_one("send", 20'000, false);
    send_one("send", 0, true);
    send_one("psend", 3'000'000, true);
    send_one("psend", 0, false);
}

static void same_name() {
    const Root root;
    Person a{"alice", root.path}, b{"bob", root.path};
    b.options.done_folder = (root.path / "done").string();
    b.apply();
    fs::create_directories(root.path / "done");
    write(root.path / "done" / "x.txt", "precious");
    const auto file = write(root.path / "x.txt", "new");
    CHECK(a.list.command(tab, "send bob " + file.string()));
    CHECK(until(a, b, [&] { return b.all(State::done); }));
    CHECK(read(root.path / "done" / "x.txt") == "precious" && read(root.path / "done" / "x (2).txt") == "new" && b.told("DCC Rename"));
    // a link that's in the way isn't followed
    fs::create_symlink(root.path / "victim", b.home / "y.txt.3.part");
    const auto other = write(root.path / "y.txt", "new");
    CHECK(a.list.command(tab, "send bob " + other.string()));
    CHECK(until(a, b, [&] { return b.state(1) == State::failed; }));
    CHECK(!fs::exists(root.path / "victim") && b.told("DCC RECV File Open Error"));
}

static void resume(std::string_view command) {
    const Root root;
    Person a{"alice", root.path}, b{"bob", root.path};
    const auto data = bytes(1'000'000);
    const auto file = write(root.path / "big.bin", data);
    write(b.home / "big.bin.1000000.part", data.substr(0, 600'000));
    CHECK(a.list.command(tab, std::string{command} + " bob " + file.string()));
    CHECK(until(a, b, [&] { return a.all(State::done) && b.all(State::done); }));
    CHECK(read(b.home / "big.bin") == data && a.told("DCC RESUME Request"));
    CHECK(std::ranges::any_of(b.sent, [](const auto& s) { return s.starts_with("DCC RESUME big.bin ") && s.contains(" 600000"); }));
}

static void abort_and_go_on() {
    const Root root;
    Person a{"alice", root.path}, b{"bob", root.path};
    const auto data = bytes(400'000);
    const auto file = write(root.path / "slow.bin", data);
    const auto began = std::chrono::steady_clock::now();
    CHECK(a.list.command(tab, "send -maxcps=200000 bob " + file.string()));
    CHECK(until(a, b, [&] { return b.state() == State::active && b.list.items()[0].pos > 20'000; }));
    // a second's worth may go out at once
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    CHECK(static_cast<double>(b.list.items()[0].pos) <= 200'000 * (seconds + 1));
    b.list.abort(b.list.items()[0].id);
    CHECK(until(a, b, [&] { return a.state() == State::failed; }));
    CHECK(b.state() == State::aborted && b.told("DCC RECV Abort") && a.told("DCC SEND Failed"));
    CHECK(!fs::exists(b.home / "slow.bin") && fs::file_size(b.home / "slow.bin.400000.part") > 0);
    CHECK(a.list.command(tab, "send bob " + file.string()));
    CHECK(until(a, b, [&] { return a.state(1) == State::done && b.state(1) == State::done; }));
    CHECK(read(b.home / "slow.bin") == data && a.told("DCC RESUME Request"));
}

static void hostile() {
    const Root root;
    Person a{"alice", root.path}, b{"bob", root.path};
    b.options.stall = 1s;
    b.apply();
    // more than was announced: not a byte of it is kept
    const Raw liar;
    std::jthread more{[&] {
        const int fd = ::accept(liar.fd, nullptr, nullptr);
        const auto flood = bytes(500'000);
        (void)!::send(fd, flood.data(), flood.size(), 0);
        ::close(fd);
    }};
    b.list.request(tab, "mallory", "SEND ../../.profile 2130706433 " + std::to_string(liar.port) + " 1000");
    CHECK(until(a, b, [&] { return b.all(State::done); }));
    CHECK(read(b.home / "profile") == bytes(500'000).substr(0, 1000));
    more.join();
    // less, and then nothing
    std::jthread less{[&] {
        const int fd = ::accept(liar.fd, nullptr, nullptr);
        (void)!::send(fd, "abc", 3, 0);
        char c[64];
        while (::recv(fd, c, sizeof c, 0) > 0) {}
        ::close(fd);
    }};
    b.list.request(tab, "mallory", "SEND short 2130706433 " + std::to_string(liar.port) + " 1000");
    CHECK(until(a, b, [&] { return b.state(1) == State::failed; }));
    CHECK(b.told("DCC Stall") && !fs::exists(b.home / "short"));
    less.join();

    // they say yes to going on from the middle when we've begun from the start
    b.options.timeout = 1s;
    b.options.stall = 10s;
    b.apply();
    write(b.home / "late.1000.part", bytes(400));
    std::atomic<bool> begun = false;
    std::atomic<int> agreed = 0;
    std::jthread late{[&] {
        const int fd = ::accept(liar.fd, nullptr, nullptr);
        begun = true;
        while (!agreed) std::this_thread::yield();
        const auto end = bytes(1000).substr(400);
        (void)!::send(fd, end.data(), end.size(), MSG_NOSIGNAL);
        ::close(fd);
    }};
    b.list.request(tab, "mallory", "SEND late 2130706433 " + std::to_string(liar.port) + " 1000");
    CHECK(until(a, b, [&] { return begun && b.state(2) == State::active; }));
    b.list.request(tab, "mallory", "ACCEPT late " + std::to_string(liar.port) + " 400");
    agreed = 1;
    CHECK(until(a, b, [&] { return b.state(2) == State::failed; }));
    CHECK(!fs::exists(b.home / "late") && (!fs::exists(b.home / "late.1000.part") || fs::file_size(b.home / "late.1000.part") == 0));

    // "come to me, at 127.0.0.1", from someone out there
    a.list.server(home_net, "192.0.2.7");
    a.list.own_host(home_net, "192.0.2.8");
    const auto file = write(root.path / "mine.txt", "mine");
    CHECK(a.list.command(tab, "psend mallory " + file.string()));
    CHECK(until(a, b, [&] { return !a.list.items().back().request.token.empty(); }) && a.list.items().back().state == State::waiting);
    a.list.request(tab, "mallory", "SEND mine.txt 2130706433 " + std::to_string(liar.port) + " 4 " + a.list.items().back().request.token);
    CHECK(a.list.items().back().state == State::failed);
}

static void nobody_comes() {
    const Root root;
    Person a{"alice", root.path}, b{"bob", root.path};
    a.options.timeout = 1s;
    a.apply();
    const auto file = write(root.path / "x.txt", "x");
    CHECK(a.list.command(tab, "send carol " + file.string()) && a.list.command(tab, "psend carol " + file.string()));
    CHECK(a.list.command(tab, "send carol " + (root.path / "none").string()));
    CHECK(until(a, b, [&] { return a.all(State::failed); }));
    CHECK(a.told("DCC Timeout") && a.told("DCC SEND Failed"));
    // a port nobody listens on
    std::uint16_t closed = 0;
    { closed = Raw{}.port; }
    b.list.request(tab, "carol", "SEND x 2130706433 " + std::to_string(closed) + " 10");
    CHECK(until(a, b, [&] { return b.all(State::failed); }));
    CHECK(b.told("DCC Conection Failed") && fs::is_empty(b.home));
}

// ── chats ───────────────────────────────────────────────────────────────

static void chats(std::string_view command) {
    const Root root;
    Person a{"alice", root.path}, b{"bob", root.path};
    CHECK(!a.list.chat_line(home_net, "bob", "hello?"));
    CHECK(a.list.command(tab, std::string{command} + " bob"));
    CHECK(until(a, b, [&] { return a.all(State::active) && b.all(State::active); }));
    CHECK(a.told("DCC CHAT Offering") && b.told("DCC CHAT Offer") && a.told("DCC CHAT Connect") && b.told("DCC CHAT Connect"));
    CHECK(a.list.chat_line(home_net, "BOB", "hello") && a.list.chat_line(home_net, "bob", "\x01" "ACTION waves\x01") && b.list.chat_line(home_net, "alice", "hi é"));
    CHECK(until(a, b, [&] { return b.heard().size() == 2 && a.heard().size() == 1; }));
    CHECK((b.heard() == std::vector<std::string>{"hello", "\x01" "ACTION waves\x01"}) && a.heard()[0] == "hi é" && a.heard(true).size() == 2);
    CHECK(a.list.command(tab, "close chat bob"));
    CHECK(until(a, b, [&] { return b.all(State::failed); }));
    CHECK(a.told("DCC CHAT Abort") && b.told("DCC CHAT Failed") && a.list.lines().empty() && b.list.lines().empty());
}

int main() {
    std::signal(SIGPIPE, SIG_IGN);
    names();
    addresses();
    requests();
    counters();
    offers();
    files();
    same_name();
    resume("send");
    resume("psend");
    abort_and_go_on();
    hostile();
    nobody_comes();
    chats("chat");
    chats("pchat");
    if (!failures) std::puts("dcc: ok");
    return failures != 0;
}
