// SPDX-License-Identifier: MIT
#include "core.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <utility>

#ifndef _WIN32
#include <pwd.h>
#include <unistd.h>
#endif

#include "../client/hub_stream.hpp"
#include "../net/identd.hpp"
#include "hooks.hpp"
#include "transfers.hpp"

namespace nx::app {
namespace {

using namespace std::chrono_literals;
using client::next_word, client::Tab, client::wall_clock;
using client::Rules;
using Cmd = Core::Cmd;
using File = Core::File;
using Model = Core::Model;

constexpr std::array<const char*, Core::file_count> file_names{
    "hexchat.conf", "servlist.conf", "ignore.conf", "notify.conf", "sts.conf", "lastseen.conf", "commands.conf", "tui.conf", "pevents.conf",
    "popup.conf", "keybindings.conf", "replace.conf", "ctcpreply.conf", "dlgbuttons.conf", "urlhandlers.conf", "buttons.conf",
    "usermenu.conf", "sound.conf", "colors.conf", "chanopt.conf"};

bool same(std::string_view a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::ascii); }

Cmd report(Model& m, Core::Out out) {
    if (!m.tell) return Cmd::report(std::move(out));
    m.tell(std::move(out));
    return {};
}

/// %23 is '#'. What would end the line it's sent in stays as it is.
std::string unescape(std::string_view s) {
    const auto hex = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    };
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const int byte = s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0
                       ? hex(s[i + 1]) * 16 + hex(s[i + 2]) : -1;
        if (byte > ' ') i += 2, out += static_cast<char>(byte);
        else if (s[i] > ' ' || s[i] < 0) out += s[i];
    }
    return out;
}

// ── files, on jaal's worker threads ─────────────────────────────────────

void read_all(jaal::Sink<Core::Msg> out, std::stop_token, std::string dir) {
    Core::Loaded l;
    for (std::size_t i = 0; i < file_names.size(); ++i) {
        if (auto text = store::read_file(std::filesystem::path{dir} / file_names[i])) l.text[i] = std::move(*text);
        else l.error[i] = std::move(text.error());
    }
#ifdef _WIN32
    const char *user = std::getenv("USERNAME"), *home = std::getenv("USERPROFILE");
#else
    const auto* who = ::getpwuid(::getuid());
    const char *user = who ? who->pw_name : std::getenv("USER"), *home = std::getenv("HOME");
#endif
    l.user = user ? user : "";
    l.home = home ? home : ".";
    l.last_lines = last_lines(dir);
    out.send(std::move(l));
}

void write_one(jaal::Sink<Core::Msg> out, std::stop_token, std::string dir, File file, std::string text) {
    const auto done = store::write_file(std::filesystem::path{dir} / file_names[std::to_underlying(file)], text);
    out.send(Core::Written{file, done ? "" : done.error()});
}

/// A file with passwords in it, on its way to the disk without them.
struct Sealed {
    std::string                  text, open;    ///< `open`: with those that can't be put in the keyring
    std::vector<keyring::Secret> put;
    std::vector<std::string>     drop;
};

/// The keyring first and what's gone from the file last: whatever happens in
/// between, a password is always in one of the two.
void write_sealed(jaal::Sink<Core::Msg> out, std::stop_token stop, std::string dir, File file, Sealed s, std::stop_token leaving) {
    Core::Written w{file, ""};
    if (!s.put.empty()) {
        if (const auto kept = keyring::keep(s.put, stop, leaving)) w.kept = std::move(s.put);
        else w.not_kept = kept.error(), s.text = std::move(s.open);
    }
    const auto done = store::write_file(std::filesystem::path{dir} / file_names[std::to_underlying(file)], s.text);
    if (!done) w.error = done.error();
    else keyring::forget(s.drop, stop), w.forgotten = std::move(s.drop);
    out.send(std::move(w));
}

void unlock(jaal::Sink<Core::Msg> out, std::stop_token stop, std::vector<std::string> ids, std::stop_token leaving) {
    auto found = keyring::find(ids, stop, leaving);
    if (found) out.send(Core::Unlocked{std::move(*found), ""});
    else out.send(Core::Unlocked{{}, found.error()});
}

/// The jobs in their order: a tab's old lines are read before new ones are added.
void keep_all(jaal::Sink<Core::Msg> out, std::stop_token, std::vector<LogJob> jobs) {
    Core::Kept k;
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        auto& job = jobs[i];
        if (job.recall) {
            k.read.push_back({job.tab, recall(job.path, job.most)});
        } else if (!job.text.empty()) {
            for (auto j = i + 1; j < jobs.size(); ++j) {   // what's for the same file goes with it
                if (jobs[j].path != job.path) continue;
                if (jobs[j].recall) break;
                job.text += std::exchange(jobs[j].text, {});
            }
            if (auto why = append(job.path, job.text); !why.empty()) k.error = std::move(why);
        }
    }
    out.send(std::move(k));
}

std::string text_of(Model& m, File file) {
    switch (file) {
        case File::ignores: {
            auto kept = m.ignores;
            std::erase_if(kept, [&](const auto& i) { return std::ranges::contains(m.unsaved, i.mask); });
            return store::ignores_text(kept);
        }
        case File::friends: return store::friends_text(m.friends);
        case File::sts: return store::sts_text(m.hub.sts());
        case File::seen: return store::last_seen_text(m.seen);
        default: return m.text[std::to_underlying(file)];
    }
}

// ── passwords in the keyring ────────────────────────────────────────────

constexpr const char* proxy_secret_key = "net_proxy_pass_id";   // in hexchat.conf, ours

/// It's in there, and we haven't been told it.
bool locked_away(const Model& m, const std::string& id) {
    const auto it = m.in_keyring.find(id);
    return it != m.in_keyring.end() && !it->second.text;
}

Sealed seal(Model& m, File file) {
    Sealed out;
    std::set<std::string> used;
    enum class Goes : std::uint8_t { in_file, in_keyring, on_its_way };
    const auto place = [&](std::string& id, const std::string& password, std::string label) {
        if (password.empty()) {   // none, or one we don't know: that one stays where it is
            if (!id.empty()) used.insert(id);
            return Goes::in_file;
        }
        const auto is_kept = [&] {
            const auto it = m.in_keyring.find(id);
            return it != m.in_keyring.end() && it->second.text == password && !used.contains(id);
        };
        if (!m.prefs.on("net_keyring") || (m.keyring_fails && !is_kept())) return id.clear(), Goes::in_file;
        const bool kept = is_kept();
        if (id.empty() || used.contains(id)) id = keyring::new_id();   // an entry may be a copy of another
        used.insert(id);
        if (!kept) out.put.push_back({id, std::move(label), password});
        return kept ? Goes::in_keyring : Goes::on_its_way;
    };
    if (file == File::prefs) {
        auto shut = m.prefs.conf(), open = shut;
        const auto goes = place(m.proxy_secret, m.prefs.text("net_proxy_pass"), "nexchat: the proxy");
        for (auto* conf : {&shut, &open})
            if (!m.proxy_secret.empty() || conf->has(proxy_secret_key)) conf->set(proxy_secret_key, m.proxy_secret);
        if (goes != Goes::in_file) shut.set("net_proxy_pass", "");
        if (goes == Goes::in_keyring) open.set("net_proxy_pass", "");
        out.text = shut.text(), out.open = open.text();
    } else {
        std::vector<store::NetEntry> shut, open;
        for (auto& n : m.networks) {
            const auto goes = place(n.secret, n.password, "nexchat: " + n.name);
            shut.push_back(n), open.push_back(n);
            if (goes != Goes::in_file) shut.back().password.clear();
            if (goes == Goes::in_keyring) open.back().password.clear();
        }
        out.text = store::networks_text(shut, NX_VERSION), out.open = store::networks_text(open, NX_VERSION);
    }
    for (const auto& [id, it] : m.in_keyring)
        if (it.file == file && !used.contains(id)) out.drop.push_back(id);
    return out;
}

/// One at a time for each file: two writes could end in the wrong order.
Cmd save(Model& m, File file) {
    auto& s = m.saving[std::to_underlying(file)];
    if (s.never) return {};
    if (s.now) {
        s.again = true;
        return {};
    }
    s.now = true;
    if (file == File::prefs || file == File::networks) {
        auto sealed = seal(m, file);
        if (sealed.put.empty() && sealed.drop.empty()) return Cmd::task(&write_one, m.dir, file, std::move(sealed.text));
        return Cmd::task(&write_sealed, m.dir, file, std::move(sealed), m.no_more_questions.get_token());
    }
    return Cmd::task(&write_one, m.dir, file, text_of(m, file));
}

/// Passwords that aren't where net_keyring wants them: it was changed while the
/// keyring was locked, or somebody wrote one in the file.
void put_in_place(Model& m, std::vector<Cmd>& cmds) {
    const bool on = m.prefs.on("net_keyring");
    const auto wrong = [&](const std::string& id, const std::string& password) {
        if (password.empty()) return false;
        const auto it = m.in_keyring.find(id);
        return on ? !m.keyring_fails && (it == m.in_keyring.end() || it->second.text != password) : !id.empty();
    };
    if (std::ranges::any_of(m.networks, [&](const auto& n) { return wrong(n.secret, n.password); })) cmds.push_back(save(m, File::networks));
    if (wrong(m.proxy_secret, m.prefs.text("net_proxy_pass"))) cmds.push_back(save(m, File::prefs));
}

Cmd ask_keyring(Model& m) {
    std::vector<std::string> ids;
    for (const auto& [id, it] : m.in_keyring)
        if (!it.text) ids.push_back(id);
    if (ids.empty() || std::exchange(m.unlocking, true)) return {};
    return Cmd::task(&unlock, std::move(ids), m.no_more_questions.get_token());
}

client::Plan plan_of(const Model& m, const store::NetEntry& entry) {
    auto plan = store::make_plan(entry, m.prefs.conf(), m.dir);
    plan.login_held = entry.password.empty() && locked_away(m, entry.secret);
    // it has a user only when the proxy is asked with a login
    plan.proxy_held = !plan.proxy.user.empty() && plan.proxy.password.empty() && locked_away(m, m.proxy_secret);
    return plan;
}

// ── what the settings mean to the networks ──────────────────────────────

/// Its name among the last times seen: one that isn't in the Network List goes
/// by its address, which is known before it says what it's called.
std::string seen_name(const Model& m, client::NetId id) {
    if (std::ranges::contains(m.ids, id)) return Core::name_of(m, id);
    const auto* plan = m.hub.plan(id);
    if (!plan || plan->servers.empty()) return {};
    return plan->servers.front().host + ":" + std::to_string(plan->servers.front().port);
}

/// Where it was left last time, so that what was missed since can be asked for.
void remember(Model& m, client::NetId id) {
    const auto at = m.seen.find(seen_name(m, id));
    const auto last = std::max(at == m.seen.end() ? client::Time{} : at->second, m.hub.network(id)->last_seen());
    const auto* plan = m.hub.plan(id);
    const bool listed = std::ranges::contains(m.ids, id);
    m.hub.remember(id, last, [lines = m.last_lines, listed, name = listed || !plan ? Core::name_of(m, id) : plan->name](std::string_view calls_itself, std::string_view tab) {
        // as name_of() has it by then
        const auto it = lines->find(scrollback_path(listed || calls_itself.empty() ? std::string_view{name} : calls_itself, tab));
        // the file has whole seconds: all of that one was seen
        return it == lines->end() ? client::Time{} : it->second + 999ms;
    });
}
void remember(Model& m) { for (const auto id : m.ids) remember(m, id); }
/// Those from /server and links, which come while we run.
void remember_typed(Model& m) {
    for (const auto id : m.hub.networks())
        if (id != m.blank && !std::ranges::contains(m.ids, id) && m.typed_in.insert(id).second) remember(m, id);
}

void apply_plans(Model& m) {
    for (std::size_t i = 0; i < m.networks.size(); ++i)
        m.hub.plan(m.ids[i], plan_of(m, m.networks[i]));
    m.hub.plan(m.blank, plan_of(m, {}));
}

void apply_rules(Model& m) {
    std::vector<std::string> answered;
    for (std::string_view rest = m.text[std::to_underlying(File::ctcp_replies)]; !rest.empty();)
        if (const auto line = client::next_item(rest, '\n'); line.starts_with("NAME ")) answered.emplace_back(line.substr(5, line.find('\r') - 5));
    const auto for_net = [&](std::string_view name) {
        auto rules = store::make_rules(m.prefs.conf(), m.ignores, m.friends, name);
        rules.answered = answered;
        return std::make_shared<const Rules>(std::move(rules));
    };
    m.hub.rules(for_net(""));
    for (const auto id : m.hub.networks()) m.hub.rules(id, for_net(m.hub.plan(id)->name));
}

// ── the commands that are ours ──────────────────────────────────────────

struct Answer {
    Model&                              m;
    Tab                                 tab;
    std::vector<Cmd>&                   cmds;
    std::vector<client::Hub::NetEvent>& events;

    void say(std::string text) {
        events.push_back({tab.net, {tab.buffer, wall_clock(), false, {}, client::happened::Told{std::move(text)}}});
    }
    void save(File f) { cmds.push_back(app::save(m, f)); }
    void lists(File f) {
        apply_rules(m);
        save(f);
        cmds.push_back(report(m, Core::ListsChanged{}));
    }
};

struct KindName { std::string_view name; std::uint8_t kind; };
constexpr KindName kind_names[] = {{"PRIV", Rules::priv}, {"NOTI", Rules::notice}, {"CHAN", Rules::channel},
                                   {"CTCP", Rules::ctcp}, {"INVI", Rules::invite}, {"DCC", Rules::dcc}};

std::string describe(const Rules::Ignore& i) {
    std::string out = i.mask + ":";
    for (const auto& [name, kind] : kind_names)
        if (i.kinds & kind) out += " " + std::string{name};
    return out + (i.except ? " (never ignored)" : "");
}

/// A nick alone is that nick from anywhere; a host, anyone from there.
std::string full_mask(std::string_view mask) {
    std::string out{mask};
    if (out.contains('!') || out.contains('@')) return out;
    return out.contains('.') ? "*!*@" + out : out + "!*@*";
}

void ignore(Answer& a, std::string_view args) {
    const auto mask = next_word(args);
    if (mask.empty()) {
        if (a.m.ignores.empty()) return a.say("Your ignore list is empty");
        for (const auto& i : a.m.ignores) a.say(describe(i));
        return;
    }
    Rules::Ignore rule{full_mask(mask), 0, false};
    bool quiet = false, forget = false;
    for (auto word = next_word(args); !word.empty(); word = next_word(args)) {
        if (same(word, "ALL")) for (const auto& k : kind_names) rule.kinds |= k.kind;
        else if (same(word, "UNIGNORE")) rule.except = true;
        else if (same(word, "QUIET")) quiet = true;
        else if (same(word, "NOSAVE")) forget = true;
        else if (const auto k = std::ranges::find_if(kind_names, [&](const auto& n) { return same(n.name, word); });
                 k != std::end(kind_names)) rule.kinds |= k->kind;
        else return a.say("There is no \"" + std::string{word} + "\" to ignore: it's PRIV, NOTI, CHAN, CTCP, DCC, INVI or ALL");
    }
    if (rule.kinds == 0) for (const auto& k : kind_names) rule.kinds |= k.kind;
    std::erase(a.m.unsaved, rule.mask);
    if (forget) a.m.unsaved.push_back(rule.mask);
    std::erase_if(a.m.ignores, [&](const auto& i) { return same(i.mask, rule.mask); });
    if (!quiet) a.say(describe(rule));
    a.m.ignores.push_back(std::move(rule));
    a.lists(File::ignores);
}

void unignore(Answer& a, std::string_view args) {
    const auto mask = next_word(args);
    if (mask.empty()) return a.say("Usage: /unignore <mask> [QUIET]");
    const bool quiet = same(next_word(args), "QUIET");
    const auto full = full_mask(mask);
    if (!std::erase_if(a.m.ignores, [&](const auto& i) { return same(i.mask, full); }))
        return a.say(full + " isn't on your ignore list");
    if (!quiet) a.say("No longer ignoring " + full);
    a.lists(File::ignores);
}

void notify(Answer& a, std::string_view args) {
    std::string networks;
    auto word = next_word(args);
    if (word == "-n") {
        networks = next_word(args);
        word = next_word(args);
        if (word.empty()) return a.say("Usage: /notify [-n network1[,network2,...]] [<nick>]");
    }
    if (word.empty()) {
        if (a.m.friends.empty()) return a.say("Your friends list is empty");
        for (const auto& f : a.m.friends) a.say(f.nick + (f.networks.empty() ? "" : " (" + f.networks + ")"));
        return;
    }
    for (; !word.empty(); word = next_word(args)) {
        if (std::erase_if(a.m.friends, [&](const auto& f) { return same(f.nick, word); })) {
            a.say(std::string{word} + " is off your friends list");
        } else {
            a.m.friends.push_back({std::string{word}, networks});
            a.say(std::string{word} + " is on your friends list");
        }
    }
    a.lists(File::friends);
}

Cmd changed(Model& m, std::string_view name) {
    if (name.starts_with("irc_") || name.starts_with("net_")) {
        apply_plans(m);
        apply_rules(m);
    }
    if (name.starts_with("dcc_") || name.starts_with("net_")) transfer_options(m);
    if (name.starts_with("identd")) m.identd_failed = false;
    std::vector<Cmd> cmds;
    if (name == "net_keyring") {
        m.keyring_fails = false, cmds.push_back(save(m, File::networks));
        if (!m.prefs.on(name)) cmds.push_back(ask_keyring(m));   // those it hasn't told us go back too
    }
    if (name == "net_proxy_pass" && m.prefs.text(name).empty() && !locked_away(m, m.proxy_secret)) m.proxy_secret.clear();
    cmds.push_back(save(m, File::prefs));
    cmds.push_back(report(m, Core::Changed{std::string{name}}));
    return Cmd::batch(std::move(cmds));
}

void set(Answer& a, std::string_view args) {
    bool quiet = false, empty = false;
    std::optional<std::string_view> value;
    auto name = next_word(args);
    for (; name.starts_with('-'); name = next_word(args)) {
        if (name == "-quiet") quiet = true;
        else if (name == "-e") empty = true;
        else if (name == "-on") value = "1";
        else if (name == "-off") value = "0";
        else return a.say("Usage: /set [-e] [-off|-on] [-quiet] <variable> [<value>]");
    }
    const auto show = [&](const Setting& s) {
        const bool secret = s.name.ends_with("_pass") && !a.m.prefs.text(s.name).empty();
        a.say(std::string{s.name} + " = " + (secret ? "(not shown)" : a.m.prefs.text(s.name)));
    };
    if (name.empty() || name.find_first_of("*?") != name.npos) {
        int found = 0;
        for (const auto& s : settings())
            if (name.empty() || client::mask_matches(name, s.name, irc::CaseMapping::ascii)) ++found, show(s);
        if (!found) a.say("No setting matches " + std::string{name});
        return;
    }
    const auto* s = find_setting(name);
    if (!s) return a.say("There is no setting " + std::string{name});
    if (!args.empty()) value = args;
    if (empty) value = "";
    if (!value) return show(*s);
    if (!a.m.prefs.set(name, *value))
        return a.say(std::string{name} + (s->kind == Setting::Kind::yes_no ? " is on or off" : " is a number"));
    a.cmds.push_back(changed(a.m, name));
    if (!quiet) show(*s);
}

void chanopt(Answer& a, std::string_view args) {
    const auto* net = a.m.hub.network(a.tab.net);
    const auto* b = net ? net->buffer(a.tab.buffer) : nullptr;
    if (!b || a.tab.buffer == client::BufferId::server) return a.say("/chanopt is for a channel or a private chat: type it in one");
    auto name = next_word(args);
    const bool quiet = name == "-quiet";
    if (quiet) name = next_word(args);
    const auto network = Core::name_of(a.m, a.tab.net);
    const auto show = [&](std::size_t i) {
        const auto on = a.m.tab_options.get(network, b->name, static_cast<TabOptions::Option>(i));
        a.say(std::string{TabOptions::names[i]} + " = " + (!on ? "as in Preferences" : *on ? "on" : "off"));
    };
    bool any = false;
    for (std::size_t i = 0; i < TabOptions::count; ++i) {
        const auto its = TabOptions::names[i];
        if (!name.empty() && !client::mask_matches(name, its, irc::CaseMapping::ascii)) continue;
        any = true;
        if (!args.empty()) {
            const auto is = [&](std::string_view w) { return same(args, w); };
            const bool on = is("on") || args == "1" || is("yes"), off = is("off") || args == "0" || is("no");
            if (!on && !off && !is("unset") && !is("{unset}") && !is("default")) return a.say("It's on, off or default");
            a.m.tab_options.set(network, b->name, static_cast<TabOptions::Option>(i), on || off ? std::optional{on} : std::nullopt);
        }
        if (!quiet || args.empty()) show(i);
    }
    if (!any) return a.say("There is no channel option " + std::string{name});
    if (!args.empty()) {
        a.m.text[std::to_underlying(File::tab_options)] = a.m.tab_options.text();
        a.save(File::tab_options);
    }
}

/// /identd <port> <username>
void identd(Answer& a, std::string_view args) {
    const auto port = next_word(args), user = next_word(args);
    int n = 0;
    std::from_chars(port.data(), port.data() + port.size(), n);
    if (n < 1 || n > 65535 || user.empty()) return a.say("Usage: /identd <port> <username>");
    net::identify(static_cast<unsigned short>(n), std::string{user});
}

/// /addserver <network> <host/port>
void add_server(Answer& a, std::string_view args) {
    const auto name = next_word(args), server = next_word(args);
    if (server.empty()) return a.say("Usage: /addserver <NewNetwork> <hostname/port>");
    auto it = std::ranges::find_if(a.m.networks, [&](const auto& n) { return same(n.name, name); });
    if (it == a.m.networks.end()) {
        a.m.networks.push_back({.name = std::string{name}});
        it = std::prev(a.m.networks.end());
        a.m.ids.push_back(a.m.hub.add({}));
    }
    if (!std::ranges::contains(it->servers, server)) it->servers.emplace_back(server);
    apply_plans(a.m);
    apply_rules(a.m);
    a.say("Added " + std::string{server} + " to " + it->name);
    a.save(File::networks);
}

// ── timers ──────────────────────────────────────────────────────────────────
std::string timer_key(int number) { return "timer:" + std::to_string(number); }

// (by hand: from_chars for a double needs macOS 26, and strtod goes by the locale)
std::optional<double> number_of(std::string_view s) {
    double n = 0, scale = 1;
    bool digits = false, point = false;
    for (const char c : s) {
        if (c == '.' && !point) { point = true; continue; }
        if (c < '0' || c > '9') return std::nullopt;
        digits = true;
        n = n * 10 + (c - '0');
        if (point) scale *= 10;
    }
    n /= scale;
    if (!digits || !(n <= 1e8)) return std::nullopt;
    return n;
}

void timer(Answer& a, std::string_view args) {
    constexpr std::string_view usage = "Usage: /timer [-refnum <num>] [-repeat <num>] <seconds> <command>, or /timer -delete <num>";
    auto& timers = a.m.timers;
    bool quiet = false;
    int number = 0, repeat = 1;
    auto word = next_word(args);
    if (word.empty()) {
        if (timers.empty()) return a.say("No timers are running");
        for (const auto& [n, t] : timers)
            a.say("Timer " + std::to_string(n) + ": every " + std::to_string(static_cast<double>(t.wait.count()) / 1000.0).substr(0, 6) +
                  " seconds, " + (t.left ? std::to_string(t.left) + " to go" : std::string{"for ever"}) + ": " + t.command);
        return;
    }
    for (; word.starts_with('-'); word = next_word(args)) {
        if (word == "-quiet") { quiet = true; continue; }
        const auto n = number_of(next_word(args));
        if (!n) return a.say(std::string{usage});
        if (word == "-refnum") number = static_cast<int>(*n);
        else if (word == "-repeat") repeat = static_cast<int>(*n);
        else if (word == "-delete") {
            const int which = static_cast<int>(*n);
            const bool was = timers.erase(which) > 0;
            a.cmds.push_back(Cmd::cancel(timer_key(which)));
            if (!quiet) a.say(was ? "Timer " + std::to_string(which) + " is off" : "There's no timer " + std::to_string(which));
            return;
        } else return a.say(std::string{usage});
    }
    const auto seconds = number_of(word);
    if (!seconds || args.empty()) return a.say(std::string{usage});
    if (number <= 0) number = timers.empty() ? 1 : timers.rbegin()->first + 1;
    // a tenth of a second at least: one that repeats at once would never let go
    const auto wait = std::max(100ms, std::chrono::milliseconds{static_cast<std::int64_t>(*seconds * 1000)});
    timers[number] = {a.tab, std::string{args}, wait, repeat};
    a.cmds.push_back(Cmd::after(timer_key(number), wait, Core::TimerDue{number}));
}

/// irc://host[:port]/channel[?key]. A '+' before the port is TLS, a '-' is without.
void open_url(Model& m, std::string_view rest) {
    const bool tls = same(rest.substr(0, 7), "ircs://");
    if (!tls && !same(rest.substr(0, 6), "irc://")) return;
    rest.remove_prefix(tls ? 7 : 6);
    while (rest.starts_with('/')) rest.remove_prefix(1);
    const auto slash = rest.find('/');
    std::string where{rest.substr(0, slash)};
    std::string channel = slash == rest.npos ? "" : unescape(rest.substr(slash + 1));
    if (const auto key = channel.find('?'); key != channel.npos) channel[key] = ' ';
    bool plain = !tls;
    if (const auto sign = where.find(":-"); sign != where.npos) plain = true, where.erase(sign + 1, 1);
    if (where.contains(":+")) plain = false;
    const auto to = client::parse_server((plain ? "-insecure " : "-ssl ") + where);
    if (!to) return;
    if (!channel.empty() && !std::string_view{"#&+!"}.contains(channel.front())) channel.insert(0, 1, '#');

    const auto now = wall_clock();
    for (const auto id : m.hub.networks()) {
        const auto here = [&](const client::Server& s) { return same(s.host, to->server.host); };
        if (!m.hub.network(id)->online() || !std::ranges::any_of(m.hub.plan(id)->servers, here)) continue;
        if (!channel.empty()) m.hub.input({id, client::BufferId::server}, "/join " + channel, now);
        return;
    }
    // one of the Network List's, by its name or a server of its: with its own
    // login and its own servers, whatever the link says of TLS
    const bool port_said = where.contains(':');
    for (const auto id : m.ids) {
        const auto& theirs = *m.hub.plan(id);
        const auto is_there = [&](const client::Server& s) { return same(s.host, to->server.host) && (!port_said || s.port == to->server.port); };
        if (theirs.servers.empty() || !(same(theirs.name, to->server.host) || std::ranges::any_of(theirs.servers, is_there))) continue;
        if (!channel.empty()) m.hub.join_later(id, channel);
        if (m.hub.phase(id) == client::Hub::Phase::off) m.hub.connect(id, now);
        return;
    }
    auto plan = plan_of(m, {});
    plan.name = to->server.host;
    plan.servers = {to->server};
    if (!channel.empty()) plan.settings.commands = {"join " + channel};   // as if typed: it comes to the front
    m.hub.connect(m.hub.add(std::move(plan)), now);
}

// ── the user's own commands (commands.conf) ───────────────────────────────

/// "NAME x", "CMD y".
std::vector<std::pair<std::string, std::string>> pairs(std::string_view text) {
    std::vector<std::pair<std::string, std::string>> out;
    while (!text.empty()) {
        auto line = client::next_item(text, '\n');
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (line.starts_with("NAME ")) out.emplace_back(line.substr(5), "");
        else if (line.starts_with("CMD ") && !out.empty()) out.back().second = line.substr(4);
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> user_commands(std::string_view text) {
    if (auto out = pairs(text); !out.empty()) return out;
    // docs/commands.md's table, for who has no file
    return {{"ACTION", "me &2"}, {"AME", "allchan me &2"}, {"AMSG", "allchan say &2"}, {"ANICK", "allserv nick &2"},
            {"BANLIST", "quote MODE %c +b"}, {"CHAT", "dcc chat %2"}, {"DIALOG", "query %2"}, {"DMSG", "msg =%2 &3"}, {"EXIT", "quit"},
            {"GREP", "lastlog -r -- &2"}, {"IGNALL", "ignore %2!*@* ALL"}, {"J", "join &2"}, {"KILL", "quote KILL %2 :&3"}, {"LEAVE", "part &2"},
            {"M", "msg &2"}, {"OMSG", "msg @%c &2"}, {"ONOTICE", "notice @%c &2"}, {"RAW", "quote &2"}, {"SERVHELP", "quote HELP"},
            {"SPING", "ping"}, {"SQUERY", "quote SQUERY %2 :&3"}, {"SSLSERVER", "server -ssl &2"}, {"SV", "echo nexchat %v %m"},
            {"UMODE", "mode %n &2"}, {"UPTIME", "quote STATS u"}, {"VER", "ctcp %2 VERSION"}, {"VERSION", "ctcp %2 VERSION"},
            {"WALLOPS", "quote WALLOPS :&2"}, {"WI", "quote WHOIS %2"}, {"WII", "quote WHOIS %2 %2"}};
}

/// %2 is the second word typed (the command's the first), &2 that and all after
/// it; %c the channel, %n our nick, %e the network, %v the version. Nothing if
/// a word it needs isn't there. In an answer to a CTCP: %s who asked, %d what.
std::optional<std::string> expand(const Model& m, Tab tab, std::string_view command, std::string_view typed, const client::happened::Ctcp* asked = nullptr) {
    const auto rest_from = [&](int n) {
        auto rest = typed;
        for (int i = 1; i < n; ++i) (void)next_word(rest);
        while (rest.starts_with(' ')) rest.remove_prefix(1);
        return rest;
    };
    const auto* net = m.hub.network(tab.net);
    const auto* buffer = net ? net->buffer(tab.buffer) : nullptr;
    std::string out;
    for (std::size_t i = 0; i < command.size(); ++i) {
        const char c = command[i], next = i + 1 < command.size() ? command[i + 1] : '\0';
        if ((c == '%' || c == '&') && next >= '1' && next <= '9') {
            auto rest = rest_from(next - '0');
            // "join &2" with nothing typed is "join", and says its usage
            if (rest.empty() && c == '%') return std::nullopt;
            out += c == '&' ? rest : next_word(rest);
            ++i;
        } else if (c == '%' && next) {
            ++i;
            switch (next) {
                case 'c': out += buffer ? buffer->name : ""; break;
                case 'n': out += net ? net->nick() : ""; break;
                case 'e': out += m.hub.plan(tab.net) ? m.hub.plan(tab.net)->name : ""; break;
                case 'v': out += NX_VERSION; break;
                case 'm': break;
                case 's': out += asked ? asked->who : "%s"; break;
                case 'd': out += asked ? typed : "%d"; break;
                case 't': out += time_text("%a %b %e %H:%M:%S %Y", wall_clock()); break;
                case '%': out += '%'; break;
                default: out += '%', out += next;
            }
        } else {
            out += c;
        }
    }
    return out;
}

/// What's typed, with the user's commands in place of their names. One that
/// uses a name of the user's again gets the built-in: no going in circles.
void type(Model& m, Tab tab, const std::string& text) {
    if (m.hooks && m.hooks->typed(m, tab, text)) return;
    if (text.starts_with('/')) {
        auto rest = std::string_view{text}.substr(1);
        const auto typed = rest;
        const auto name = next_word(rest);
        if (same(name, "recv") && m.hooks && m.hooks->listening()) {
            const auto line = m.hooks->said_again(rest);
            if (!m.hooks->line(m, tab.net, line)) m.hub.input(tab, "/recv " + line, wall_clock());
            return;
        }
        bool any = false;
        for (const auto& [theirs, command] : std::vector{m.commands}) {
            if (!same(theirs, name)) continue;
            any = true;
            if (const auto line = expand(m, tab, command, typed)) {
                const auto theirs_now = "/" + *line;
                if (!m.hooks || !m.hooks->typed(m, tab, theirs_now)) m.hub.input(tab, theirs_now, wall_clock());
            }
        }
        if (any) return;
    }
    m.hub.input(tab, text, wall_clock());
}

/// ctcpreply.conf: its commands instead of our answer.
void answer_ctcp(Model& m, const std::vector<client::Hub::NetEvent>& events) {
    for (const auto& [id, e] : events) {
        const auto* c = std::get_if<client::happened::Ctcp>(&e.what);
        if (!c || !c->ours) continue;
        const Tab tab{id, e.where};
        const auto words = c->command + (c->args.empty() ? "" : " " + c->args);
        for (const auto& [name, command] : pairs(m.text[std::to_underlying(File::ctcp_replies)]))
            if (same(name, c->command))
                if (const auto line = expand(m, tab, command, words, c)) type(m, tab, "/" + *line);
    }
}

/// The login of an account just made, for the next time: if there's none yet.
void keep_login(Model& m, std::vector<client::Hub::NetEvent>& events, std::vector<Cmd>& cmds) {
    for (std::size_t n = 0; n < events.size(); ++n) {
        const auto* r = std::get_if<client::happened::Registered>(&events[n].event.what);
        const auto it = std::ranges::find(m.ids, events[n].net);
        if (!r || it == m.ids.end()) continue;
        auto& entry = m.networks[static_cast<std::size_t>(it - m.ids.begin())];
        if (!entry.password.empty() || entry.password_unknown()) continue;
        entry.user = r->account, entry.password = r->password;
        entry.login = std::to_underlying(store::LoginMethod::sasl);
        apply_plans(m);
        cmds.push_back(save(m, File::networks));
    }
}

/// When we were last on each network, once a minute, and sooner when there's
/// more to see: after a crash what came since would be shown again.
void note_seen(Model& m, std::vector<Cmd>& cmds, bool now) {
    const auto t = wall_clock();
    if (!now && t - m.seen_saved < (m.shown_since ? 10s : 60s) && t >= m.seen_saved) return;
    m.seen_saved = t;
    m.shown_since = false;
    bool any = false;
    for (const auto id : m.hub.networks()) {
        const auto last = m.hub.network(id)->last_seen();
        const auto name = seen_name(m, id);
        if (last == client::Time{} || name.empty()) continue;
        auto& have = m.seen[name];
        if (last > have) have = last, any = true;
    }
    if (any) cmds.push_back(save(m, File::seen));
}

Cmd leave(Model& m, std::string_view why) {
    if (std::exchange(m.leaving, true)) return {};
    m.no_more_questions.request_stop();
    std::vector<Cmd> cmds;
    note_seen(m, cmds, true);
    m.hub.quit(why, wall_clock());
    cmds.push_back(Cmd::after("goodbye", 3s, Core::GiveUp{}));
    return Cmd::batch(std::move(cmds));
}

constexpr std::size_t most_lines = 32'000;   // docs/logging.md

std::string full(const Model& m, const std::string& path) { return std::filesystem::path{path}.is_absolute() ? path : m.dir + "/" + path; }

/// A tab that's new shows what it had last time.
void recall_opened(Model& m, const std::vector<client::Hub::NetEvent>& events) {
    for (const auto& [id, e] : events) {
        const Tab tab{id, e.where};
        if (std::holds_alternative<client::happened::BufferClosed>(e.what)) m.recalled.erase(tab);
        if (!std::holds_alternative<client::happened::BufferOpened>(e.what) || !m.recalled.insert(tab).second) continue;
        const auto* b = m.hub.network(id) ? m.hub.network(id)->buffer(e.where) : nullptr;
        if (!b || !Core::tab_on(m, tab, TabOptions::scrollback, "text_replay")) continue;
        const auto most = m.prefs.number("text_max_lines");
        m.to_keep.push_back({full(m, scrollback_path(Core::name_of(m, id), b->name)), {}, true, tab,
                             most > 0 ? std::min(static_cast<std::size_t>(most), most_lines) : most_lines});
    }
}

/// After every message: what came of it, for the UI.
Cmd settle(Model& m, std::vector<Cmd> cmds = {}) {
    if (m.ready) remember_typed(m);
    auto events = m.hub.take_events();
    answer_ctcp(m, events);
    keep_login(m, events, cmds);
    transfers_see(m, events);
    if (m.tell && !events.empty()) {   // in their order, with what a plugin does about them after
        recall_opened(m, events);
        m.tell(Core::Happened{std::exchange(events, {})});
    }
    for (auto& [tab, name, args] : m.hub.take_typed()) {
        Answer a{m, tab, cmds, events};
        if (name == "ignore") ignore(a, args);
        else if (name == "unignore") unignore(a, args);
        else if (name == "notify") notify(a, args);
        else if (name == "set") set(a, args);
        else if (name == "chanopt") chanopt(a, args);
        else if (name == "addserver") add_server(a, args);
        else if (name == "timer") timer(a, args);
        else if (transfers_typed(m, tab, name, args)) continue;
        else if (name == "identd") identd(a, args);
        else if (const auto exec = exec_command(m.programs, tab, name, args)) {
            if (!exec->text.empty()) a.say(exec->text);
        }
        else cmds.push_back(report(m, Core::Command{tab, std::move(name), std::move(args)}));
    }
    // changing the friends or leaving may have said something
    std::ranges::move(m.hub.take_events(), std::back_inserter(events));
    std::erase_if(m.programs, [&](const auto& p) {   // its tab is closed
        const auto* net = m.hub.network(p.first.net);
        return !net || !net->buffer(p.first.buffer);
    });
    for (const auto id : m.hub.take_held()) m.waiting.insert(id);
    if (!m.waiting.empty() && !m.leaving) cmds.push_back(ask_keyring(m));
    auto of_transfers = transfers_done(m, events);
    recall_opened(m, events);
    if (!events.empty()) cmds.push_back(report(m, Core::Happened{std::move(events)}));
    for (auto& out : of_transfers) cmds.push_back(report(m, std::move(out)));
    std::ranges::move(std::exchange(*m.late, {}), std::back_inserter(cmds));
    if (!m.keeping && !m.to_keep.empty()) {
        m.keeping = true;
        cmds.push_back(Cmd::task(&keep_all, std::exchange(m.to_keep, {})));
    }

    const bool writing = std::ranges::any_of(m.saving, &Model::Saving::now);
    if (m.leaving && !m.gone && !writing && !m.keeping && m.hub.links().empty()) {
        m.gone = true;
        cmds.push_back(Cmd::cancel("goodbye"));
        cmds.push_back(report(m, Core::Gone{}));
    }
    return Cmd::batch(std::move(cmds));
}

/// For who has no servlist.conf yet. Those with TLS were asked in December
/// 2026: each has a certificate that's good for its name.
std::vector<store::NetEntry> starter_networks() {
    constexpr std::pair<const char*, const char*> known[] = {
        {"ChatHispano", "irc.chathispano.com/+6697"}, {"DALnet", "irc.dal.net/+6697"}, {"EFnet", "irc.efnet.org/6667"},
        {"Ergo", "irc.ergo.chat/+6697"}, {"EsperNet", "irc.esper.net/+6697"}, {"GeekShed", "irc.geekshed.net/+6697"},
        {"hackint", "irc.hackint.org/+6697"}, {"Interlinked", "irc.interlinked.me/+6697"}, {"IRCnet", "open.ircnet.net/6667"},
        {"Libera.Chat", "irc.libera.chat/+6697"}, {"OFTC", "irc.oftc.net/+6697"}, {"QuakeNet", "irc.quakenet.org/6667"},
        {"Rizon", "irc.rizon.net/+6697"}, {"SlashNET", "irc.slashnet.org/+6697"}, {"Snoonet", "irc.snoonet.org/+6697"},
        {"SwiftIRC", "irc.swiftirc.net/+6697"}, {"tilde.chat", "irc.tilde.chat/+6697"}, {"Undernet", "irc.undernet.org/6667"},
    };
    std::vector<store::NetEntry> out;
    for (const auto& [name, server] : known) {
        auto& n = out.emplace_back();
        n.name = name;
        n.servers = {server};
        if (n.servers.front().contains('+')) n.flags |= store::NetEntry::use_tls;
    }
    return out;
}

/// People paste the raw log when they ask for help.
std::string without_password(std::string line) {
    std::string_view rest = line;
    if (rest.starts_with('@')) (void)next_word(rest);
    const bool echoed = rest.starts_with(':');
    if (echoed) (void)next_word(rest);
    const auto command = next_word(rest);
    if (command == "AUTHENTICATE") {
        if (rest == "*" || rest == "+" || rest == "PLAIN" || rest == "EXTERNAL" || rest.starts_with("SCRAM-")) return line;
    } else if (command == "BOUNCER") {   // ADDNETWORK name=x;pass=y;host=z
        for (auto at = line.find("pass=", line.size() - rest.size()); at != line.npos; at = line.find("pass=", at + 1))
            if (std::string_view{" ;:"}.contains(line[at - 1])) return line.replace(at + 5, std::min(line.find(';', at), line.size()) - at - 5, "***");
        return line;
    } else if (command == "PRIVMSG" || command == "NOTICE") {
        const auto to = next_word(rest);
        if (same(to, "BouncerServ")) {   // sasl set-plain "account" "password", network update -pass x
            const auto from = std::min({rest.find("set-plain"), rest.find("-pass"), rest.find("-connect-command")});
            if (from == rest.npos) return line;
            rest.remove_prefix(from);
        } else if (!same(to, "NickServ") && !same(to, "NS")) {
            return line;
        }
        (void)next_word(rest);   // IDENTIFY, REGISTER, GHOST…
        if (rest.empty()) return line;
    } else if (same(command, "NICKSERV") || same(command, "NS") || same(command, "AUTH")) {
        (void)next_word(rest);   // IDENTIFY; AUTH's account
        if (rest.empty()) return line;
    } else if (command == "OPER") {
        (void)next_word(rest);
    } else if (echoed || (command != "PASS" && command != "REGISTER")) {
        return line;
    }
    line.resize(line.size() - rest.size());
    return line + "***";
}

}  // namespace

bool Core::tab_on(const Model& m, Tab tab, TabOptions::Option o, std::string_view pref) {
    const auto* net = m.hub.network(tab.net);
    const auto* b = net ? net->buffer(tab.buffer) : nullptr;
    if (b && tab.buffer != client::BufferId::server)
        if (const auto on = m.tab_options.get(name_of(m, tab.net), b->name, o)) return *on;
    return m.prefs.on(pref);
}

std::string Core::name_of(const Model& m, client::NetId id) {
    if (id == m.blank) return "nexchat";
    if (const auto it = std::ranges::find(m.ids, id); it != m.ids.end()) return m.networks[static_cast<std::size_t>(it - m.ids.begin())].name;
    if (const auto* net = m.hub.network(id))
        if (const auto name = net->support().get("NETWORK"); name && !name->empty()) return std::string{*name};
    const auto* plan = m.hub.plan(id);
    return plan ? plan->name : "";
}

Core::Sub Core::subscribe(const Model& m) {
    if (!m.ready || m.gone) return Sub::none();
    constexpr auto wrap = [](int number, net::LinkEvent e) -> Msg {
        return FromLink{static_cast<std::uint32_t>(number), std::move(e)};
    };
    auto links = Sub::batch(client::hub_subs<wrap, Sub>(m.hub, Msg{Tick{}}), transfers_subs(m));
    std::vector<Sub> subs;
    subs.push_back(std::move(links));
    for (const auto& [tab, p] : m.programs)
        subs.push_back(Sub::stream("exec:" + std::to_string(p.number), [](jaal::Sink<Msg> out, std::stop_token stop, Tab t, int n, std::string command, std::shared_ptr<Program> program) {
            program->run(command, stop, [&](Program::Output o) { out.send(ProgramSaid{t, n, std::move(o)}); });
        }, tab, p.number, p.command, p.program));
    if (m.prefs.on("identd_server") && !m.identd_failed && !m.hub.links().empty())
        subs.push_back(Sub::stream("identd", [](jaal::Sink<Msg> out, std::stop_token stop, int port) {
            if (const auto over = net::run_identd(static_cast<unsigned short>(port), stop); !over) out.send(IdentdOver{over.error()});
        }, m.prefs.number("identd_port")));
    auto alarm = m.hooks ? m.hooks->alarm() : nullptr;
    if (!alarm) return Sub::batch(std::move(subs));
    subs.push_back(Sub::stream("hooks", [](jaal::Sink<Msg> out, std::stop_token stop, std::shared_ptr<Alarm> a) {
        a->wait(stop, [&] { out.send(HooksDue{}); });
    }, std::move(alarm)));
    return Sub::batch(std::move(subs));
}

Cmd Core::update(Model& m, ProgramSaid p) {
    const auto it = m.programs.find(p.tab);
    if (it == m.programs.end() || it->second.number != p.number) return {};
    std::vector<Cmd> cmds;
    if (it->second.to_channel) {
        for (const auto& line : p.output.lines)
            if (!line.empty()) m.hub.input(p.tab, "/say " + line, wall_clock());   // never a command of its own
    } else if (!p.output.lines.empty()) {
        cmds.push_back(report(m, Output{p.tab, std::move(p.output.lines)}));
    }
    if (p.output.ended) m.programs.erase(it);
    return settle(m, std::move(cmds));
}

/// Most often the port is below 1024, and only root may have it. Said once.
Cmd Core::update(Model& m, IdentdOver i) {
    m.identd_failed = true;
    return report(m, Trouble{"The ident server can't listen on port " + std::to_string(m.prefs.number("identd_port")) + ": " + i.error});
}

void Core::run(Model& m, Tab tab, const std::string& text) {
    type(m, tab, text);
    m.late->push_back(settle(m));
}
Cmd Core::update(Model& m, Settle) { return settle(m); }
Cmd Core::update(Model&, Work w) {
    return Cmd::task([](jaal::Sink<Msg> out, std::stop_token, Work job) { out.send(Done{job.run()}); }, std::move(w));
}
Cmd Core::update(Model& m, Done d) {
    if (d.then) d.then();
    return settle(m);
}
Cmd Core::update(Model& m, HooksDue) {
    if (m.hooks) m.hooks->due(m);
    return settle(m);
}
Cmd Core::update(Model& m, Transfer t) {
    transfer_do(m, t);
    return settle(m);
}
Cmd Core::update(Model& m, FromWire w) {
    transfer_wire(m, std::move(w));
    return settle(m);
}

// ── files ───────────────────────────────────────────────────────────────

Cmd Core::update(Model& m, Open o) {
    m.dir = std::move(o.dir);
    m.auto_connect = o.auto_connect && o.urls.empty();
    m.urls = std::move(o.urls);
    return Cmd::task(&read_all, m.dir);
}

Cmd Core::update(Model& m, Loaded l) {
    std::vector<Cmd> cmds;
    for (std::size_t i = 0; i < file_count; ++i) {
        if (l.error[i].empty()) continue;
        m.saving[i].never = true;   // it's there, and we don't know what's in it
        cmds.push_back(report(m, Trouble{std::string{file_names[i]} + ": " + l.error[i]}));
    }
    const auto text = [&](File f) -> std::string_view { return l.text[std::to_underlying(f)]; };
    const auto now = wall_clock();
    m.prefs = Prefs{store::Conf::parse(text(File::prefs)), l.user, l.home};
    m.ignores = store::parse_ignores(text(File::ignores));
    m.friends = store::parse_friends(text(File::friends));
    store::parse_sts(text(File::sts), m.hub.sts(), now);
    m.sts = store::sts_text(m.hub.sts());
    m.networks = store::parse_networks(text(File::networks));
    if (m.networks.empty() && l.error[std::to_underlying(File::networks)].empty()) m.networks = starter_networks();
    // one that's in the file too was put there after: it's the one that counts
    const auto in_keyring = [&](File f, const std::string& id, bool in_file) {
        if (!id.empty()) m.in_keyring[id] = {f, in_file ? std::optional<std::string>{""} : std::nullopt};
    };
    for (const auto& n : m.networks) in_keyring(File::networks, n.secret, !n.password.empty());
    m.proxy_secret = m.prefs.conf().get(proxy_secret_key);
    in_keyring(File::prefs, m.proxy_secret, !m.prefs.text("net_proxy_pass").empty());
    for (auto f = std::to_underlying(File::commands); f < file_count; ++f) m.text[f] = std::move(l.text[f]);
    m.commands = user_commands(m.text[std::to_underlying(File::commands)]);
    m.tab_options.load(m.text[std::to_underlying(File::tab_options)]);
    m.blank = m.hub.add(plan_of(m, {}));
    for (const auto& n : m.networks) m.ids.push_back(m.hub.add(plan_of(m, n)));
    m.seen = store::parse_last_seen(text(File::seen));
    *m.last_lines = std::move(l.last_lines);
    remember(m);
    apply_rules(m);
    transfer_options(m);
    m.ready = true;
    if (m.auto_connect)
        for (std::size_t i = 0; i < m.networks.size(); ++i)
            if (m.networks[i].has(store::NetEntry::auto_connect)) m.hub.connect(m.ids[i], now);
    for (auto& url : std::exchange(m.urls, {})) open_url(m, url);
    cmds.push_back(ask_keyring(m));
    put_in_place(m, cmds);
    cmds.push_back(report(m, Ready{}));
    return settle(m, std::move(cmds));
}

Cmd Core::update(Model& m, Written w) {
    std::vector<Cmd> cmds;
    auto& s = m.saving[std::to_underlying(w.file)];
    s.now = false;
    if (!w.error.empty())
        cmds.push_back(report(m, Trouble{std::string{file_names[std::to_underlying(w.file)]} + ": " + w.error}));
    for (auto& k : w.kept) m.in_keyring[k.id] = {w.file, std::move(k.text)};
    for (const auto& id : w.forgotten) m.in_keyring.erase(id);
    // once, and not again with every save: it would ask the person each time
    if (!w.not_kept.empty() && !std::exchange(m.keyring_fails, true) && !m.leaving)
        cmds.push_back(report(m, Trouble{"Passwords can't go to the keyring: " + w.not_kept + ".\n\nThey are in " +
                                         file_names[std::to_underlying(w.file)] + " as plain text."}));
    if (std::exchange(s.again, false)) cmds.push_back(save(m, w.file));
    return settle(m, std::move(cmds));
}

Cmd Core::update(Model& m, Unlocked u) {
    std::vector<Cmd> cmds;
    m.unlocking = false;
    for (auto& [id, text] : u.found)
        if (const auto it = m.in_keyring.find(id); it != m.in_keyring.end()) it->second.text = text;
    // one that was typed in the meantime stays
    for (auto& n : m.networks)
        if (const auto it = u.found.find(n.secret); it != u.found.end() && n.password.empty()) n.password = it->second;
    if (const auto it = u.found.find(m.proxy_secret); it != u.found.end() && m.prefs.text("net_proxy_pass").empty()) {
        m.prefs.set("net_proxy_pass", it->second);
        transfer_options(m);
        cmds.push_back(report(m, Changed{"net_proxy_pass"}));
    }
    apply_plans(m);
    const auto& blank = *m.hub.plan(m.blank);
    for (const auto id : m.hub.networks()) {   // from /server and links
        auto plan = *m.hub.plan(id);
        if (std::ranges::contains(m.ids, id) || !plan.proxy_held || blank.proxy_held) continue;
        plan.proxy = blank.proxy, plan.proxy_held = false;
        m.hub.plan(id, std::move(plan));
    }
    std::string without;
    for (const auto id : std::exchange(m.waiting, {})) {
        const auto* plan = m.hub.plan(id);
        if (!plan || m.leaving) continue;
        if (!plan->login_held && !plan->proxy_held) {
            if (m.hub.phase(id) == client::Hub::Phase::off) m.hub.connect(id, wall_clock());
        } else without += (without.empty() ? "" : ", ") + plan->name;
    }
    if (!without.empty())
        cmds.push_back(report(m, Trouble{"Not connected without a password: " + without + ".\n\n" +
            (u.error.empty() ? "The keyring doesn't have it. Type it again in the Network List, or in the settings if it's the proxy's."
                             : "The keyring can't be read: " + u.error + ". Connect again to try once more.")}));
    else if (!u.error.empty() && !m.prefs.on("net_keyring") && !m.leaving)
        cmds.push_back(report(m, Trouble{"Passwords are still in the keyring: " + u.error + ".\n\nThey go back into the files once it's unlocked."}));
    put_in_place(m, cmds);
    return settle(m, std::move(cmds));
}

// ── connections ─────────────────────────────────────────────────────────

Cmd Core::update(Model& m, FromLink l) {
    std::vector<Cmd> cmds;
    if (auto* got = std::get_if<net::Lines>(&l.event))
        for (auto& line : got->lines) line = m.hub.decode(l.number, line);
    if (const auto net = m.hub.net_of(l.number)) {
        transfers_link(m, *net, l.event);
        if (const auto* got = std::get_if<net::Lines>(&l.event)) {
            Raw raw{*net, false, {}};
            for (const auto& line : got->lines) raw.lines.push_back(without_password(line));
            cmds.push_back(report(m, std::move(raw)));
        } else if (auto* sent = std::get_if<net::Sent>(&l.event)) {
            for (auto& line : sent->lines) line = without_password(m.hub.decode(l.number, line));
            cmds.push_back(report(m, Raw{*net, true, std::move(sent->lines)}));
            return settle(m, std::move(cmds));
        }
    }
    // a plugin sees each line before it's anything, and what the ones before it did
    if (auto* got = std::get_if<net::Lines>(&l.event); got && m.hooks && m.hooks->listening()) {
        for (auto& line : got->lines) {
            const auto net = m.hub.net_of(l.number);
            if (!net) break;
            if (!m.hooks->line(m, *net, line)) m.hub.on_link(l.number, net::Lines{{std::move(line)}}, wall_clock());
            cmds.push_back(settle(m));
        }
        return Cmd::batch(std::move(cmds));
    }
    m.hub.on_link(l.number, std::move(l.event), wall_clock());
    return settle(m, std::move(cmds));
}

Cmd Core::update(Model& m, Tick) {
    m.hub.tick(wall_clock());
    std::vector<Cmd> cmds;
    if (auto sts = store::sts_text(m.hub.sts()); sts != m.sts) {
        m.sts = std::move(sts);
        cmds.push_back(save(m, File::sts));
    }
    note_seen(m, cmds, false);
    return settle(m, std::move(cmds));
}

Cmd Core::update(Model& m, Connect c) {
    m.hub.connect(c.net, wall_clock());
    return settle(m);
}

Cmd Core::update(Model& m, ConnectRow c) {
    if (c.row < m.ids.size()) m.hub.connect(m.ids[c.row], wall_clock());
    return settle(m);
}

Cmd Core::update(Model& m, OpenUrl o) {
    if (m.ready) open_url(m, o.url);
    else m.urls.push_back(std::move(o.url));
    return settle(m);
}

Cmd Core::update(Model& m, SetNetworks s) {
    for (const auto old : m.ids) {
        const bool kept = std::ranges::contains(s.rows, old, &Row::id);
        // one we're on stays until it's left, in the list or not
        if (!kept && m.hub.phase(old) == client::Hub::Phase::off) m.hub.remove(old);
    }
    m.networks.clear();
    m.ids.clear();
    for (auto& [id, entry] : s.rows) {
        // edited before the keyring told us
        if (const auto it = m.in_keyring.find(entry.secret); entry.password.empty() && it != m.in_keyring.end())
            entry.password = it->second.text.value_or("");
        auto plan = plan_of(m, entry);
        if (m.hub.network(id)) m.hub.plan(id, std::move(plan));
        else id = m.hub.add(std::move(plan));
        m.ids.push_back(id);
        m.networks.push_back(std::move(entry));
    }
    for (const auto id : m.ids)
        if (!m.hub.network(id)->online()) remember(m, id);
    apply_rules(m);
    std::vector<Cmd> cmds;
    cmds.push_back(save(m, File::networks));
    return settle(m, std::move(cmds));
}

Cmd Core::update(Model& m, SetFile s) {
    if (s.file == File::commands) m.commands = user_commands(s.text);
    m.text[std::to_underlying(s.file)] = std::move(s.text);
    if (s.file == File::ctcp_replies) apply_rules(m);
    std::vector<Cmd> cmds;
    cmds.push_back(save(m, s.file));
    return settle(m, std::move(cmds));
}

Cmd Core::update(Model& m, Disconnect d) {
    m.waiting.erase(d.net);
    m.hub.disconnect(d.net, d.why, wall_clock());
    return settle(m);
}

Cmd Core::update(Model& m, NetworkBack) {
    m.hub.network_back(wall_clock());
    return settle(m);
}

/// An away you set yourself is left alone either way.
Cmd Core::update(Model& m, Locked l) {
    const auto now = wall_clock();
    if (!l.on) {
        for (const auto id : std::exchange(m.locked_away, {})) m.hub.back(id, now);
    } else if (m.prefs.on("away_on_lock")) {
        for (const auto id : m.hub.networks()) {
            const auto* net = m.hub.network(id);
            if (net->online() && !net->away() && m.locked_away.insert(id).second) m.hub.input({id, client::BufferId::server}, "/away", now);
        }
    }
    return settle(m);
}

Cmd Core::update(Model& m, Quit q) {
    std::vector<Cmd> cmds;
    cmds.push_back(leave(m, q.why));
    return settle(m, std::move(cmds));
}

Cmd Core::update(Model& m, TimerDue t) {
    const auto it = m.timers.find(t.number);
    if (it == m.timers.end()) return {};
    auto& timer = it->second;
    const auto tab = timer.tab;
    const auto command = "/" + timer.command;
    std::vector<Cmd> cmds;
    if (timer.left == 1) m.timers.erase(it);
    else {
        if (timer.left) --timer.left;
        cmds.push_back(Cmd::after(timer_key(t.number), timer.wait, TimerDue{t.number}));
    }
    type(m, tab, command);
    return settle(m, std::move(cmds));
}

Cmd Core::update(Model& m, Keep k) {
    for (const auto& s : k.lines) {
        const auto* net = m.hub.network(s.tab.net);
        const auto* b = net ? net->buffer(s.tab.buffer) : nullptr;
        if (!b) continue;
        const bool logging = tab_on(m, s.tab, TabOptions::logging, "irc_logging"), again = tab_on(m, s.tab, TabOptions::scrollback, "text_replay");
        const bool server = s.tab.buffer == client::BufferId::server;
        const auto name = name_of(m, s.tab.net);
        if (again && !server) {
            const auto path = scrollback_path(name, b->name);
            auto& newest = (*m.last_lines)[path];
            newest = std::max<client::Time>(newest, std::chrono::floor<std::chrono::seconds>(s.at));
            m.shown_since = true;
            m.to_keep.push_back({full(m, path), scrollback_line(s), false, s.tab, 0});
        }
        if (!logging || s.fetched || s.tab.net == m.blank) continue;
        const auto* plan = m.hub.plan(s.tab.net);
        const auto path = full(m, log_path(m.prefs.text("irc_logmask"), name, plan && !plan->servers.empty() ? plan->servers.front().host : name,
                                           server ? "server" : b->name, wall_clock()));
        if (m.logs.insert(path).second)
            m.to_keep.push_back({path, "**** BEGIN LOGGING AT " + time_text("%a %b %e %H:%M:%S %Y", wall_clock()) + "\n\n", false, s.tab, 0});
        m.to_keep.push_back({path, log_line(s, m.prefs), false, s.tab, 0});
    }
    return settle(m);
}

Cmd Core::update(Model& m, Kept k) {
    m.keeping = false;
    std::vector<Cmd> cmds;
    if (!k.error.empty() && !std::exchange(m.keep_failed, true)) cmds.push_back(report(m, Trouble{std::move(k.error)}));   // once
    for (auto& r : k.read)
        if (!r.lines.empty()) cmds.push_back(report(m, std::move(r)));
    return settle(m, std::move(cmds));
}

Cmd Core::update(Model& m, GiveUp) {
    if (std::exchange(m.gone, true)) return {};
    return report(m, Gone{});
}

// ── the person ──────────────────────────────────────────────────────────

Cmd Core::update(Model& m, Input i) {
    type(m, i.tab, i.text);
    return settle(m);
}
Cmd Core::update(Model& m, Focus f) {
    m.hub.focus(f.tab, wall_clock());
    return settle(m);
}
Cmd Core::update(Model& m, Typing t) {
    m.hub.typing(t.tab, t.text, wall_clock());
    return settle(m);
}
Cmd Core::update(Model& m, Older o) {
    m.hub.older(o.tab, o.oldest, wall_clock());
    return settle(m);
}
Cmd Core::update(Model& m, CloseTab c) {
    m.hub.close(c.tab, wall_clock());
    return settle(m);
}
Cmd Core::update(Model& m, Reply r) {
    m.hub.reply(r.tab, r.msgid, r.text, wall_clock());
    return settle(m);
}
Cmd Core::update(Model& m, React r) {
    m.hub.react(r.tab, r.msgid, r.emoji, r.add, wall_clock());
    return settle(m);
}
Cmd Core::update(Model& m, SetPref s) {
    std::vector<Cmd> cmds;
    if (m.prefs.set(s.name, s.value)) cmds.push_back(changed(m, s.name));
    else cmds.push_back(report(m, Changed{s.name}));   // whoever asked waits for it: it's as it was
    return settle(m, std::move(cmds));
}

}  // namespace nx::app
