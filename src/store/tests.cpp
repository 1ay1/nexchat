// SPDX-License-Identifier: MIT
// The config files: what's read is written back the same, and what a
// connection is made of. With a path, checks that servlist.conf by hand.
#include "store.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <random>

using namespace nx;
using namespace nx::store;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x)))

static void conf() {
    auto c = Conf::parse("version = 0.4.4\nirc_nick1 = alice\r\nempty = \njunk\nkeep = a = b \nnumber = 12\n");
    CHECK(c.get("irc_nick1") == "alice" && c.has("empty") && c.get("empty").empty() && !c.has("junk"));
    CHECK(c.get("keep") == "a = b " && c.number("number", 1) == 12 && c.number("irc_nick1", 7) == 7);
    CHECK(c.on("nothing", true) && !c.on("nothing", false));
    c.set("irc_nick1", "bob\nirc_nick2 = evil");
    c.set("new", 5);
    CHECK(c.text() == "version = 0.4.4\nirc_nick1 = bob irc_nick2 = evil\nempty = \nkeep = a = b \nnumber = 12\nnew = 5\n");
}

static void networks() {
    const std::string file =
        "v=2.16.2\n\n"
        "N=One\nI=nick\ni=alt\nU=user\nR=Real Name\nP=pa ss:1\nK=0a1b\nL=6\nE=UTF-8 (Unicode)\nF=23\nD=1\n"
        "S=irc.example.org/+6697\nS=irc.example.net/6667\nS=irc.example.com\nC=MSG NickServ hello\nJ=#chan,key\nJ=#other\nZ=from the future\n\n"
        "N=Two\nF=0\nD=0\nS=2001:db8::1/7000\n\n";
    const auto list = parse_networks(file);
    CHECK(list.size() == 2 && list[0].servers.size() == 3 && list[0].channels[0].key == "key");
    CHECK(networks_text(list, "2.16.2") == file);
    CHECK(!list[0].password_unknown() && parse_networks("N=a\nK=1")[0].password_unknown() && !list[1].password_unknown());
    CHECK(parse_networks("S=stray\nN=\n\nX").size() == 1);

    auto evil = list[1];
    evil.name = "Evil\nN=Injected\nF=8";
    CHECK(parse_networks(networks_text({evil}, "1")).size() == 1);

    CHECK((parse_server_entry("irc.test", false) == client::Server{"irc.test", 6667, false}));
    CHECK((parse_server_entry("irc.test", true) == client::Server{"irc.test", 6697, true}));
    CHECK((parse_server_entry("irc.test/+7000", false) == client::Server{"irc.test", 7000, true}));
    CHECK((parse_server_entry("[2001:db8::1]/7000", false) == client::Server{"2001:db8::1", 7000, false}));
    CHECK((parse_server_entry("irc.test/what", false) == client::Server{"irc.test", 6667, false}));
}

static void plans() {
    const auto prefs = Conf::parse(
        "irc_nick1 = global\nirc_nick2 = global_\nirc_user_name = my name\nirc_real_name = Global Name\n"
        "net_proxy_type = 3\nnet_proxy_host = proxy.test\nnet_proxy_port = 1080\nnet_proxy_auth = 1\nnet_proxy_user = pu\n"
        "irc_hide_version = 1\nirc_chathistory = 0\nnet_reconnect_delay = 3\n");
    NetEntry net;
    net.name = "Net";
    net.nick = "own";
    net.user = "acct";
    net.password = "secret";
    net.servers = {"a.test", "b.test", "c.test"};
    net.selected = 1;
    net.login = 6;

    auto p = make_plan(net, prefs, "/nowhere");   // with the global user info
    CHECK((p.settings.login.nicks == std::vector<std::string>{"global", "global_"}));
    CHECK(p.settings.login.user == "my_name" && p.settings.login.realname == "Global Name");
    CHECK(p.settings.login.sasl == irc::LoginConfig::Sasl::password && p.settings.login.mechanism == "PLAIN");
    CHECK(p.settings.login.account == "acct" && p.settings.login.server_password.empty());
    CHECK(p.servers.size() == 3 && p.servers[0].host == "b.test" && p.servers[1].host == "c.test");
    CHECK(p.proxy.kind == net::Proxy::Kind::socks5 && p.proxy.port == 1080 && p.proxy.user == "pu");
    CHECK(p.settings.version.empty() && p.settings.history == 0 && p.retry == 3s);

    net.flags = NetEntry::use_tls;   // its own, no proxy, one server only
    p = make_plan(net, prefs, "/nowhere");
    CHECK(p.settings.login.nicks.front() == "own" && p.settings.login.user == "acct");
    CHECK(p.servers.size() == 1 && p.servers[0].tls && p.servers[0].port == 6697);
    CHECK(p.proxy.kind == net::Proxy::Kind::none && !p.tls.accept_invalid);

    const auto identify = [&](int method) {
        net.login = method;
        return make_plan(net, prefs, "/nowhere").settings.identify;
    };
    CHECK(identify(1) == "PRIVMSG NickServ :IDENTIFY secret" && identify(2) == "NICKSERV IDENTIFY secret");
    CHECK(identify(5) == "AUTH acct secret" && identify(9).empty() && identify(99).empty());
    net.login = 7;
    CHECK(make_plan(net, prefs, "/nowhere").settings.login.server_password == "secret");
    net.login = 10;
    CHECK(make_plan(net, prefs, "/nowhere").settings.login.sasl == irc::LoginConfig::Sasl::external);
    net.login = 12;
    net.password.clear();   // nothing to log in with
    CHECK(make_plan(net, prefs, "/nowhere").settings.login.sasl == irc::LoginConfig::Sasl::off);
}

static void lists() {
    using R = client::Rules;
    const std::string ignores = "mask = spammer!*@*\ntype = 159\n\nmask = *!*@friend.host\ntype = 33\n\n";
    const auto list = parse_ignores(ignores);
    CHECK(list.size() == 2 && !list[0].except && (list[0].kinds & R::dcc) && list[1].except && list[1].kinds == R::priv);
    CHECK(ignores_text(list) == ignores);

    const std::string friends = "alice\nbob Net,Other\n";
    const auto f = parse_friends(friends);
    CHECK(f.size() == 2 && f[1].networks == "Net,Other" && friends_text(f) == friends);
    const auto prefs = Conf::parse("irc_extra_hilight = nexchat, foo\nirc_no_hilight = NickServ*,\n");
    const auto here = make_rules(prefs, list, f, "other"), there = make_rules(prefs, list, f, "Third");
    CHECK(here.friends.size() == 2 && there.friends.size() == 1);
    CHECK((here.words == std::vector<std::string>{"nexchat", "foo"}) && here.not_from.size() == 1);

    const client::Time now{1'800'000'000s};
    client::StsBook book;
    parse_sts("irc.test 6697 1800001000\nold.test 6697 1700000000\nbad\nbad.test 0 1800001000\n", book, now);
    CHECK(book.rules().size() == 1 && sts_text(book) == "irc.test 6697 1800001000\n");

    const auto seen = parse_last_seen("[seen]\nA=B=1800000000.045\nNet=1700000000\nbad=x\n");
    CHECK(seen.size() == 2 && seen.at("A=B") == client::Time{1'800'000'000'045ms} && last_seen_text(seen) == "[seen]\nA=B=1800000000.045\nNet=1700000000\n");
}

static void files() {
    const auto dir = fs::temp_directory_path() / ("nx-store-" + std::to_string(std::random_device{}()));
    fs::create_directories(dir / "certs");
    CHECK(read_file(dir / "none") && read_file(dir / "none")->empty());
    CHECK(write_file(dir / "a.conf", "one\n") && write_file(dir / "a.conf", "two\n"));
    CHECK(read_file(dir / "a.conf") == "two\n" && !fs::exists(dir / "a.conf.new"));
    CHECK(!write_file(dir / "no" / "a.conf", "x"));
#ifndef _WIN32
    CHECK((fs::status(dir / "a.conf").permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
    fs::create_symlink(dir / "a.conf", dir / "link.conf");
    CHECK(write_file(dir / "link.conf", "three\n") && fs::is_symlink(dir / "link.conf"));
    CHECK(read_file(dir / "a.conf") == "three\n");
#endif
    NetEntry net;
    net.name = "../certs/client";
    std::ofstream{dir / "certs" / "client.pem"} << "x";
    std::ofstream{dir / "certs" / "Net.pem"} << "x";
    CHECK(make_plan(net, {}, dir).tls.client_cert == (dir / "certs" / "client.pem").string());
    net.name = "Net";
    CHECK(make_plan(net, {}, dir).tls.client_cert == (dir / "certs" / "Net.pem").string());
    fs::remove_all(dir);
}

int main(int argc, char** argv) {
    if (argc > 1) {   // someone's own file: is anything lost?
        const auto text = read_file(argv[1]).value_or("");
        const auto list = parse_networks(text);
        const auto again = parse_networks(networks_text(list, "x"));
        std::size_t unknown = 0;
        for (const auto& n : list) unknown += n.unknown.size();
        std::printf("%zu networks, %zu lines unknown, %s\n", list.size(), unknown, list == again ? "same" : "DIFFERENT");
        return list != again;
    }
    conf();
    networks();
    plans();
    lists();
    files();
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures != 0;
}
