// SPDX-License-Identifier: MIT
// The UI's bouncer windows, on Core's model. A bouncer's networks are entries
// in the Network List, "<bouncer>/<network>", that log in as user/network:
// soju and ZNC put the connection on that network. Our own soju and the probe
// are ../../bouncer; here they meet the Network List.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <utility>

#include "../../bouncer/probe.hpp"
#include "bridge-bnc.h"
#include "shell.hpp"

using namespace nx;
using namespace nx::app;
using client::Bouncer, client::BufferId, client::NetId, client::Tab;
using nx::bouncer::Done, nx::bouncer::Soju;
using store::LoginMethod, store::NetEntry;
namespace ev = client::happened;

namespace {

constexpr const char* gone = "Not connected to the bouncer any more.";
constexpr const char* no_entry = "That network isn't in the Network List any more.";

std::string_view view(const char* s) { return s ? s : ""; }
char* copy(std::string_view s) { return ::strdup(std::string{s}.c_str()); }
int refused(char** err, std::string_view why) {
    if (err) *err = copy(why);
    return 0;
}
int result(const Done& done, char** err) { return done ? 1 : refused(err, done.error()); }

std::map<NetId, std::string>              errors;   ///< why the last login didn't work
std::map<std::string, std::vector<std::string>> queued;   ///< entry -> what /bouncer add gets once we're in

using Rows = std::vector<Core::Row>;
/// To change: Core gets it all when update ends.
Rows& rows() {
    auto& s = shell();
    if (!s.rows) {
        s.rows.emplace();
        for (std::size_t i = 0; i < s.core->networks.size(); ++i) s.rows->push_back({s.core->ids[i], s.core->networks[i]});
    }
    return *s.rows;
}
/// To look at.
Rows listed() {
    const auto& s = shell();
    if (s.rows) return *s.rows;
    Rows out;
    for (std::size_t i = 0; s.core && i < s.core->networks.size(); ++i) out.push_back({s.core->ids[i], s.core->networks[i]});
    return out;
}
std::optional<Core::Row> row(int i) {
    auto all = listed();
    if (i < 0 || static_cast<std::size_t>(i) >= all.size()) return {};
    return std::move(all[static_cast<std::size_t>(i)]);
}

std::string_view user_of(const NetEntry& e) { return std::string_view{e.user}.substr(0, e.user.find('/')); }
client::Server server_of(const NetEntry& e) {
    return e.servers.empty() ? client::Server{} : store::parse_server_entry(e.servers.front(), e.has(NetEntry::use_tls));
}
bool is_entry(const NetEntry& e) {
    // "My bouncer (host)": made by the setup before there was a flag
    const bool made = e.login == std::to_underlying(LoginMethod::server_password) && e.name.starts_with("My bouncer (");
    return (e.has(NetEntry::bouncer) || made) && !e.servers.empty() && !e.user.contains('/');
}

bool is_off(NetId id) { return !shell().network(id) || shell().core->hub.phase(id) == client::Hub::Phase::off; }
/// Logged in to it.
const client::Network* live(NetId id) {
    const auto* n = shell().network(id);
    return n && n->online() && n->bouncer().is_bouncer() ? n : nullptr;
}
const client::Network* live_soju(int i) {
    const auto r = row(i);
    const auto* n = r ? live(r->id) : nullptr;
    return n && n->bouncer().kind == Bouncer::Kind::soju ? n : nullptr;
}
void send(int i, const std::string& command) {
    if (const auto r = row(i)) shell().input({r->id, BufferId::server}, command);
}
/// What's typed in a window goes into one line.
bool one_line(std::initializer_list<const char*> all) {
    return std::ranges::none_of(all, [](const char* s) { return view(s).find_first_of("\r\n") != std::string_view::npos; });
}
bool good_nick(std::string_view nick) { return !nick.empty() && nick.find_first_of(" ,*?!@") == nick.npos; }

/// "host", "host:port", "ircs://…", "irc://…" (that one is without TLS).
std::optional<client::BouncerAddress> parse(std::string_view typed) {
    typed = client::next_word(typed);
    const bool insecure = typed.starts_with("irc+insecure://"), plain = insecure || typed.starts_with("irc://");
    if (insecure) typed.remove_prefix(15);
    else if (plain) typed.remove_prefix(6);
    else if (typed.starts_with("ircs://")) typed.remove_prefix(7);
    typed = typed.substr(0, typed.find('/'));
    auto a = client::parse_bouncer_address(typed);
    if (a && plain) {
        a->tls = false;
        if (typed == a->host || typed == "[" + a->host + "]") a->port = 6667;   // no port was given
    }
    return a;
}
std::string add_command(std::string name, const client::BouncerAddress& a) {
    std::ranges::replace(name, ' ', '-');
    const auto host = a.host.contains(':') ? "[" + a.host + "]" : a.host;
    return "/bouncer add " + name + " " + host + ":" + (a.tls ? "+" : "") + std::to_string(a.port) + (a.tls ? "" : " -notls");
}

// ── its networks as entries ─────────────────────────────────────────────

/// The entry of the bouncer itself, for a connection to it or to a network of it.
std::optional<std::size_t> base_of(const Rows& all, NetId id) {
    const auto it = std::ranges::find(all, id, &Core::Row::id);
    if (it == all.end() || it->entry.user.empty()) return {};
    if (!it->entry.user.contains('/')) return it - all.begin();
    const auto base = std::ranges::find_if(all, [&](const Core::Row& r) {
        return r.entry.user == user_of(it->entry) && !r.entry.servers.empty() && server_of(r.entry).host == server_of(it->entry).host;
    });
    return base == all.end() ? std::nullopt : std::optional<std::size_t>{base - all.begin()};
}

/// How to reach the bouncer is its own entry's to say, for each network on it.
void take_after(NetEntry& e, const NetEntry& base) {
    constexpr unsigned same = NetEntry::use_tls | NetEntry::allow_invalid | NetEntry::use_proxy | NetEntry::cycle;
    if (e.servers != base.servers) e.servers = base.servers, e.selected = base.selected;
    e.flags = (e.flags & ~same) | (base.flags & same);
    if (base.password_unknown()) e.password.clear(), e.secret = base.secret;
    else e.set_password(base.password);
    e.login = base.login;
}

/// What went there directly would connect a second time at startup.
void quiet_twin(Rows& all, const std::string& entry, const std::string& host, NetId told) {
    for (auto& [id, e] : all) {
        if (!e.has(NetEntry::auto_connect) || e.has(NetEntry::bouncer) || e.name.contains('/') || host.empty() ||
            e.login == std::to_underlying(LoginMethod::server_password))
            continue;
        if (std::ranges::none_of(e.servers, [&](const auto& s) { return irc::same_name(store::parse_server_entry(s, true).host, host, irc::CaseMapping::ascii); }))
            continue;
        e.flags &= ~unsigned{NetEntry::auto_connect};
        star({told, BufferId::server}, e.name + " is on your bouncer now, as " + entry + ": " + e.name +
                                           " doesn't connect at startup any more, so you aren't on the network twice.");
    }
}

void sync(NetId net, const Bouncer& b) {
    auto& s = shell();
    auto all = listed();
    const auto before = all;
    const auto at = base_of(all, net);
    if (!at) return;
    all[*at].entry.flags |= NetEntry::bouncer;
    const auto base = all[*at];
    const auto prefix = base.entry.name + "/";
    const bool own = base.id == net && b.bound.empty();   // the bouncer's own connection
    std::vector<NetId> left;
    std::vector<std::string> open;

    if (b.known && !base.entry.servers.empty() && s.core->prefs.on("irc_bouncer_sync")) {
        for (const auto& n : b.networks) {
            const auto name = prefix + n.label();
            auto it = std::ranges::find(all, name, [](const Core::Row& r) -> const std::string& { return r.entry.name; });
            if (it == all.end()) {
                NetEntry e;
                e.name = name;
                e.encoding = base.entry.encoding;
                e.realname = base.entry.realname;
                e.nick = !base.entry.nick.empty() ? base.entry.nick : s.core->prefs.text("irc_nick1");
                e.flags = 0;
                quiet_twin(all, name, n.host, net);
                all.push_back({NetId{}, std::move(e)});
                it = std::prev(all.end());
            }
            take_after(it->entry, base.entry);
            if (!n.nick.empty()) it->entry.nick = n.nick;
            it->entry.user = std::string{user_of(base.entry)} + "/" + n.label();
            // soju's own connection can't join anything: each network has a tab
            if (own && b.kind == Bouncer::Kind::soju && !s.nets.contains(it->id) && is_off(it->id)) open.push_back(name);
        }
        // a network's own connection can be a moment behind: it takes none away
        if (own)
            std::erase_if(all, [&](const Core::Row& r) {
                const auto& name = r.entry.name;
                if (!name.starts_with(prefix) || std::ranges::contains(b.networks, name.substr(prefix.size()), &Bouncer::Net::label)) return false;
                if (!is_off(r.id)) left.push_back(r.id);
                return true;
            });
    }
    const bool changed = !std::ranges::equal(all, before, [](const Core::Row& x, const Core::Row& y) { return x.id == y.id && x.entry == y.entry; });
    if (changed) rows() = all;
    for (const auto id : left) s.ask(Core::Disconnect{id, ""});   // it mustn't dial again
    for (std::size_t i = 0; i < all.size(); ++i)
        if (std::ranges::contains(open, all[i].entry.name)) s.quietly.insert(all[i].entry.name), s.ask(Core::ConnectRow{i});

    if (!own || !b.known) return;
    for (const auto& command : std::exchange(queued[base.entry.name], {})) {
        auto rest = std::string_view{command};
        for (int skip = 0; skip < 2; ++skip) (void)client::next_word(rest);
        if (!b.find(client::next_word(rest))) s.input({net, BufferId::server}, command);
    }
}

// ── our own soju ────────────────────────────────────────────────────────

Soju soju() { return Soju{shell().core->dir}; }

std::string nick_for(const NetEntry& e) {
    return e.has(NetEntry::use_global) || e.nick.empty() ? shell().core->prefs.text("irc_nick1") : e.nick;
}

/// What soju says of itself. Asking can take seconds when it's stuck, and the
/// windows ask whenever they're drawn: they get the last answer, and it's
/// asked again apart. Only the first one, and the one after a change here, is
/// waited for.
struct Snap {
    bool                                  have = false, busy = false, running = false;
    std::optional<std::string>            status;
    std::chrono::steady_clock::time_point at;
    unsigned                              asked = 0;   ///< an answer to an older question isn't one
} snap;

const Snap& look() {
    const auto now = std::chrono::steady_clock::now();
    const auto s = soju();
    if (!snap.have) {
        snap.status = s.status();
        snap.running = snap.status.has_value();
        snap.at = std::chrono::steady_clock::now();
        snap.have = true;
    } else if (!snap.busy && now - snap.at > std::chrono::seconds{1}) {
        snap.busy = true;
        shell().ask(Core::Work{[s, asked = snap.asked]() -> std::function<void()> {
            return [asked, status = s.status()] {
                snap.busy = false;
                if (asked != snap.asked) return;
                snap.at = std::chrono::steady_clock::now();
                if (status == snap.status) return;
                snap.status = status;
                snap.running = status.has_value();
                nx_ui_bouncer_changed();
            };
        }});
    }
    return snap;
}
/// Something was changed: the next look asks.
void look_again() { snap.have = false, ++snap.asked; }
int changed(const Done& done, char** err) {
    look_again();
    return result(done, err);
}

/// What soju says about one; "" when it doesn't know it.
std::string state_of(const Snap& s, const NetEntry& e, bool& up) {
    const auto name = Soju::name_on_it(e);
    for (std::string_view rest = s.status ? std::string_view{*s.status} : ""; !rest.empty();) {
        auto line = client::next_item(rest, '\n');
        if (client::next_item(line, '\t') != name) continue;
        const std::string state{client::next_item(line, '\t')}, detail{line};
        up = state.starts_with("connected");
        if (up) return "in " + (detail.empty() ? "no channels" : detail);
        if (state == "disabled") return "switched off";
        return "can't connect: " + (detail.empty() ? state : detail);
    }
    return {};
}

/// The ones people use: favourites, auto-connect, or with channels.
bool in_use(const NetEntry& e) { return e.has(NetEntry::favorite) || e.has(NetEntry::auto_connect) || !e.channels.empty(); }

Core::Row* named(Rows& all, std::string_view name) {
    const auto it = std::ranges::find(all, name, [](const Core::Row& r) -> std::string_view { return r.entry.name; });
    return it == all.end() ? nullptr : &*it;
}

using Progress = std::function<void(const std::string& text, bool done, bool ok)>;

/// One after another, each away from the UI's thread.
void move_there(std::vector<std::string> names, Progress tell, int moved = 0, int failed = 0) {
    if (names.empty()) {
        const auto text = failed ? std::to_string(moved) + " moved to your bouncer, " + std::to_string(failed) + " couldn't be."
                                 : std::to_string(moved) + (moved == 1 ? " network" : " networks") + " moved to your bouncer.";
        return tell(text, true, !failed);
    }
    const auto name = names.front();
    names.erase(names.begin());
    auto all = listed();
    const auto* r = named(all, name);
    if (!r) {
        tell(name + ": " + no_entry, false, false);
        return move_there(std::move(names), std::move(tell), moved, failed + 1);
    }
    if (const auto twin = std::ranges::find_if(all, [&, s = soju()](const Core::Row& o) {
            return o.id != r->id && s.owns(o.entry) && Soju::name_on_it(o.entry) == Soju::name_on_it(r->entry);
        }); twin != all.end() && !soju().owns(r->entry)) {
        tell(name + ": your bouncer already has " + twin->entry.name + " by that name. Rename this one first.", false, false);
        return move_there(std::move(names), std::move(tell), moved, failed + 1);
    }
    shell().ask(Core::Work{[=, s = soju(), entry = r->entry, nick = nick_for(r->entry)]() -> std::function<void()> {
        return [=, done = s.adopt(entry, nick)]() mutable {
            if (done) {
                auto* now = named(rows(), name);
                done = now ? s.go_through(now->entry, nick) : Done{std::unexpected(no_entry)};
            }
            look_again();
            tell(name + ": " + (done ? "done" : done.error()), false, done.has_value());
            move_there(names, tell, moved + done.has_value(), failed + !done);
        };
    }});
}

/// Every network connects by itself again, and soju is gone. Said: the ones
/// that can't, as their own server isn't known any more.
std::string take_apart() {
    const auto s = soju();
    std::string stuck;
    if (std::ranges::any_of(listed(), [&](const Core::Row& r) { return s.owns(r.entry); }))
        for (auto& r : rows())
            if (s.owns(r.entry) && !s.go_direct(r.entry)) stuck += (stuck.empty() ? "" : ", ") + r.entry.name;
    s.remove();
    look_again();
    return stuck.empty() ? stuck : "Write the server of these in the Network List again: " + stuck;
}

/// The entry's channels follow, so they're there when it goes back.
void entry_channel(const std::string& entry, const std::string& channel, bool there) {
    auto* r = named(rows(), entry);
    if (!r) return;
    std::erase_if(r->entry.channels, [&](const auto& c) { return !there && irc::same_name(c.name, channel, irc::CaseMapping::ascii); });
    if (there && std::ranges::none_of(r->entry.channels, [&](const auto& c) { return irc::same_name(c.name, channel, irc::CaseMapping::ascii); }))
        r->entry.channels.push_back({channel, ""});
}
void entries_password(const std::string& old, const std::string& now) {
    if (!old.empty())
        for (auto& r : rows())
            if (r.entry.password == old) r.entry.password = now;
}

// ── /bouncer setup, set, log, remove ────────────────────────────────────

bool is(std::string_view a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::ascii); }
bool is_on(std::string_view word) { return is(word, "on") || is(word, "yes") || word == "1"; }

/// The tab can be closed by the time there's an answer.
void say(Tab tab, std::string_view text) {
    if (!shell().tabs.contains(tab)) tab = shell().front.value_or(tab);
    while (!text.empty()) star(tab, std::string{client::next_item(text, '\n')});
}

/// Away from the UI's thread; `after` is for what the entries need then.
void set_apart(Tab tab, std::function<Done()> change, std::function<void()> after = {}) {
    shell().ask(Core::Work{[=]() -> std::function<void()> {
        return [=, done = change()] {
            look_again();
            if (done && after) after();
            say(tab, done ? "Done." : done.error());
            nx_ui_bouncer_changed();
        };
    }});
}

void command_setup(Tab tab, std::string_view args) {
    const auto s = soju();
    if (s.state() == Soju::State::none)
        return say(tab, "soju isn't installed on this computer. Install it from your system's packages (it's called soju), then /bouncer setup "
                        "again: nexchat does the rest.");
    std::vector<std::string> names;
    const bool some = !args.empty();
    const auto all = listed();
    while (!args.empty()) {
        const auto word = client::next_word(args);
        const auto it = std::ranges::find_if(all, [&](const Core::Row& r) { return is(r.entry.name, word); });
        if (it != all.end()) names.push_back(it->entry.name);
        else if (!word.empty()) say(tab, "No network called " + std::string{word} + " in the Network List.");
    }
    if (!some)
        for (const auto& r : all)   // a bouncer elsewhere, and what's on it, stays there
            if (in_use(r.entry) && !is_entry(r.entry) && !(r.entry.user.contains('/') && !s.owns(r.entry))) names.push_back(r.entry.name);

    shell().ask(Core::Work{[=]() -> std::function<void()> {
        return [=, done = s.setup()] {
            look_again();
            nx_ui_bouncer_changed();
            if (!done) return say(tab, done.error());
            say(tab, s.kept_by() == "systemd" ? "Your bouncer is running, and stays running when nexchat is closed (a systemd user service)."
                                              : "Your bouncer is running, and stays running when nexchat is closed, until this computer restarts.");
            if (names.empty()) return say(tab, "Nothing to move yet: /bouncer setup <network> moves one, e.g. /bouncer setup Libera.Chat");
            move_there(names, [tab](const std::string& text, bool over, bool ok) {
                say(tab, text);
                if (over) nx_ui_bouncer_changed();
                if (over && ok) say(tab, "Connect to your networks as before: they now go through your bouncer and stay in your channels when nexchat is closed.");
            });
        };
    }});
}

void command_set(Tab tab, std::string_view args) {
    const auto s = soju();
    if (s.state() != Soju::State::set_up) return say(tab, "nexchat isn't running a bouncer for you: /bouncer setup first.");
    const auto what = client::next_word(args);
    if (what.empty()) {
        say(tab, std::string{"remote "} + (s.remote() ? "on" : "off") + " (port " + std::to_string(s.remote_port()) + "), logs " +
                     (s.logs_as_files() ? "files" : "db") + ", title \"" + s.title() + "\", kept by " + s.kept_by());
        return say(tab, "/bouncer set remote on|off, logs files|db, title TEXT, password PW, systemd on|off,\n"
                        "  net NETWORK KEY VALUE (realname, username, pass, auto-away, enabled),\n"
                        "  commands NETWORK LINE|LINE, channel NETWORK #CHAN add|del|detached on|off");
    }
    const std::string text{args};
    const auto word = client::next_word(args);
    if (is(what, "remote")) return set_apart(tab, [s, on = is_on(word)] { return s.set_remote(on); });
    if (is(what, "logs")) return set_apart(tab, [s, files = is(word, "files")] { return s.set_logs_as_files(files); });
    if (is(what, "title")) return set_apart(tab, [s, text] { return s.set_title(text); });
    if (is(what, "systemd")) return set_apart(tab, [s, on = is_on(word)] { return s.set_systemd(on); });
    if (is(what, "password"))
        return set_apart(tab, [s, pw = std::string{word}] { return s.set_password(pw); },
                         [old = s.password(), pw = std::string{word}] { entries_password(old, pw); });

    const bool commands = is(what, "commands"), net = is(what, "net");
    if (!commands && !net && !is(what, "channel")) return say(tab, "No setting called " + std::string{what} + ": /bouncer set lists them.");
    const auto all = listed();
    const auto it = std::ranges::find_if(all, [&](const Core::Row& r) { return is(r.entry.name, word) && s.owns(r.entry); });
    if (it == all.end()) return say(tab, std::string{word} + " isn't on your bouncer.");
    const auto e = it->entry;
    if (commands) {
        std::string lines{args};
        std::ranges::replace(lines, '|', '\n');
        return set_apart(tab, [=] { return s.change(e, "commands", lines); });
    }
    const std::string first{client::next_word(args)}, value{args}, verb{client::next_word(args)};
    if (net) {
        if (!std::ranges::contains(std::initializer_list<std::string_view>{"realname", "username", "pass", "auto-away", "enabled"}, first))
            return say(tab, "A network has realname, username, pass, auto-away and enabled.");
        return set_apart(tab, [=] { return s.change(e, first, value); });
    }
    if (first.empty()) return say(tab, "Which channel? /bouncer set channel NETWORK #CHAN add|del|detached on|off");
    if (is(verb, "add")) return set_apart(tab, [=] { return s.add_channel(e, first); }, [=] { entry_channel(e.name, first, true); });
    if (is(verb, "del")) return set_apart(tab, [=] { return s.delete_channel(e, first); }, [=] { entry_channel(e.name, first, false); });
    if (is(verb, "detached")) return set_apart(tab, [=, on = is_on(client::next_word(args))] { return s.detach_channel(e, first, on); });
    say(tab, "A channel takes add, del, or detached on|off.");
}

/// Through our own soju: it answers with the nick it has, but the settings win.
void own_nick(NetId net, const std::string& nick) {
    const auto all = listed();
    const auto it = std::ranges::find(all, net, &Core::Row::id);
    if (it == all.end() || !soju().owns(it->entry)) return;
    if (const auto want = nick_for(it->entry); !want.empty() && !is(want, nick)) shell().input({net, BufferId::server}, "/quote NICK " + want);
}

}  // namespace

namespace nx::app {

/// Our own soju, if there is one, is up before it's needed.
void bouncer_start() {
    const auto s = soju();
    if (s.state() != Soju::State::set_up) return;
    shell().ask(Core::Work{[s]() -> std::function<void()> {
        const bool was = s.running();
        return [s, was, done = s.start()] {
            look_again();
            nx_ui_bouncer_changed();
            if (!done) return say(shell().front.value_or(Tab{shell().core->blank, BufferId::server}), "Your bouncer: " + done.error());
            if (was) return;
            // what tried it while it wasn't there needn't wait for its next try
            const auto all = listed();
            for (std::size_t i = 0; i < all.size(); ++i) {
                const auto* n = shell().network(all[i].id);
                if (s.owns(all[i].entry) && !is_off(all[i].id) && !(n && n->online())) shell().ask(Core::ConnectRow{i});
            }
        };
    }});
}

void bouncer_happened(NetId net, const client::Event& e) {
    const auto* n = shell().network(net);
    const Tab found{net, lastlog_buffer};
    if (const auto* l = std::get_if<ev::LoginNews>(&e.what)) {
        if (const auto* w = std::get_if<irc::event::Welcome>(&l->what)) own_nick(net, w->nick);
        if (const auto* f = std::get_if<irc::event::SaslFailed>(&l->what)) errors[net] = f->why;
        if (const auto* r = std::get_if<irc::event::Refused>(&l->what)) errors[net] = r->why;
    } else if (std::holds_alternative<ev::BouncerChanged>(e.what)) {
        if (n && n->bouncer().is_bouncer()) errors.erase(net), sync(net, n->bouncer());
        nx_ui_bouncer_changed();
    } else if (const auto* f = std::get_if<ev::Found>(&e.what); f && shell().tabs.contains(found)) {
        const auto who = f->kind == ev::Said::Kind::action ? "* " + f->who + " " : "<" + f->who + "> ";
        nx_ui_print(key_of(found), ("\x03" "22" + f->place + "\x0f\t" + who + f->text).c_str(), std::chrono::system_clock::to_time_t(e.when), 0);
    } else if (const auto* end = std::get_if<ev::SearchEnd>(&e.what); end && shell().tabs.contains(found)) {
        const auto say = [&](std::string_view text) { nx_ui_print(key_of(found), ("\x03" "24*\x0f\t" + std::string{text}).c_str(), std::time(nullptr), 0); };
        for (std::string_view rest = end->trouble; !rest.empty();) say(client::next_item(rest, '\n'));
        if (!end->hits) say("The bouncer has nothing with \"" + end->text + "\"");
    }
}

void bouncer_command(const Core::Command& c) {
    std::string_view args = c.args;
    const auto verb = client::next_word(args);
    if (is(verb, "setup")) return command_setup(c.tab, args);
    if (is(verb, "set")) return command_set(c.tab, args);
    if (is(verb, "log"))
        return shell().ask(Core::Work{[tab = c.tab, s = soju()]() -> std::function<void()> {
            return [tab, text = s.log_tail(20)] { say(tab, text.empty() ? "Your bouncer's log is empty." : text); };
        }});
    if (is(verb, "remove")) {
        if (!args.empty()) {
            // that's the whole bouncer, and del one network: a name here means del
            const std::string name{args};
            return say(c.tab, "/bouncer remove (alone) stops your own bouncer. To have the bouncer leave " + name + ": /bouncer del " + name);
        }
        if (soju().state() != Soju::State::set_up) return say(c.tab, "nexchat isn't running a bouncer for you.");
        const auto stuck = take_apart();
        nx_ui_bouncer_changed();
        say(c.tab, "Your bouncer is stopped; your networks connect directly again, as they did before.");
        return say(c.tab, stuck);
    }
    const auto all = listed();
    const auto it = std::ranges::find(all, c.tab.net, &Core::Row::id);
    nx_ui_open_bouncer(it == all.end() ? -1 : static_cast<int>(it - all.begin()));
}

}  // namespace nx::app

extern "C" {

// ── bouncers elsewhere ──────────────────────────────────────────────────

int nx_rbnc_list(nx_rbnc** out) {
    const auto all = listed();
    *out = static_cast<nx_rbnc*>(std::calloc(all.size() + 1, sizeof(nx_rbnc)));
    int count = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto& [id, e] = all[i];
        if (!is_entry(e)) continue;
        const auto server = server_of(e);
        const auto* n = live(id);
        auto& r = (*out)[count++];
        r.net = static_cast<int>(i);
        r.name = copy(e.name);
        r.where = copy((server.tls ? "" : "irc://") + server.host + ":" + std::to_string(server.port));
        r.user = copy(e.user.empty() ? "?" : e.user);
        r.live = n != nullptr;
        r.connecting = !n && !is_off(id);
        r.soju = !n || n->bouncer().kind == Bouncer::Kind::soju;
        if (const auto error = errors.find(id); error != errors.end()) r.error = copy(error->second);
        if (!n || n->bouncer().networks.empty()) continue;
        const auto& nets = n->bouncer().networks;
        r.nets = static_cast<nx_rnet*>(std::calloc(nets.size(), sizeof(nx_rnet)));
        for (const auto& b : nets)
            r.nets[r.n++] = {copy(b.id), copy(b.label()), copy(b.host), copy(b.nick.empty() ? "?" : b.nick), copy(b.state),
                             b.error.empty() ? nullptr : copy(b.error)};
    }
    return count;
}
void nx_rbnc_list_free(nx_rbnc* l, int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < l[i].n; ++j)
            for (char* s : {l[i].nets[j].id, l[i].nets[j].name, l[i].nets[j].host, l[i].nets[j].nick, l[i].nets[j].state, l[i].nets[j].error}) std::free(s);
        std::free(l[i].nets);
        for (char* s : {l[i].name, l[i].where, l[i].user, l[i].error}) std::free(s);
    }
    std::free(l);
}
char* nx_rbnc_key(void) {
    nx_rbnc* l = nullptr;
    const int n = nx_rbnc_list(&l);
    std::string key;
    for (int i = 0; i < n; ++i) {
        key += std::string{l[i].name} + ":" + l[i].where + ":" + std::to_string(l[i].live) + std::to_string(l[i].connecting) + std::string{view(l[i].error)};
        for (int j = 0; j < l[i].n; ++j) {
            const auto& b = l[i].nets[j];
            key.append("/").append(b.id).append("/").append(b.name).append("/").append(b.nick).append("/").append(b.state).append("/").append(view(b.error));
        }
        key += ";";
    }
    nx_rbnc_list_free(l, n);
    // our own soju's too: its networks' states, running or not
    const auto& s = look();
    key += "|" + std::to_string(nx_bnc_state()) + ":" + std::to_string(s.running) + ":" + s.status.value_or("");
    return copy(key);
}

void nx_rbnc_connect(int net) {
    const auto r = row(net);
    if (!r) return;
    if (is_off(r->id)) shell().ask(Core::ConnectRow{static_cast<std::size_t>(net)});
    else shell().ask(Core::Disconnect{r->id, ""});
}
void nx_rbnc_forget(int net) {
    const auto r = row(net);
    if (!r) return;
    std::erase_if(rows(), [&](const Core::Row& e) {
        if (e.entry.name != r->entry.name && !e.entry.name.starts_with(r->entry.name + "/")) return false;
        if (!is_off(e.id)) shell().ask(Core::Disconnect{e.id, ""});
        return true;
    });
    errors.erase(r->id);
    queued.erase(r->entry.name);
}

int nx_rbnc_add(int net, const char* name, const char* address, char** err) {
    const auto a = parse(view(address));
    if (!a) return refused(err, "Write the network's address, like irc.libera.chat.");
    const auto r = row(net);
    if (!r || !live(r->id)) return refused(err, gone);
    if (!one_line({name})) return refused(err, "A name is one line.");
    send(net, add_command(view(name).empty() ? a->host : name, *a));
    return 1;
}
int nx_rbnc_del(int net, const char* id, char** err) {
    const auto r = row(net);
    const auto* n = r ? live(r->id) : nullptr;
    if (!n) return refused(err, gone);
    const auto* b = n->bouncer().find(view(id));
    if (!b) return refused(err, "It isn't on the bouncer any more.");
    // by id: a soju network's name can have spaces
    if (n->bouncer().kind == Bouncer::Kind::soju) send(net, "/quote BOUNCER DELNETWORK " + b->id);
    else send(net, "/bouncer del " + b->id);
    return 1;
}
int nx_rbnc_change(int net, const char* id, const char* nick, const char* username, const char* realname, const char* pass, char** err) {
    const auto* n = live_soju(net);
    if (!n) return refused(err, gone);
    if (nick && !good_nick(nick)) return refused(err, "A nick can't be empty or have spaces in it.");
    if (!n->bouncer().find(view(id))) return refused(err, "It isn't on the bouncer any more.");
    std::string about;
    const auto set = [&](const char* what, const char* value) {
        if (value) about += (about.empty() ? "" : ";") + std::string{what} + "=" + irc::escape_tag(value);
    };
    set("nickname", nick), set("username", username), set("realname", realname);
    if (!view(pass).empty()) set("pass", pass);
    if (!about.empty()) send(net, "/quote BOUNCER CHANGENETWORK " + std::string{id} + " " + about);
    return 1;
}
int nx_rbnc_sasl(int net, const char* name, const char* account, const char* password, char** err) {
    if (!live_soju(net)) return refused(err, gone);
    if (account && (!*account || view(password).empty())) return refused(err, "Fill in the account and its password, or untick the login.");
    if (!one_line({name, account, password})) return refused(err, "The account and the password are one line each.");
    const auto word = [](std::string_view w) {
        std::string out = " \"";
        for (const char c : w) out.append(c == '\\' || c == '"' ? "\\" : "").push_back(c);
        return out + "\"";
    };
    const std::string serv = "/quote PRIVMSG BouncerServ :";
    send(net, serv + "sasl " + (account ? "set-plain" : "reset") + " -network" + word(view(name)) + (account ? word(account) + word(password) : ""));
    // soju only stores it: off and on, and it logs in with it
    for (const char* on : {"false", "true"}) send(net, serv + "network update" + word(view(name)) + " -enabled " + on);
    return 1;
}
void nx_rbnc_open(int net, const char* name) {
    const auto r = row(net);
    if (!r) return;
    const auto all = listed();
    const auto it = std::ranges::find_if(all, [&](const Core::Row& e) { return e.entry.name == r->entry.name + "/" + std::string{view(name)}; });
    if (it == all.end()) return nx_ui_message("Its entry isn't there yet; give it a second and try again.", 0);
    const Tab tab{it->id, BufferId::server};
    if (shell().tabs.contains(tab)) nx_ui_buffer_focus(key_of(tab));
    if (is_off(it->id)) shell().ask(Core::ConnectRow{static_cast<std::size_t>(it - all.begin())});
}

// ── Stay online ─────────────────────────────────────────────────────────

int nx_bnc_setup_bouncer(int from, const char* addr, const char* user, const char* pass, int trust, const char* networks,
                         const char* other_host, const char* other_name, char** err) {
    const auto a = parse(view(addr));
    if (!a) return refused(err, "That address doesn't look right."), -1;
    auto& all = rows();
    constexpr int by_password = std::to_underlying(LoginMethod::server_password);
    auto at = static_cast<std::size_t>(std::max(from, 0));
    if (from < 0 || at >= all.size() || all[at].entry.login != by_password) {
        const auto name = "My bouncer (" + a->host + ")";
        at = static_cast<std::size_t>(std::ranges::find_if(all, [&](const Core::Row& r) { return r.entry.name == name; }) - all.begin());
        if (at == all.size()) {
            all.push_back({});
            all.back().entry.name = name;
            all.back().entry.encoding = "UTF-8 (Unicode)";
        }
    }
    auto& e = all[at].entry;
    e.servers = {a->host + "/" + (a->tls ? "+" : "") + std::to_string(a->port)};
    e.selected = 0;
    e.flags &= ~unsigned{NetEntry::use_tls | NetEntry::allow_invalid | NetEntry::use_global};
    e.flags |= NetEntry::cycle | NetEntry::bouncer | (a->tls ? NetEntry::use_tls : 0u) | (a->tls && trust ? NetEntry::allow_invalid : 0u);
    if (e.nick.empty()) e.nick = shell().core->prefs.text("irc_nick1");
    if (e.nick.empty()) e.nick = view(user);
    e.user = view(user);
    e.set_password(view(pass));
    e.login = by_password;

    auto& todo = queued[e.name] = {};
    for (auto rest = view(networks); !rest.empty();) {
        auto line = client::next_item(rest, '\n');
        const auto name = client::next_word(line);
        if (const auto address = parse(line)) todo.push_back(add_command(std::string{name}, *address));
    }
    if (const auto other = parse(view(other_host))) todo.push_back(add_command(std::string{view(other_name).empty() ? std::string_view{other->host} : view(other_name)}, *other));
    shell().ask(Core::ConnectRow{at});
    return static_cast<int>(at);
}
int nx_bnc_setup_persist(int net, const char* account, const char* password, char** err) {
    if (!row(net)) return refused(err, "Pick a network.");
    auto& e = rows()[static_cast<std::size_t>(net)].entry;
    e.flags = (e.flags & ~unsigned{NetEntry::use_global}) | NetEntry::stay_online;
    e.nick = e.user = view(account);
    e.set_password(view(password));
    e.login = std::to_underlying(LoginMethod::sasl);
    shell().ask(Core::ConnectRow{static_cast<std::size_t>(net)});
    return 1;
}
int nx_bnc_popular(int i, const char** name, const char** host) {
    // those whose certificate is valid on 6697, at the address people know
    static constexpr std::pair<const char*, const char*> popular[] = {
        {"Libera.Chat", "irc.libera.chat"}, {"OFTC", "irc.oftc.net"},       {"Rizon", "irc.rizon.net"},
        {"hackint", "irc.hackint.org"},     {"Snoonet", "irc.snoonet.org"},
    };
    if (i < 0 || static_cast<std::size_t>(i) >= std::size(popular)) return 0;
    std::tie(*name, *host) = popular[i];
    return 1;
}

void nx_bnc_detect(nx_found_cb cb, void* ud) {
    shell().ask(Core::Work{[=, s = soju()]() -> std::function<void()> {
        return [=, f = nx::bouncer::detect(s)]() mutable {
            std::vector<std::string> lines, addresses;
            for (const auto& a : f.answering) {
                if (a.kind == "plain") continue;
                lines.push_back((a.kind == "znc" ? "ZNC" : a.kind) + " answering on port " + std::to_string(a.port) + (a.tls ? " (TLS)" : ""));
                addresses.push_back((a.tls ? "" : "irc://") + std::string{"127.0.0.1:"} + std::to_string(a.port));
            }
            std::vector<char*> line, address;
            for (auto& l : lines) line.push_back(l.data());
            for (auto& a : addresses) address.push_back(a.data());
            line.push_back(nullptr), address.push_back(nullptr);
            nx_found out{};
            out.ours = f.soju && s.state() == Soju::State::set_up;
            out.soju = f.soju;
            out.soju_version = f.soju_version.empty() ? nullptr : f.soju_version.data();
            out.soju_failed = f.soju_failed.empty() ? nullptr : f.soju_failed.data();
            out.znc = f.znc;
            out.n_listen = static_cast<int>(lines.size());
            out.listen = line.data();
            out.listen_addr = address.data();
            cb(ud, &out);
        };
    }});
}
int nx_bnc_probe(const char* addr, int trust, const char* user, const char* pass, nx_probe_cb cb, void* ud) {
    const auto a = parse(view(addr));
    if (!a) return 0;
    const nx::bouncer::Where at{a->host, a->port, a->tls, trust != 0, std::string{view(user)}, std::string{view(pass)}};
    shell().ask(Core::Work{[=]() -> std::function<void()> {
        return [=, p = nx::bouncer::probe(at)] {
            const auto text = [](const std::string& s) { return s.empty() ? nullptr : s.c_str(); };
            nx_probe out{};
            out.kind = text(p.kind), out.error = text(p.error), out.seen = text(p.seen), out.cert_why = text(p.cert_why);
            out.cert_untrusted = !p.cert_why.empty();
            out.need_trust = p.need_trust;
            cb(ud, &out);
        };
    }});
    return 1;
}

// ── our own soju ────────────────────────────────────────────────────────

int nx_bnc_state(void) {
    switch (soju().state()) {
        case Soju::State::none: return NX_MYBNC_NONE;
        case Soju::State::available: return NX_MYBNC_AVAILABLE;
        case Soju::State::set_up: return NX_MYBNC_SET_UP;
    }
    return NX_MYBNC_NONE;
}
int nx_bnc_running(void) { return look().running; }
const char* nx_bnc_kept_by(void) {
    static std::string kept;
    return (kept = soju().kept_by()).c_str();
}
const char* nx_bnc_soju_path(void) {
    static std::string path;
    path = Soju::path();
    return path.empty() ? nullptr : path.c_str();
}
int  nx_bnc_setup(char** err) { return changed(soju().setup(), err); }
int  nx_bnc_start(char** err) { return changed(soju().start(), err); }
void nx_bnc_stop(void) { soju().stop(), look_again(); }
int  nx_bnc_remove(char** err) {
    const auto stuck = take_apart();
    return stuck.empty() ? 1 : refused(err, stuck);
}

int nx_bnc_rows(int from, nx_bnc_row** out) {
    const auto s = soju();
    const auto all = s.state() == Soju::State::set_up ? listed() : Rows{};
    *out = static_cast<nx_bnc_row*>(std::calloc(all.size() + 1, sizeof(nx_bnc_row)));
    int count = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto& e = all[i].entry;
        const bool mine = s.owns(e);
        if (e.servers.empty()) continue;
        // a bouncer elsewhere isn't to be put on this one
        if (!mine && (e.login == std::to_underlying(LoginMethod::server_password) || (!in_use(e) && static_cast<int>(i) != from))) continue;
        auto& r = (*out)[count++];
        r.net = static_cast<int>(i);
        r.name = copy(e.name);
        r.mine = mine;
        if (!mine) {
            r.state = copy("connects directly (" + server_of(e).host + ")");
            r.who = copy("");
            continue;
        }
        bool up = false;
        const auto state = state_of(look(), e, up);
        const auto who = s.identity(e, nick_for(e));
        r.up = up;
        r.state = copy(!state.empty() ? state : look().running ? "joining..." : "bouncer stopped");
        r.who = copy("as " + who.nick + " (" + who.nick_from + "), " + who.login);
    }
    return count;
}
void nx_bnc_rows_free(nx_bnc_row* rows, int n) {
    for (int i = 0; i < n; ++i)
        for (char* s : {rows[i].name, rows[i].state, rows[i].who}) std::free(s);
    std::free(rows);
}

void nx_bnc_adopt(int net, nx_bnc_progress cb, void* ud) {
    const auto r = row(net);
    if (!r) return;
    // one network: why it couldn't be is worth more than the count of them
    move_there({r->entry.name}, [=, name = r->entry.name, why = std::make_shared<std::string>()](const std::string& text, bool done, bool ok) {
        if (!done && !ok) *why = text;
        auto all = listed();
        if (const auto* now = named(all, name); now && done && ok && soju().owns(now->entry))
            shell().ask(Core::ConnectRow{static_cast<std::size_t>(now - all.data())});
        if (cb) cb(ud, (done && !ok && !why->empty() ? *why : text).c_str(), done, ok);
    });
}
int nx_bnc_release(int net, char** err) {
    const auto r = row(net);
    if (!r) return refused(err, no_entry);
    const auto s = soju();
    const auto done = s.release(r->entry);
    if (done) (void)s.go_direct(rows()[static_cast<std::size_t>(net)].entry);   // release() saw that it can
    return changed(done, err);
}

void nx_bnc_ident_get(int net, nx_bnc_ident* out) {
    *out = {};
    const auto r = row(net);
    if (!r) return;
    const auto s = soju();
    const auto& e = r->entry;
    const auto who = s.identity(e, nick_for(e));
    const auto set = [&](const char* key) { return s.setting(e, key).value_or(""); };
    out->nick = copy(who.nick);
    out->nick_from = copy(who.nick_from);
    out->login = copy(who.login);
    out->has_account = who.account.has_value();
    out->account = copy(who.account.value_or(who.nick));   // it starts with the nick
    out->same = e.nick.empty();
    out->realname = copy(set("realname"));
    out->username = copy(set("username"));
    out->has_srvpass = !set("pass").empty();
    out->away = set("auto-away") != "false";
    out->enabled = set("enabled") != "false";
    out->commands = copy(set("commands"));
    out->has_cert = !s.certfp(e, false).value_or("").empty();
}
void nx_bnc_ident_free(nx_bnc_ident* e) {
    for (char* s : {e->nick, e->nick_from, e->login, e->account, e->realname, e->username, e->commands}) std::free(s);
    *e = {};
}
int nx_bnc_ident_save(int net, const char* nick, const char* account, const char* pass, const char* realname, const char* username,
                      const char* srvpass, int away, int enabled, const char* commands, char** err) {
    const auto r = row(net);
    if (!r) return refused(err, no_entry);
    if (nick && !good_nick(nick)) return refused(err, "A nick can't be empty or have spaces in it.");
    const auto s = soju();
    std::string pw{view(pass)};
    // left empty, it keeps the one it has
    if (account && pw.empty() && s.identity(r->entry, nick_for(r->entry)).account) pw = s.own_password(r->entry);
    if (account && (!*account || pw.empty())) return refused(err, "Fill in the account and its password, or pick \"No login\".");

    auto e = r->entry;
    e.nick = view(nick);
    look_again();
    if (const auto done = s.set_login(e, std::string{view(account)}, pw); !done) return result(done, err);
    rows()[static_cast<std::size_t>(net)].entry.nick = e.nick;
    std::string_view lines = view(commands);
    while (!lines.empty() && std::isspace(static_cast<unsigned char>(lines.front()))) lines.remove_prefix(1);
    while (!lines.empty() && std::isspace(static_cast<unsigned char>(lines.back()))) lines.remove_suffix(1);
    struct Setting { const char* key; std::string value; const char* usual; };
    for (const auto& [key, value, usual] : {
             Setting{"realname", std::string{view(realname)}, ""},
             Setting{"username", std::string{view(username)}, ""},
             Setting{"pass", view(srvpass).empty() ? s.setting(e, "pass").value_or("") : std::string{view(srvpass)}, ""},
             Setting{"auto-away", away ? "true" : "false", "true"},
             Setting{"enabled", enabled ? "true" : "false", "true"},
             Setting{"commands", std::string{lines}, ""},
         })
        if (const auto done = s.change(e, key, value, usual); !done) return result(done, err);
    if (const auto* n = shell().network(r->id); n && n->online()) send(net, "/quote NICK " + nick_for(e));
    return 1;
}
char* nx_bnc_certfp(int net, int make, char** err) {
    const auto r = row(net);
    if (!r) return refused(err, no_entry), nullptr;
    auto fp = soju().certfp(r->entry, false);
    if (make && fp.value_or("").empty()) fp = soju().certfp(r->entry, true);
    if (!fp) return refused(err, fp.error()), nullptr;
    return fp->empty() ? nullptr : copy(*fp);
}

int nx_bnc_owned_count(void) {
    return static_cast<int>(std::ranges::count_if(listed(), [s = soju()](const Core::Row& r) { return s.owns(r.entry); }));
}
int nx_bnc_owned(int i) {
    const auto s = soju();
    const auto all = listed();
    for (std::size_t at = 0; at < all.size(); ++at)
        if (s.owns(all[at].entry) && i-- == 0) return static_cast<int>(at);
    return -1;
}
char* nx_bnc_channels(int net) {
    const auto r = row(net);
    return copy(r ? soju().channels(r->entry) : "");
}
int nx_bnc_channel_add(int net, const char* chan, char** err) {
    const auto r = row(net);
    if (!r) return refused(err, no_entry);
    const std::string name{view(chan)};
    const auto done = soju().add_channel(r->entry, name);
    if (done) entry_channel(r->entry.name, name, true);
    return changed(done, err);
}
int nx_bnc_channel_del(int net, const char* chan, char** err) {
    const auto r = row(net);
    if (!r) return refused(err, no_entry);
    const std::string name{view(chan)};
    const auto done = soju().delete_channel(r->entry, name);
    if (done) entry_channel(r->entry.name, name, false);
    return changed(done, err);
}
int nx_bnc_channel_detach(int net, const char* chan, int detached, char** err) {
    const auto r = row(net);
    return r ? changed(soju().detach_channel(r->entry, std::string{view(chan)}, detached != 0), err) : refused(err, no_entry);
}

int  nx_bnc_port(void) { return soju().port(); }
const char* nx_bnc_user(void) { return Soju::user; }
char* nx_bnc_password(void) { return copy(soju().password()); }
int  nx_bnc_set_password(const char* pw, char** err) {
    const auto old = soju().password();
    const auto done = soju().set_password(std::string{view(pw)});
    if (done) entries_password(old, std::string{view(pw)});
    return changed(done, err);
}
int  nx_bnc_remote(void) { return soju().remote(); }
int  nx_bnc_set_remote(int on, char** err) { return changed(soju().set_remote(on != 0), err); }
int  nx_bnc_remote_port(void) { return soju().remote_port(); }
char* nx_bnc_remote_certfp(void) { return copy(soju().remote_certfp()); }
int  nx_bnc_can_systemd(void) {
    static const bool can = Soju::can_systemd();   // asked at every draw, and it runs systemctl
    return can;
}
int  nx_bnc_set_systemd(int on, char** err) { return changed(soju().set_systemd(on != 0), err); }
int  nx_bnc_logs_as_files(void) { return soju().logs_as_files(); }
int  nx_bnc_set_logs_as_files(int on, char** err) { return changed(soju().set_logs_as_files(on != 0), err); }
char* nx_bnc_title(void) { return copy(soju().title()); }
int  nx_bnc_set_title(const char* t, char** err) { return changed(soju().set_title(view(t)), err); }
char* nx_bnc_log_tail(int lines) { return copy(soju().log_tail(lines)); }

}  // extern "C"
