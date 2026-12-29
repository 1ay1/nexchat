// SPDX-License-Identifier: MIT
// The wire by itself, and a real dbus-daemon of our own if there's one to run.

#include "stream.hpp"

#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <random>
#include <thread>

#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace nx::dbus;
using namespace std::chrono_literals;
using namespace std::string_literals;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x)))

static bool same(const Value& a, const Value& b) {
    if (a.type != b.type || a.number != b.number || a.real != b.real || a.text != b.text || a.items.size() != b.items.size()) return false;
    for (std::size_t i = 0; i < a.items.size(); ++i) if (!same(a.items[i], b.items[i])) return false;
    return true;
}

static Message full() {
    Message m = call("org.example.There", "/org/example/Thing", "org.example.Iface", "Do", {
        number('y', 255), boolean(true), number('n', -2), number('q', 65535), i32(-70000), u32(4000000000u),
        number('x', -5'000'000'000), number('t', 5'000'000'000), real(-0.25), str("grüße"), path("/a/b_1"),
        Value{.type = "g", .text = "a{sv}(ii)"}, number('h', 3), bytes("\0\1\2"s), strings({"one", "", "three"}),
        array("(iiay)", {structure({i32(1), i32(1), bytes("abcd")}), structure({i32(2), i32(2), bytes("")})}), array("(sv)"),
        variant(variant(str("deep"))), dict({{"a", str("b")}, {"n", number('t', 7)}, {"more", dict({{"x", boolean(false)}})}}),
    });
    m.serial = 77;
    return m;
}

static void round_trips() {
    const auto m = full();
    const auto bytes_of = write_message(m);
    CHECK(bytes_of.has_value());
    CHECK(message_size(*bytes_of) == bytes_of->size());
    const auto back = read_message(*bytes_of);
    CHECK(back.has_value());
    if (!back) return;
    CHECK(back->serial == 77 && back->member == "Do" && back->path == m.path && back->interface == m.interface && back->destination == m.destination);
    CHECK(back->signature() == m.signature() && back->body.size() == m.body.size());
    for (std::size_t i = 0; i < std::min(m.body.size(), back->body.size()); ++i) CHECK(same(m.body[i], back->body[i]));
    const auto& d = back->body.back();
    CHECK(d.find("a") && d.find("a")->text == "b" && d.find("n")->number == 7 && !d.find("none"));

    auto no = reply(*back, {str("x")});
    CHECK(no.reply_to == 77);
    no.serial = 1;
    CHECK(read_message(*write_message(no))->reply_to == 77);
}

/// By the specification's own rules, byte for byte: the other end isn't us.
static void known_bytes() {
    Message m = signal("/a", "b.c", "D", {boolean(true), array("t", {number('t', 1)})});
    m.serial = 1;
    const auto want = "l\4\1\1" "\20\0\0\0" "\1\0\0\0" "\71\0\0\0"
                      "\1\1o\0" "\2\0\0\0" "/a\0" "\0\0\0\0\0"
                      "\2\1s\0" "\3\0\0\0" "b.c\0" "\0\0\0\0"
                      "\3\1s\0" "\1\0\0\0" "D\0" "\0\0\0\0\0\0"
                      "\10\1g\0" "\3bat\0" "\0\0\0\0\0\0\0"
                      "\1\0\0\0" "\10\0\0\0" "\1\0\0\0\0\0\0\0"s;
    CHECK(write_message(m) == want);

    // the other byte order
    const auto big = "B\2\1\1\0\0\0\4\0\0\0\5\0\0\0\17\5\1u\0\0\0\0\11\10\1g\0\1i\0\0\377\377\377\376"s;
    const auto m2 = read_message(big);
    CHECK(m2 && m2->serial == 5 && m2->reply_to == 9 && m2->arg(0, "i") && m2->arg(0, "i")->number == -2);
}

static void refuses() {
    CHECK(valid_signature("") && valid_signature("a{s(iv)}aai") && !valid_signature("a") && !valid_signature("{sv}"));
    CHECK(!valid_signature("()") && !valid_signature("(i") && !valid_signature("a{vs}") && !valid_signature("z"));
    CHECK(!valid_signature(std::string(200, 'a') + "i") && !valid_signature(std::string(256, 'i')));
    CHECK(valid_path("/") && !valid_path("") && !valid_path("a") && !valid_path("/a/") && !valid_path("/a//b") && !valid_path("/a-b"));

    auto m = call("a.b", "/", "a.b", "C", {array("s", {i32(1)})});
    m.serial = 1;
    CHECK(!write_message(m));
    m.body = {str("bad \xff\0 text"s)};
    const auto mended = read_message(*write_message(m));
    CHECK(mended && mended->text(0) == "bad \uFFFD\uFFFD text");
    m.body = {bytes(std::string(max_message, 'x'))};
    CHECK(!write_message(m));

    CHECK(!message_size("short"));
    CHECK(!message_size("l\1\0\1\0\0\0\177\1\0\0\0\0\0\0\0"s));
    CHECK(!message_size("l\1\0\1\0\0\0\0\1\0\0\0\377\377\377\377"s));
    CHECK(!message_size("GET / HTTP/1.1\r\n"));

    // cut short anywhere, or with anything in it changed: an answer or an error, never more
    const auto good = *write_message(full());
    for (std::size_t n = 0; n < good.size(); ++n) CHECK(!read_message(std::string_view{good}.substr(0, n)));
    std::mt19937 random{7};
    for (int i = 0; i < 200'000; ++i) {
        auto bad = good;
        for (int k = 0; k < 1 + i % 4; ++k) bad[random() % bad.size()] = static_cast<char>(random());
        if (const auto read = read_message(bad)) (void)read->signature();
    }
}

static void answers() {
    const Interface object[] = {{"a.Thing", "  <method name=\"Go\"/>\n", {{"Name", str("x")}, {"Count", i32(3)}}}};
    const auto ask = [&](std::string interface, std::string member, std::vector<Value> body) {
        auto m = call("us", "/thing", std::move(interface), std::move(member), std::move(body));
        m.serial = 9, m.sender = ":1.1";
        return answer(m, object);
    };
    const std::string properties = "org.freedesktop.DBus.Properties";
    const auto one = ask(properties, "Get", {str("a.Thing"), str("Count")});
    CHECK(one && one->reply_to == 9 && one->destination == ":1.1" && one->body[0].bare().number == 3);
    const auto all = ask(properties, "GetAll", {str("a.Thing")});
    CHECK(all && all->body[0].find("Name")->text == "x");
    CHECK(ask(properties, "Get", {str("a.Thing"), str("No")})->type == Message::Type::error);
    CHECK(ask(properties, "Get", {})->type == Message::Type::error);
    CHECK(ask("org.freedesktop.DBus.Introspectable", "Introspect", {})->text(0).contains("<property name=\"Count\" type=\"i\""));
    CHECK(!ask("a.Thing", "Go", {}));
}

// ── a bus of our own ────────────────────────────────────────────────────

/// What run_bus says, for the test to wait for.
struct Heard {
    std::mutex              lock;
    std::condition_variable more;
    std::vector<BusEvent>   events;

    void add(BusEvent e) {
        const std::scoped_lock hold{lock};
        events.push_back(std::move(e));
        more.notify_all();
    }
    template <class F> std::optional<Message> message(F wanted) {
        std::unique_lock hold{lock};
        std::optional<Message> found;
        more.wait_for(hold, 10s, [&] {
            for (const auto& e : events)
                if (const auto* m = std::get_if<Message>(&e); m && wanted(*m)) return found = *m, true;
            return false;
        });
        return found;
    }
    template <class T> bool saw() {
        std::unique_lock hold{lock};
        return more.wait_for(hold, 10s, [&] { return std::ranges::any_of(events, [](const auto& e) { return std::holds_alternative<T>(e); }); });
    }
};

static void live() {
    std::string address, pid;
    if (std::FILE* p = ::popen("dbus-daemon --config-file='" NX_BUS_CONF "' --fork --print-address=1 --print-pid=1 2>/dev/null", "r")) {
        char line[512];
        if (std::fgets(line, sizeof line, p)) address = line;
        if (std::fgets(line, sizeof line, p)) pid = line;
        ::pclose(p);
    }
    if (address.empty() || pid.empty()) return (void)std::puts("no dbus-daemon: tried without one");
    address.pop_back();

    Bus bus;
    Heard heard;
    bus.send(add_match("type='signal',interface='org.example.Test'"));     // before there's a connection
    const auto asked = bus.send(request_name("org.example.Test"));
    std::jthread thread{[&](std::stop_token stop) { run_bus(address, bus, stop, [&](BusEvent e) { heard.add(std::move(e)); }); }};
    CHECK(heard.saw<Up>());
    const auto mine = heard.message([&](const Message& m) { return m.reply_to == asked; });
    CHECK(mine && mine->arg(0, "u") && mine->arg(0, "u")->number == 1);

    // somebody else calls us, and hears our signal
    const std::string big(300'000, 'x');
    std::jthread other{[&] {
        auto c = Connection::open("unix:path=/nowhere;" + address);
        CHECK(c && c->name().starts_with(":"));
        if (!c) return;
        const auto r = c->call(call("org.example.Test", "/org/example", "org.example.Test", "Echo", {str(big)}), 10s);
        CHECK(r && r->text(0) == big);
        const auto no = c->call(call("org.example.Test", "/org/example", "org.example.Test", "Nothing"), 10s);
        CHECK(!no && no.error().contains("UnknownMethod"));
        CHECK(!c->call(call("org.example.Nobody", "/", "a.b", "C"), 10s));
        auto shout = c->call(to_bus("GetNameOwner", {str("org.example.Test")}), 10s);
        CHECK(shout && shout->text(0).starts_with(":"));
    }};
    const auto echo = heard.message([](const Message& m) { return m.member == "Echo"; });
    CHECK(echo.has_value());
    if (echo) bus.send(reply(*echo, echo->body));
    const auto nothing = heard.message([](const Message& m) { return m.member == "Nothing"; });
    if (nothing) bus.send(unknown(*nothing));
    other.join();
    bus.send(signal("/org/example", "org.example.Test", "Done", {i32(4)}));
    const auto done = heard.message([](const Message& m) { return m.member == "Done"; });
    CHECK(done && done->arg(0, "i") && done->arg(0, "i")->number == 4);

    // it goes from under us
    ::kill(static_cast<pid_t>(std::atoi(pid.c_str())), SIGTERM);
    CHECK(heard.saw<Down>());
    thread.join();
    CHECK(bus.send(signal("/", "a.b", "C")) == 0);

    Heard none;
    run_bus("unix:abstract=nx-nobody-here", Bus{}, {}, [&](BusEvent e) { none.add(std::move(e)); });
    CHECK(none.events.size() == 1 && std::holds_alternative<Down>(none.events[0]));
}

/// What another program sends us, too long or garbled, isn't the end of the bus.
static void lets_past() {
    const auto path = std::filesystem::temp_directory_path() / ("nx-bus-" + std::to_string(::getpid()));
    sockaddr_un at{};
    at.sun_family = AF_UNIX;
    CHECK(path.string().size() < sizeof at.sun_path);
    path.string().copy(at.sun_path, sizeof at.sun_path - 1);
    const int door = ::socket(AF_UNIX, SOCK_STREAM, 0);
    CHECK(::bind(door, reinterpret_cast<const sockaddr*>(&at), sizeof at) == 0 && ::listen(door, 1) == 0);
    std::jthread server{[&] {
        const int fd = ::accept(door, nullptr, nullptr);
        const auto hear = [&](std::string_view until) {
            std::string all;
            char part[512];
            while (!all.contains(until)) {
                const auto n = ::recv(fd, part, sizeof part, 0);
                if (n <= 0) return;
                all.append(part, static_cast<std::size_t>(n));
            }
        };
        const auto say = [&](std::string_view s) {
            while (!s.empty()) {
                const auto n = ::send(fd, s.data(), s.size(), MSG_NOSIGNAL);
                if (n <= 0) return;
                s.remove_prefix(static_cast<std::size_t>(n));
            }
        };
        hear("\r\n");
        say("OK 1234\r\n");
        hear("Hello");
        Message hello;
        hello.serial = 1;
        auto welcome = reply(hello, {str(":1.7")});
        welcome.serial = 1;
        say(*write_message(welcome));
        auto last = signal("/a", "b.c", "After", {i32(4)});
        last.serial = 2;
        const auto good = *write_message(last);
        auto garbled = good;
        garbled[8] = garbled[9] = garbled[10] = garbled[11] = '\0';      // no serial
        // 5 MB of body, and no fields
        say("l\4\1\1" "\0\0\120\0" "\1\0\0\0" "\0\0\0\0"s + std::string(5u << 20, 'x') + garbled + good);
        hear("never");       // until they hang up
        ::close(fd);
    }};
    Heard heard;
    {
        std::jthread thread{[&](std::stop_token stop) { run_bus("unix:path=" + path.string(), Bus{}, stop, [&](BusEvent e) { heard.add(std::move(e)); }); }};
        CHECK(heard.message([](const Message& m) { return m.member == "After"; }));
        const std::scoped_lock hold{heard.lock};
        CHECK(std::ranges::none_of(heard.events, [](const auto& e) { return std::holds_alternative<Down>(e); }));
    }
    ::close(door);
    std::filesystem::remove(path);
}

int main() {
    round_trips();
    known_bytes();
    refuses();
    answers();
    lets_past();
    live();
    if (failures) return std::fprintf(stderr, "%d failed\n", failures), 1;
    std::puts("dbus: ok");
}
