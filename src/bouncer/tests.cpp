// SPDX-License-Identifier: MIT
// Our own soju, without a UI. What needs a soju is only tried when there is
// one (on PATH, or in $NEXCHAT_SOJU_DIR).
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <thread>

#include "probe.hpp"
#include "process.hpp"
#include "soju.hpp"

using namespace nx;
using namespace nx::bouncer;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

static int failed = 0;
#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) ++failed, std::printf("%s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } while (0)

static void good(const Done& d, int line) {
    if (!d) ++failed, std::printf("%s:%d: %s\n", __FILE__, line, d.error().c_str());
}
#define GOOD(what) good(what, __LINE__)

static void programs() {
    const auto cat = run({find_program("cat")}, "hello\n");
    CHECK(cat.ok() && cat.output == "hello\n" && cat.errors.empty());
    const std::string big(300'000, 'x');
    CHECK(run({find_program("cat")}, big).output == big);
    const auto sh = run({"/bin/sh", "-c", "echo no >&2; exit 3"});
    CHECK(sh.status == 3 && sh.errors == "no\n");
    const auto from = std::chrono::steady_clock::now();
    CHECK(!run({"/bin/sh", "-c", "exec sleep 20"}, {}, 100ms).ok());
    CHECK(std::chrono::steady_clock::now() - from < 5s);
    CHECK(!run({"/no/such/program"}).ok() && find_program("no-such-program").empty());
    CHECK(!answers(0) && free_port(false) > 0);
    CHECK(!talk("/no/such/socket", "x", 100ms, [](std::string_view) { return true; }));
}

static store::NetEntry entry() {
    store::NetEntry e;
    e.name = "My Net";
    e.servers = {"127.0.0.1/" + std::to_string(free_port(false))};   // nobody's there
    e.flags = store::NetEntry::use_global;
    e.user = "bob";
    e.password = "a \"quoted\\ secret";
    e.login = std::to_underlying(store::LoginMethod::sasl);
    e.channels = {{"#one", ""}};
    return e;
}

static void files(const fs::path& dir) {
    const Soju s{dir};
    auto e = entry();
    const auto before = e;
    CHECK(!s.port() && !s.owns(e) && !s.status() && !s.release(e));
    CHECK(!s.start() && !s.set_password("short") && s.title().empty() && s.log_tail(5).empty());
    // moved there and back, it's as it was
    fs::create_directories(dir / "bouncer");
    std::ofstream{dir / "bouncer" / "port"} << "12345\n";
    std::ofstream{dir / "bouncer" / "password"} << "soju's own\n";
    GOOD(s.go_through(e, "dee"));
    CHECK(s.owns(e) && e.user == "me/My-Net" && e.servers.front() == "127.0.0.1/12345" && !e.has(store::NetEntry::use_global));
    const auto who = s.identity(e, "dee");
    CHECK(who.account == "bob" && s.own_password(e) == before.password);
    CHECK((fs::status(dir / "bouncer" / "pass-My-Net").permissions() & fs::perms::others_read) == fs::perms::none);
    CHECK(s.go_direct(e));
    CHECK(e == before && !fs::exists(dir / "bouncer" / "pass-My-Net") && !s.go_direct(e));

    // renamed there, with more than one server, and a password that ends in a space
    e.servers = {"one.example/6667", "two.example/+6697", "three.example"};
    e.selected = 1;
    e.password += ' ';
    auto renamed = e;
    renamed.name = "Other";
    GOOD(s.go_through(e, "dee"));
    e.name = "Other";
    CHECK(Soju::name_on_it(e) == "My-Net" && s.identity(e, "dee").account == "bob" && s.own_password(e) == renamed.password);
    CHECK(s.go_direct(e) && e.servers == renamed.servers && e.selected == 1 && e.password == renamed.password && e.user == "bob");
    // one that had a password, and now has none
    GOOD(s.go_through(e, "dee"));
    CHECK(s.go_direct(e));
    e.password.clear();
    GOOD(s.go_through(e, "dee"));
    CHECK(s.go_direct(e) && e.password.empty());
    // one whose password is in a keyring that's locked stays where it is
    e.secret = "1";
    const auto locked = e;
    CHECK(!s.go_through(e, "dee") && !s.adopt(e, "dee") && e == locked);
    e.secret.clear();
    // as written before it kept them all
    GOOD(s.go_through(e, "dee"));
    std::ofstream{dir / "bouncer" / "direct"} << "Other\told.example/6667\t1\tbob\t0\t0\n";
    CHECK(s.go_direct(e) && e.servers == std::vector<std::string>{"old.example/6667"} && e.has(store::NetEntry::use_tls));
    std::error_code ec;
    fs::remove_all(dir / "bouncer", ec);
}

static void real(const fs::path& dir) {
    const Soju s{dir};
    GOOD(s.setup());
    if (failed) return;
    CHECK(s.state() == Soju::State::set_up && s.running() && s.kept_by() == "nexchat");
    CHECK(probe({"127.0.0.1", s.port(), false, false, Soju::user, s.password()}).kind == "soju");
    const auto wrong = probe({"127.0.0.1", s.port(), false, false, Soju::user, "wrong"});
    CHECK(wrong.kind.empty() && wrong.seen == "soju" && wrong.error == "The user name or password is wrong.");

    auto e = entry();
    const auto before = e;
    GOOD(s.adopt(e, "dee"));
    GOOD(s.go_through(e, "dee"));
    const auto status = s.status().value_or("");
    CHECK(status.starts_with("My-Net\t"));
    CHECK(s.channels(e).starts_with("#one\t"));
    GOOD(s.add_channel(e, "#two"));
    GOOD(s.add_channel(e, "#two"));
    GOOD(s.detach_channel(e, "#two", true));
    CHECK(s.channels(e).contains("#two\t") && s.channels(e).contains("detached"));
    GOOD(s.delete_channel(e, "#two"));
    CHECK(!s.channels(e).contains("#two"));

    GOOD(s.change(e, "realname", " D \"q\" ; = \\"));
    CHECK(s.setting(e, "realname") == " D \"q\" ; = \\" && !s.setting(e, "username"));
    GOOD(s.change(e, "commands", "/msg Q hi there\n\nMODE dee +x"));
    CHECK(s.setting(e, "commands") == "/msg Q hi there\n\nMODE dee +x");
    CHECK(!s.change(e, "realname", "two\nlines"));
    CHECK(s.certfp(e, false).value_or("").empty());
    CHECK(s.certfp(e, true).value_or("").size() > 32 && s.certfp(e, false).value_or("").size() > 32);
    GOOD(s.set_login(e, "carol", "pw"));
    CHECK(s.identity(e, "dee").account == "carol" && s.own_password(e) == "pw");

    GOOD(s.set_password("another one"));
    e.password = s.password();
    CHECK(probe({"127.0.0.1", s.port(), false, false, Soju::user, "another one"}).kind == "soju");
    GOOD(s.set_title("My \"own\" soju"));
    GOOD(s.set_logs_as_files(true));
    CHECK(s.running() && s.title() == "My \"own\" soju" && s.logs_as_files() && !s.log_tail(3).empty());
    std::ofstream{dir / "bouncer" / "remote-port"} << free_port(true);
    GOOD(s.set_remote(true));
    const Where outside{"127.0.0.1", s.remote_port(), true, false, Soju::user, s.password()};
    const auto looked = probe(outside);
    CHECK(looked.need_trust && looked.seen == "soju" && !looked.cert_why.empty() && looked.kind.empty());
    auto trusted = outside;
    trusted.trust = true;
    CHECK(probe(trusted).kind == "soju" && s.remote_certfp().size() == 95);
    CHECK(probe({"127.0.0.1", s.port(), true, false, "", ""}).error.starts_with("It doesn't speak TLS"));
    GOOD(s.set_remote(false));

    GOOD(s.release(e));
    CHECK(s.go_direct(e));
    CHECK(!s.owns(e) && e.servers == before.servers && e.user == "carol" && e.password == "pw");
    s.remove();
    CHECK(!s.running() && s.state() == Soju::State::available);
    GOOD(s.setup());   // again, on what's left of the first time
    CHECK(s.running());
    s.remove();
    CHECK(!s.running());
}

int main() {
    ::setenv("NEXCHAT_BOUNCER_NO_SYSTEMD", "1", 1);   // the person's own systemd stays out of it
    const auto dir = fs::temp_directory_path() / ("nx-bouncer-" + std::to_string(free_port(false)));
    fs::create_directories(dir);
    programs();
    files(dir);
    if (Soju{dir}.state() == Soju::State::none) std::puts("no soju here: only what doesn't need it was tried");
    else real(dir);
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (!failed) std::puts("ok");
    return failed ? 1 : 0;
}
