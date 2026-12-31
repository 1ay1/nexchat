// SPDX-License-Identifier: MIT
// nx::app::Core the way a UI has it: as the child of a jaal program, with real
// files and a real connection to a server in this process.
#include "core.hpp"
#include "link_command.hpp"

#include <atomic>
#include <csignal>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <thread>

#include <jaal/host/headless.hpp>

#ifdef NX_BUS_CONF
#include "../keyring/fake.hpp"
#endif

#include <netinet/in.h>
#include <sys/time.h>
#include <unistd.h>

using namespace nx;
using namespace std::chrono_literals;
using app::Core;
namespace ev = client::happened;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x)))

/// Lets one person in and echoes what they say.
struct Server {
    int           listener = ::socket(AF_INET, SOCK_STREAM, 0);
    std::uint16_t port = 0;
    std::atomic<std::uint16_t> theirs = 0;   ///< the port they come from
    std::mutex    lock;
    std::string   lines;
    std::jthread  thread;

    Server() {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::bind(listener, reinterpret_cast<sockaddr*>(&a), sizeof a);
        ::listen(listener, 4);
        socklen_t length = sizeof a;
        ::getsockname(listener, reinterpret_cast<sockaddr*>(&a), &length);
        port = ntohs(a.sin_port);
        const timeval limit{10, 0};
        setsockopt(listener, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
        thread = std::jthread([this, limit] {
            sockaddr_in from{};
            socklen_t size = sizeof from;
            const int fd = ::accept(listener, reinterpret_cast<sockaddr*>(&from), &size);
            if (fd < 0) return;
            theirs = ntohs(from.sin_port);
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
            serve(fd);
            ::close(fd);
        });
    }
    ~Server() {
        thread.join();
        ::close(listener);
    }
    bool heard(std::string_view line) {
        const std::scoped_lock hold{lock};
        return lines.contains(line);
    }
    void serve(int fd) {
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
                {
                    const std::scoped_lock hold{lock};
                    lines += line + "\n";
                }
                if (line.starts_with("CAP LS")) say(":t CAP * LS :echo-message");
                if (line.starts_with("CAP REQ")) say(":t CAP * ACK :echo-message");
                if (line == "CAP END") say(":t 001 me :Hi"), say(":t 422 me :No MOTD");
                if (line.starts_with("JOIN #c")) {
                    say(":me!m@h JOIN #c"), say(":t 353 me = #c :me @op troll"), say(":t 366 me #c :End");
                }
                if (line.starts_with("PRIVMSG #c ")) {
                    say(":troll!t@bad.example PRIVMSG #c :spam");
                    say(":me!m@h " + line);
                }
                if (line.starts_with("PRIVMSG NickServ ")) say(":me!m@h " + line);
                if (line.starts_with("QUIT")) return;
            }
        }
    }
};

/// A UI with nothing to draw.
struct Ui {
    struct ToCore   { Core::Msg msg; };
    struct FromCore { Core::Out out; };
    using Msg = std::variant<ToCore, FromCore>;
    using Cmd = jaal::Cmd<Msg>;
    using Sub = jaal::Sub<Msg>;
    using C = jaal::child<Core, Ui, ToCore, FromCore>;

    struct Model {
        Core::Model core;
        std::vector<client::Hub::NetEvent> events;
        std::vector<std::string> commands, trouble, raw;
        bool ready = false, gone = false;
        std::size_t replayed = 0;
    };
    static Cmd init(Model&) { return {}; }
    static Cmd update(Model& m, ToCore c) { return C::update(m.core, std::move(c)); }
    static Cmd update(Model& m, FromCore f) {
        std::visit([&]<class T>(T& o) {
            if constexpr (std::is_same_v<T, Core::Ready>) m.ready = true;
            if constexpr (std::is_same_v<T, Core::Gone>) m.gone = true;
            if constexpr (std::is_same_v<T, Core::Replay>) m.replayed += o.lines.size();
            if constexpr (std::is_same_v<T, Core::Command>) m.commands.push_back(o.name + " " + o.args);
            if constexpr (std::is_same_v<T, Core::Trouble>) m.trouble.push_back(o.text);
            if constexpr (std::is_same_v<T, Core::Raw>)
                for (auto& line : o.lines) m.raw.push_back((o.sent ? "> " : "< ") + line);
            if constexpr (std::is_same_v<T, Core::Happened>)
                for (auto& e : o.events) m.events.push_back(std::move(e));
        }, f.out);
        return {};
    }
    static Sub subscribe(const Model& m) { return C::subscribe(m.core); }
};

struct Run {
    jaal::headless<Ui> h;

    const Ui::Model& m() { return h.model(); }
    void tell(Core::Msg msg) { h.send(Ui::Msg{Ui::ToCore{std::move(msg)}}); }
    template <class F> bool until(F&& done) {
        for (const auto end = std::chrono::steady_clock::now() + 10s; std::chrono::steady_clock::now() < end;) {
            h.run_until_idle(20ms);
            if (done()) return true;
            h.advance(50ms);   // its clock is ours to move
        }
        return false;
    }
    bool told(std::string_view text) {
        for (const auto& e : m().events)
            if (const auto* t = std::get_if<ev::Told>(&e.event.what); t && t->text.contains(text)) return true;
        return false;
    }
    int said(std::string_view who, std::string_view text) {
        int n = 0;
        for (const auto& e : m().events)
            if (const auto* s = std::get_if<ev::Said>(&e.event.what)) n += s->who == who && s->text == text;
        return n;
    }
    std::optional<client::Tab> channel(std::string_view name) {
        for (const auto id : m().core.hub.networks())
            for (const auto& [buffer, b] : m().core.hub.network(id)->buffers())
                if (b.name == name && b.names_known) return client::Tab{id, buffer};
        return std::nullopt;
    }
};

static std::string file(const std::filesystem::path& dir, const char* name) { return store::read_file(dir / name).value_or("?"); }

static void a_session(const std::filesystem::path& dir) {
    Server server;
    (void)store::write_file(dir / "servlist.conf", "v=1\n\nN=Test\nI=me\nF=9\nS=127.0.0.1/" + std::to_string(server.port) +
                                                       "\nJ=#c\n\nN=Other\nF=3\nS=127.0.0.1/1\n\n");
    (void)store::write_file(dir / "hexchat.conf", "some_plugin_thing = 7\nirc_quit_reason = Later\n");

    Run r;
    r.tell(Core::Open{dir.string()});
    CHECK(r.until([&] { return r.m().ready; }));
    CHECK(r.m().core.networks.size() == 2 && r.m().trouble.empty());
    CHECK(r.until([&] { return r.channel("#c").has_value(); }));   // F=8: connected by itself
    const auto tab = r.channel("#c").value_or(client::Tab{});

    r.tell(Core::Input{tab, "hello"});
    CHECK(r.until([&] { return r.said("me", "hello") == 1; }));
    CHECK(r.said("troll", "spam") == 1);
    const auto raw = [&](std::string_view line) { return std::ranges::count(r.m().raw, line); };
    CHECK(raw("> PRIVMSG #c :hello") == 1 && raw("< :me!m@h PRIVMSG #c :hello") == 1);
    r.tell(Core::Input{tab, "/quote PRIVMSG NickServ :IDENTIFY sesame"});
    r.tell(Core::Input{tab, "/quote PRIVMSG NS :IDENTIFY sesame"});
    r.tell(Core::Input{tab, "/quote NICKSERV IDENTIFY sesame"});
    r.tell(Core::Input{tab, "/quote AUTH me sesame"});
    CHECK(r.until([&] { return raw("> AUTH me ***") == 1; }) && raw("> NICKSERV IDENTIFY ***") == 1 && raw("> PRIVMSG NS :IDENTIFY ***") == 1);
    CHECK(r.until([&] { return raw("< :me!m@h PRIVMSG NickServ :IDENTIFY ***") == 1; }) && raw("> PRIVMSG NickServ :IDENTIFY ***") == 1);
    r.tell(Core::Input{tab, "/quote BOUNCER CHANGENETWORK 1 nickname=me;pass=sesame;username=u"});
    r.tell(Core::Input{tab, "/quote PRIVMSG BouncerServ :sasl set-plain -network \"n\" \"me\" \"sesame\""});
    CHECK(r.until([&] { return raw("> PRIVMSG BouncerServ :sasl set-plain ***") == 1; }) &&
          raw("> BOUNCER CHANGENETWORK 1 nickname=me;pass=***;username=u") == 1);

    // ours, and saved
    r.tell(Core::Input{tab, "/ignore troll ALL"});
    r.tell(Core::Input{tab, "again"});
    CHECK(r.until([&] { return r.said("me", "again") == 1; }));
    CHECK(r.said("troll", "spam") == 1);
    r.tell(Core::Input{tab, "/ignore someone NOISE"});
    r.tell(Core::Input{tab, "/notify alice"});
    r.tell(Core::Input{tab, "/notify -n Other bob"});
    r.tell(Core::Input{tab, "/set away_timeout 5"});
    r.tell(Core::Input{tab, "/set away_timeout soon"});
    r.tell(Core::Input{tab, "/set -off away_track"});
    r.tell(Core::Input{tab, "/set no_such_thing 1"});
    r.tell(Core::Input{tab, "/wibble wobble"});
    r.tell(Core::Input{tab, "/load script.lua"});
    CHECK(r.until([&] { return !r.m().commands.empty() && r.m().commands.back() == "load script.lua"; }));
    CHECK(r.told("troll!*@*: PRIV NOTI CHAN CTCP INVI DCC") && r.told("no \"NOISE\""));
    CHECK(r.told("alice is on your friends list") && r.told("away_timeout is a number"));
    CHECK(r.told("no setting no_such_thing"));
    CHECK(r.m().core.prefs.number("away_timeout") == 5 && !r.m().core.prefs.on("away_track"));
    CHECK(r.m().core.prefs.number("net_ping_timeout") == 60);

    r.tell(Core::Input{tab, "/charset CP1251"});
    r.tell(Core::Input{tab, "При"});
    CHECK(r.until([&] { return r.said("me", "При") == 1; }) && server.heard("PRIVMSG #c :\xcf\xf0\xe8\n"));

    r.tell(Core::Quit{});
    CHECK(r.until([&] { return r.m().gone; }));
    CHECK(server.heard("PRIVMSG #c :again\n"));
    CHECK(r.until([&] { return server.heard("QUIT :Later\n"); }));

    // Gone means it's all on the disk
    const auto conf = file(dir, "hexchat.conf");
    CHECK(conf.contains("some_plugin_thing = 7\n") && conf.contains("away_timeout = 5\n") && conf.contains("away_track = 0\n"));
    CHECK(file(dir, "ignore.conf").contains("mask = troll!*@*\n"));
    CHECK(file(dir, "notify.conf") == "alice\nbob Other\n");
}

/// A file that's there and can't be read is said, and never written over.
static void unreadable(const std::filesystem::path& dir) {
    std::filesystem::create_directory(dir / "notify.conf");
    Run r;
    r.tell(Core::Open{dir.string(), false});
    CHECK(r.until([&] { return r.m().ready; }));
    CHECK(r.m().trouble.size() == 1 && r.m().trouble.front().starts_with("notify.conf: "));
    CHECK(r.m().core.hub.links().empty());
    CHECK(!r.m().core.prefs.text("irc_nick1").empty());
    r.tell(Core::Quit{});
    CHECK(r.until([&] { return r.m().gone; }));
    CHECK(std::filesystem::is_directory(dir / "notify.conf"));
}

/// What's kept is there the next time, and only what came since is asked for.
static void kept(const std::filesystem::path& dir) {
    CHECK(app::file_name("../Libera.Chat") == "_.._libera.chat" && app::file_name("#C[") == "#c{");
    const client::Time then{std::chrono::seconds{1'700'000'000}};
    CHECK(app::log_path("%n/%Y/%c.log", "100%n", "s", "#c", then) == "logs/100%n/2023/#c.log");
    const auto path = (dir / "scrollback/test/#c.txt").string();
    std::string lines;
    for (int i = 0; i < 9; ++i) lines += app::scrollback_line({{}, then + std::chrono::seconds{i}, "\x03" "18bob\x0f\tline " + std::to_string(i)});
    CHECK(app::append(path, lines).empty() && app::append(path, "T 17").empty());   // the last write was cut short
    CHECK(app::last_lines(dir.string()).at("scrollback/test/#c.txt") == then + 8s);
    const auto old = app::recall(path, 4);
    CHECK(old.size() == 4 && old.front().text == "\x03" "18bob\x0f\tline 5" && old.back().at == then + 8s);
    CHECK(app::recall(path, 100).size() == 4);

    Server server;
    (void)store::write_file(dir / "servlist.conf", "N=Test\nI=me\nF=8\nS=127.0.0.1/" + std::to_string(server.port) + "\nJ=#c\n\n");
    (void)store::write_file(dir / "commands.conf", "NAME hi\nCMD say hi %2, &3\n\nNAME say\nCMD say (&2)\n\n");
    (void)store::write_file(dir / "ctcpreply.conf", "NAME PAGE\nCMD say %s pages: &2\n\n");
    (void)store::write_file(dir / "chanopt.conf", "network = Test\nchannel = #other\ntext_strip = 1\nfuture = 3\n");
    Run r;
    r.tell(Core::Open{dir.string()});
    CHECK(r.until([&] { return r.channel("#c").has_value(); }));
    const auto tab = r.channel("#c").value_or(client::Tab{});
    CHECK(r.until([&] { return r.m().replayed == 4; }));
    r.tell(Core::Input{tab, "/hi alice and bob"});
    CHECK(r.until([&] { return r.said("me", "hi alice, and bob") == 1; }));
    r.tell(Core::Input{tab, "/hi"});                       // a word it needs isn't there
    r.tell(Core::Input{tab, "/timer -repeat 2 0.2 say tick"});
    CHECK(r.until([&] { return r.said("me", "(tick)") == 2; }));
    CHECK(r.m().core.timers.empty() && r.said("me", "hi , ") == 0);
    r.tell(Core::Input{tab, "/recv :bob!b@h PRIVMSG #c :\x01PAGE now or never\x01"});
    CHECK(r.until([&] { return r.said("me", "(bob pages: now or never)") == 1; }));
    r.tell(Core::Input{tab, "/exec -o read x; echo /got $x; echo; echo again >&2"});
    r.tell(Core::Input{tab, "/exec true"});
    r.tell(Core::Input{tab, "/execwrite -q it"});
    CHECK(r.until([&] { return r.said("me", "again") == 1; }));
    CHECK(r.said("me", "/got it") == 1 && r.told("still runs here"));
    CHECK(r.until([&] { return r.m().core.programs.empty(); }));
    r.tell(Core::Input{tab, "/exec sleep 600 | sleep 600"});
    r.tell(Core::Input{tab, "/execstop"});
    r.tell(Core::Input{tab, "/execkill"});
    CHECK(r.until([&] { return r.m().core.programs.empty(); }));
    r.tell(Core::Input{tab, "/execkill"});
    CHECK(r.until([&] { return r.told("Nothing runs here"); }));
    using app::TabOptions;
    CHECK(Core::tab_on(r.m().core, tab, TabOptions::logging, "irc_logging") == r.m().core.prefs.on("irc_logging"));
    r.tell(Core::Input{tab, "/chanopt text_logging on"});
    r.tell(Core::Input{tab, "/chanopt -quiet alert_beep off"});
    r.tell(Core::Input{tab, "/chanopt nonsense on"});
    r.tell(Core::Input{tab, "/addserver Newnet irc.new.test/6697"});
    r.tell(Core::Input{tab, "/addserver Newnet irc2.new.test/+6697"});
    CHECK(r.until([&] { return r.told("Added irc2.new.test/+6697 to Newnet"); }));
    CHECK(r.told("text_logging = on") && !r.told("alert_beep = off") && r.told("no channel option nonsense"));
    CHECK(Core::tab_on(r.m().core, tab, TabOptions::logging, "irc_logging") && !Core::tab_on(r.m().core, tab, TabOptions::alert_beep, "input_beep_hilight"));
    r.tell(Core::Keep{{{tab, then + 60s, "\x03" "18alice\x0f\tnew", false}, {tab, then + 61s, "bob\tfetched", true}}});
    r.tell(Core::Quit{});
    CHECK(r.until([&] { return r.m().gone; }));
    CHECK(file(dir, "chanopt.conf") == "network = Test\nchannel = #c\nalert_beep = 0\ntext_logging = 1\n\nnetwork = Test\nchannel = #other\ntext_strip = 1\nfuture = 3\n");
    CHECK(file(dir, "servlist.conf").contains("N=Newnet") && file(dir, "servlist.conf").contains("S=irc2.new.test/+6697"));
    CHECK(file(dir, "scrollback/test/#c.txt").ends_with("T 1700000060 \x03" "18alice\x0f\tnew\nT 1700000061 bob\tfetched\n"));
    const auto log = file(dir, "logs/test/#c.log");
    CHECK(log.starts_with("**** BEGIN LOGGING AT ") && log.ends_with(" alice\tnew\n"));
    CHECK(file(dir, "lastseen.conf").contains("Test=1"));
}

static void link_programs() {
    using Words = std::vector<std::string>;
    const auto is = [](std::string_view command, std::string_view url, const Words& argv) {
        const auto got = app::link_command(command, url);
        return got && *got == argv;
    };
    const std::string url = "https://a.test/?q=1&b=$(id);`id`'\"|x";
    CHECK(is("firefox --new-window %s", url, {"firefox", "--new-window", url}));
    CHECK(is("mpv", url, {"mpv", url}));
    CHECK(is("!mpv %s", url, {"mpv", url}));
    CHECK(is("'/opt/my browser/run' --url=%s \"\" a\\ b", url, {"/opt/my browser/run", "--url=" + url, "", "a b"}));
    CHECK(is("x %s", "http://a.test/%s", {"x", "http://a.test/%s"}));   // the link's own %s stays
    CHECK(is("x %s", "www.a.test", {"x", "https://www.a.test"}));
    CHECK(is("sh -c 'mpv \"$1\"' sh %s", url, {"sh", "-c", "mpv \"$1\"", "sh", url}));
    for (const char* good : {"HTTP://a.test", "irc://a.test/c", "ircs://a.test", "ftp://a.test/f", "mailto:a@a.test"}) CHECK(app::link_command("x", good));
    for (const char* bad : {"", "-version", "--x=http://a.test", "file:///etc/passwd", "javascript:alert(1)", "a.test", "http://", "http://a.test/ -x", "http://a.test/\nx"})
        CHECK(!app::link_command("x %s", bad));
    for (const char* bad : {"", "  ", "''", "%s", "x 'y %s", "sh -c %s", "/bin/sh -c 'x %s'", "env bash -lc %s", "xterm -e 'lynx %s'", "cmd.exe /c start %s"})
        CHECK(!app::link_command(bad, url));
}

/// identd_server: whoever runs the IRC server asks whose connection it is.
static void ident(const std::filesystem::path& dir) {
    const auto to = [](std::uint16_t port) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons(port);
        return a;
    };
    std::uint16_t port = 0;
    {   // one that's free
        const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        auto a = to(0);
        socklen_t size = sizeof a;
        ::bind(fd, reinterpret_cast<sockaddr*>(&a), size);
        ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &size);
        port = ntohs(a.sin_port);
        ::close(fd);
    }
    Server server;
    (void)store::write_file(dir / "servlist.conf", "N=Test\nI=me\nU=ayush\nF=8\nS=127.0.0.1/" + std::to_string(server.port) + "\nJ=#c\n\n");
    (void)store::write_file(dir / "hexchat.conf", "identd_server = 1\nidentd_port = " + std::to_string(port) + "\n");
    Run r;
    r.tell(Core::Open{dir.string()});
    CHECK(r.until([&] { return r.channel("#c").has_value(); }));
    const auto question = std::to_string(server.theirs) + ", " + std::to_string(server.port);
    std::string answer;
    CHECK(r.until([&] {
        const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        const timeval limit{2, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
        const auto a = to(port);
        char b[200];
        if (::connect(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0 && ::send(fd, (question + "\r\n").data(), question.size() + 2, 0) > 0)
            if (const auto n = ::recv(fd, b, sizeof b, 0); n > 0) answer.assign(b, static_cast<std::size_t>(n));
        ::close(fd);
        return !answer.empty();
    }));
    CHECK(answer == question + " : USERID : UNIX : ayush\r\n");
    CHECK(r.m().trouble.empty());
    r.tell(Core::Quit{});
    CHECK(r.until([&] { return r.m().gone; }));
}

#ifdef NX_BUS_CONF
/// net_keyring: out of the files and back, and never lost on the way.
static void passwords(const std::filesystem::path& dir) {
    ::setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nowhere", 1);
    const auto on_server = [&](const Server& s) {   // the same list, at another port
        auto text = file(dir, "servlist.conf");
        const auto at = text.find("S=127.0.0.1/");
        (void)store::write_file(dir / "servlist.conf", text.replace(at, text.find('\n', at) - at, "S=127.0.0.1/" + std::to_string(s.port)));
    };
    const auto has = [&](const char* name, std::string_view text) { return file(dir, name).contains(text); };
    const auto quit = [&](Run& r) {
        r.tell(Core::Quit{});
        CHECK(r.until([&] { return r.m().gone; }));
    };
    (void)store::write_file(dir / "servlist.conf", "v=1\n\nN=Test\nI=me\nP=sesame\nL=7\nF=8\nD=0\nS=127.0.0.1/1\n\nN=Other\nP=open\nF=0\nD=0\nS=127.0.0.1/1\n\n");
    (void)store::write_file(dir / "hexchat.conf", "net_keyring = 1\nnet_proxy_pass = through\n");
    {   // no keyring: as if it were off, and said once
        Server server;
        on_server(server);
        Run r;
        r.tell(Core::Open{dir.string()});
        CHECK(r.until([&] { return server.heard("PASS sesame\n") && !r.m().trouble.empty(); }));
        r.tell(Core::SetPref{"away_timeout", "7"});
        CHECK(r.until([&] { return has("hexchat.conf", "away_timeout = 7\n"); }));
        CHECK(r.m().trouble.size() == 1 && r.m().trouble[0].starts_with("Passwords can't go to the keyring: "));
        CHECK(has("servlist.conf", "P=sesame\n") && has("servlist.conf", "P=open\n") && has("hexchat.conf", "net_proxy_pass = through\n"));
        quit(r);
    }
    FakeKeyring ring;
    if (!ring.there()) return (void)std::puts("no dbus-daemon: no keyring tried");
    ::setenv("DBUS_SESSION_BUS_ADDRESS", ring.address.c_str(), 1);
    const auto moved = [&] {
        return !has("servlist.conf", "P=") && has("servlist.conf", "K=") && !has("hexchat.conf", "through") && has("hexchat.conf", "net_proxy_pass_id = ");
    };
    {   // what's in the files goes there
        Server server;
        on_server(server);
        Run r;
        r.tell(Core::Open{dir.string()});
        CHECK(r.until([&] { return server.heard("PASS sesame\n") && moved(); }));
        CHECK(ring.items().size() == 3 && r.m().trouble.empty());
        quit(r);
    }
    ring.locked = true;
    {   // it's unlocked before the network is connected; what's changed and deleted is so there too
        Server server;
        on_server(server);
        Run r;
        r.tell(Core::Open{dir.string()});
        CHECK(r.until([&] { return server.heard("PASS sesame\n"); }));
        CHECK(ring.asked == 1 && r.m().core.prefs.text("net_proxy_pass") == "through" && moved());
        std::vector<Core::Row> rows;
        for (std::size_t i = 0; i < 2; ++i) rows.push_back({r.m().core.ids[i], r.m().core.networks[i]});
        auto late = rows;                       // edited before the keyring had answered
        late[0].entry.password.clear(), late[0].entry.name = "Renamed";
        r.tell(Core::SetNetworks{late});
        CHECK(r.until([&] { return has("servlist.conf", "N=Renamed\n"); }));
        CHECK(r.m().core.networks[0].password == "sesame" && ring.items().size() == 3);
        late.push_back({{}, r.m().core.networks[0]});   // a copy of it, with another password
        late[2].entry.name = "Copy", late[2].entry.set_password("new");
        late[1].entry.set_password("");
        r.tell(Core::SetNetworks{late});
        CHECK(r.until([&] { return has("servlist.conf", "N=Copy\n") && !r.m().core.saving[1].now; }));
        const auto& now = r.m().core.networks;
        CHECK(now[0].secret != now[2].secret && now[1].secret.empty() && moved());
        const auto items = ring.items();
        CHECK(items.size() == 3 && items.at(now[0].secret).text == "sesame" && items.at(now[2].secret).text == "new");
        quit(r);
    }
    ring.locked = ring.refuses = true;
    {   // not unlocked: not connected without, and nothing is lost by saving
        Server server;
        on_server(server);
        Run r;
        r.tell(Core::Open{dir.string()});
        CHECK(r.until([&] { return !r.m().trouble.empty(); }));
        CHECK(r.m().trouble[0].starts_with("Not connected without a password: Renamed, Copy.") && r.m().core.hub.links().empty());
        std::vector<Core::Row> rows;
        for (std::size_t i = 0; i < 3; ++i) rows.push_back({r.m().core.ids[i], r.m().core.networks[i]});
        rows[0].entry.name = "Again";
        r.tell(Core::SetNetworks{rows});
        r.tell(Core::SetPref{"net_keyring", "0"});
        CHECK(r.until([&] { return has("servlist.conf", "N=Again\n") && has("hexchat.conf", "net_keyring = 0\n"); }));
        CHECK(r.until([&] { return r.m().trouble.size() == 2; }));      // it asked, and says that they stay there
        CHECK(r.m().trouble.back().starts_with("Passwords are still in the keyring: "));
        CHECK(moved() && ring.items().size() == 3);
        // asked for again, and back in the files as it's off now
        ring.refuses = false;
        r.tell(Core::ConnectRow{0});
        CHECK(r.until([&] { return server.heard("PASS sesame\n") && ring.items().empty(); }));
        CHECK(has("servlist.conf", "P=sesame\n") && has("servlist.conf", "P=new\n") && !has("servlist.conf", "K="));
        CHECK(has("hexchat.conf", "net_proxy_pass = through\n") && has("hexchat.conf", "net_proxy_pass_id = \n"));
        quit(r);
    }
    ring.locked = ring.ignores = true;
    {   // closed while it still asks: what was to go there is in the file
        Run r;
        r.tell(Core::Open{dir.string(), false});
        CHECK(r.until([&] { return r.m().ready; }));
        std::vector<Core::Row> rows;
        for (std::size_t i = 0; i < 3; ++i) rows.push_back({r.m().core.ids[i], r.m().core.networks[i]});
        rows[1].entry.set_password("typed");
        const int before = ring.asked;
        r.tell(Core::SetPref{"net_keyring", "1"});
        r.tell(Core::SetNetworks{rows});
        CHECK(r.until([&] { return ring.asked > before; }));
        r.tell(Core::Quit{});
        CHECK(r.until([&] { return r.m().gone; }));
    }
    CHECK(has("servlist.conf", "P=sesame\n") && has("servlist.conf", "P=typed\n") && has("hexchat.conf", "net_proxy_pass = through\n"));
}
#endif

int main() {
    std::signal(SIGPIPE, SIG_IGN);
    link_programs();
    const auto root = std::filesystem::temp_directory_path() / ("nx-app-" + std::to_string(::getpid()));
    std::filesystem::create_directories(root / "a");
    std::filesystem::create_directories(root / "b");
    std::filesystem::create_directories(root / "c");
    std::filesystem::create_directories(root / "d");
    a_session(root / "a");
    unreadable(root / "b");
    kept(root / "c");
    ident(root / "d");
#ifdef NX_BUS_CONF
    std::filesystem::create_directories(root / "e");
    passwords(root / "e");
#endif
    std::filesystem::remove_all(root);
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures != 0;
}
