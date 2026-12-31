// SPDX-License-Identifier: MIT
// The UI's lists: networks, ignores, friends, bans, mentions, links.
#include <algorithm>
#include <cstring>
#include <utility>

#include "shell.hpp"

using namespace nx::app;
using namespace nx;
using client::next_item;
using store::LoginMethod, store::NetEntry;

namespace {

std::string_view view(const char* s) { return s ? s : ""; }
char* copy(std::string_view s) { return ::strdup(std::string{s}.c_str()); }

// ── the Network List ────────────────────────────────────────────────────

/// As the window's list has them.
constexpr std::pair<const char*, LoginMethod> logins[] = {
    {"Default", LoginMethod::standard},
    {"SASL PLAIN (username + password)", LoginMethod::sasl},
    {"SASL EXTERNAL (cert)", LoginMethod::sasl_external},
    {"SASL SCRAM-SHA-1", LoginMethod::scram_sha1},
    {"SASL SCRAM-SHA-256", LoginMethod::scram_sha256},
    {"SASL SCRAM-SHA-512", LoginMethod::scram_sha512},
    {"Server password (/PASS password)", LoginMethod::server_password},
    {"NickServ (/MSG NickServ + password)", LoginMethod::msg_nickserv},
    {"NickServ (/NICKSERV + password)", LoginMethod::nickserv},
    {"Challenge Auth (username + password)", LoginMethod::challenge_auth},
    {"Custom\xe2\x80\xa6 (connect commands)", LoginMethod::custom},
};

const std::vector<NetEntry>& networks() { return shell().core->networks; }
std::size_t count() { return shell().rows ? shell().rows->size() : networks().size(); }
const NetEntry* entry(int i) {
    if (i < 0 || static_cast<std::size_t>(i) >= count()) return nullptr;
    return shell().rows ? &(*shell().rows)[static_cast<std::size_t>(i)].entry : &networks()[static_cast<std::size_t>(i)];
}
/// To change: Core gets it all when update ends (terminal.cpp, or its like).
std::vector<Core::Row>& rows() {
    auto& s = shell();
    if (!s.rows) {
        s.rows.emplace();
        for (std::size_t i = 0; i < networks().size(); ++i) s.rows->push_back({s.core->ids[i], networks()[i]});
    }
    return *s.rows;
}

std::string joined(const std::vector<std::string>& lines) {
    std::string out;
    for (const auto& l : lines) out += (out.empty() ? "" : "\n") + l;
    return out;
}
std::vector<std::string> lines_of(const char* text) {
    std::vector<std::string> out;
    for (auto rest = view(text); !rest.empty();)
        if (const auto line = next_item(rest, '\n'); !line.empty()) out.emplace_back(line);
    return out;
}

std::string full_mask(std::string_view mask) {
    std::string m{mask};
    return m.contains('!') || m.contains('@') ? m : m + "!*@*";
}
void command(std::string text) { shell().input({shell().core->blank, client::BufferId::server}, std::move(text)); }

}  // namespace

extern "C" {

const char* const* nx_core_login_names(void) {
    static const auto names = [] {
        std::vector<const char*> v;
        for (const auto& [name, method] : logins) v.push_back(name);
        v.push_back(nullptr);
        return v;
    }();
    return names.data();
}

int nx_core_net_count(void) { return static_cast<int>(count()); }
void nx_core_net_get(int i, nx_net* out) {
    *out = {};
    static const NetEntry none;
    const auto& n = entry(i) ? *entry(i) : none;
    if (n.password_unknown()) shell().not_shown.insert(n.secret);
    else shell().not_shown.erase(n.secret);
    std::vector<std::string> channels;
    for (const auto& c : n.channels) channels.push_back(c.key.empty() ? c.name : c.name + " " + c.key);
    out->name = copy(n.name), out->nick = copy(n.nick), out->nick2 = copy(n.nick2), out->user = copy(n.user);
    out->real = copy(n.realname), out->pass = copy(n.password), out->encoding = copy(n.encoding.empty() ? "UTF-8" : n.encoding);
    out->servers = copy(joined(n.servers)), out->autojoin = copy(joined(channels)), out->commands = copy(joined(n.commands));
    const auto it = std::ranges::find(logins, static_cast<LoginMethod>(n.login), &std::pair<const char*, LoginMethod>::second);
    out->login = it == std::end(logins) ? 0 : static_cast<int>(it - std::begin(logins));
    out->use_global = n.has(NetEntry::use_global), out->ssl = n.has(NetEntry::use_tls), out->cycle = n.has(NetEntry::cycle);
    out->auto_connect = n.has(NetEntry::auto_connect), out->allow_invalid = n.has(NetEntry::allow_invalid);
    out->favorite = n.has(NetEntry::favorite), out->proxy = n.has(NetEntry::use_proxy);
}
void nx_core_net_free(nx_net* n) {
    for (char* s : {n->name, n->nick, n->nick2, n->user, n->real, n->pass, n->encoding, n->servers, n->autojoin, n->commands}) std::free(s);
    *n = {};
}
void nx_core_net_set(int i, const nx_net* in) {
    if (!entry(i)) return;
    auto n = *entry(i);
    n.name = view(in->name), n.nick = view(in->nick), n.nick2 = view(in->nick2), n.user = view(in->user);
    n.realname = view(in->real), n.encoding = view(in->encoding);
    // empty because the keyring was still locked isn't cleared
    if (!view(in->pass).empty() || !shell().not_shown.contains(n.secret)) n.set_password(view(in->pass));
    n.servers = lines_of(in->servers);
    n.commands = lines_of(in->commands);
    n.channels.clear();
    for (const auto& line : lines_of(in->autojoin)) {
        std::string_view rest = line;
        const auto name = client::next_word(rest);
        if (!name.empty()) n.channels.push_back({std::string{name}, std::string{rest}});
    }
    // a method we don't know stays, unless another was chosen
    const auto known = [&](int login) { return std::ranges::contains(logins, static_cast<LoginMethod>(login), &std::pair<const char*, LoginMethod>::second); };
    if (in->login > 0 || known(n.login)) n.login = std::to_underlying(logins[static_cast<std::size_t>(std::clamp(in->login, 0, 10))].second);
    const auto flag = [&](NetEntry::Flag f, int on) { n.flags = on ? n.flags | f : n.flags & ~static_cast<unsigned>(f); };
    flag(NetEntry::use_global, in->use_global), flag(NetEntry::use_tls, in->ssl), flag(NetEntry::cycle, in->cycle);
    flag(NetEntry::auto_connect, in->auto_connect), flag(NetEntry::allow_invalid, in->allow_invalid);
    flag(NetEntry::favorite, in->favorite), flag(NetEntry::use_proxy, in->proxy);
    if (n == *entry(i)) return;
    rows()[static_cast<std::size_t>(i)].entry = std::move(n);
}
int nx_core_net_add(const char* name) {
    Core::Row row;
    row.entry.name = view(name);
    row.entry.flags |= NetEntry::use_tls;
    row.entry.servers = {"newserver/+6697"};
    rows().insert(rows().begin(), std::move(row));
    return 0;
}
void nx_core_net_remove(int i) { if (entry(i)) rows().erase(rows().begin() + i); }
void nx_core_net_sort(void) {
    std::ranges::stable_sort(rows(), {}, [](const Core::Row& r) { return irc::fold(r.entry.name, irc::CaseMapping::ascii); });
}
void nx_core_net_connect(int i) { if (entry(i)) shell().ask(Core::ConnectRow{static_cast<std::size_t>(i)}); }
int nx_core_buffer_netlist_index(nx_key buf) {
    const auto& ids = shell().core->ids;
    const auto it = std::ranges::find(ids, tab_of(buf).net);
    return it == ids.end() ? -1 : static_cast<int>(it - ids.begin());
}

void nx_core_user_get(char** nick1, char** nick2, char** nick3, char** user) {
    const auto& p = shell().core->prefs;
    *nick1 = copy(p.text("irc_nick1")), *nick2 = copy(p.text("irc_nick2")), *nick3 = copy(p.text("irc_nick3")), *user = copy(p.text("irc_user_name"));
}
void nx_core_user_set(const char* nick1, const char* nick2, const char* nick3, const char* user) {
    for (const auto& [name, value] : {std::pair{"irc_nick1", nick1}, {"irc_nick2", nick2}, {"irc_nick3", nick3}, {"irc_user_name", user}})
        if (value && shell().core->prefs.text(name) != value) nx_core_pref_set_str(name, value);
}

// ── the Channel List ────────────────────────────────────────────────────

void nx_core_chanlist_refresh(nx_key net, const char* filter) {
    const auto id = tab_of(net).net;
    shell().listing.insert(id);
    nx_ui_chanlist_begin(key_of(id));
    shell().input({id, client::BufferId::server}, "/list" + (filter && *filter ? " " + std::string{filter} : ""));
}
void nx_core_chanlist_closed(nx_key net) { shell().listing.erase(tab_of(net).net); }

// ── ignores and friends ─────────────────────────────────────────────────

int nx_core_ignore_count(void) { return static_cast<int>(shell().core->ignores.size()); }
const char* nx_core_ignore_get(int i, int* flags) {
    const auto& all = shell().core->ignores;
    if (i < 0 || static_cast<std::size_t>(i) >= all.size()) return nullptr;
    const auto& rule = all[static_cast<std::size_t>(i)];
    *flags = rule.kinds | (rule.except ? NX_IG_UNIG : 0);
    return rule.mask.c_str();
}
void nx_core_ignore_set(const char* mask, int flags) {
    if (!mask || !*mask) return;
    std::string kinds;
    for (const auto& [bit, name] : {std::pair{NX_IG_PRIV, " PRIV"}, {NX_IG_NOTI, " NOTI"}, {NX_IG_CHAN, " CHAN"}, {NX_IG_CTCP, " CTCP"},
                                    {NX_IG_INVI, " INVI"}, {NX_IG_DCC, " DCC"}, {NX_IG_UNIG, " UNIGNORE"}})
        if (flags & bit) kinds += name;
    if (kinds.empty()) return nx_core_ignore_remove(mask);
    command("/ignore " + std::string{mask} + kinds + " QUIET");
}
void nx_core_ignore_remove(const char* mask) { if (mask && *mask) command("/unignore " + std::string{mask} + " QUIET"); }
int nx_core_ignored(const char* mask) {
    const auto full = full_mask(view(mask));
    return std::ranges::any_of(shell().core->ignores, [&](const auto& i) { return irc::same_name(i.mask, full, irc::CaseMapping::ascii); });
}

int nx_core_notify_count(void) { return static_cast<int>(shell().core->friends.size()); }
const char* nx_core_notify_get(int i, const char** networks, int* online, long* seen) {
    const auto& all = shell().core->friends;
    if (i < 0 || static_cast<std::size_t>(i) >= all.size()) return nullptr;
    const auto& f = all[static_cast<std::size_t>(i)];
    const auto key = irc::fold(f.nick, irc::CaseMapping::ascii);
    if (networks) *networks = f.networks.c_str();
    if (online) *online = std::ranges::any_of(shell().online, [&](const auto& o) { return o.second == key; });
    if (seen) *seen = 0;
    return f.nick.c_str();
}
static bool is_friend(std::string_view nick) {
    return std::ranges::any_of(shell().core->friends, [&](const auto& f) { return irc::same_name(f.nick, nick, irc::CaseMapping::ascii); });
}
void nx_core_notify_add(const char* name, const char* networks) {
    if (!name || !*name || is_friend(name)) return;
    command("/notify " + (networks && *networks ? "-n " + std::string{networks} + " " : "") + name);
}
void nx_core_notify_remove(const char* name) { if (name && is_friend(name)) command("/notify " + std::string{name}); }

// ── the Ban List ────────────────────────────────────────────────────────

static constexpr std::string_view ban_modes = "beIq";
const char* nx_core_ban_kind_name(int kind) { static constexpr const char* names[] = {"Bans", "Exempts", "Invites", "Quiets"}; return names[kind & 3]; }
const char* nx_core_ban_kind_type(int kind) { static constexpr const char* names[] = {"Ban", "Exempt", "Invite", "Quiet"}; return names[kind & 3]; }
int nx_core_ban_capable(nx_key buf) {
    const auto* net = shell().network(tab_of(buf).net);
    int bits = 0;
    for (int i = 0; net && i < NX_BAN_KINDS; ++i)
        if (net->support().is_list(ban_modes[static_cast<std::size_t>(i)])) bits |= 1 << i;
    return bits;
}
int nx_core_ban_is_op(nx_key buf) {
    const auto tab = tab_of(buf);
    const auto* b = shell().buffer(tab);
    const auto* net = shell().network(tab.net);
    if (!b || !net) return 0;
    const auto me = b->members.find(irc::fold(net->nick(), net->support().casemapping()));
    return me != b->members.end() && me->second.find_first_of("qaoh") != std::string::npos;
}
int nx_core_ban_checkable(nx_key buf) { return nx_core_ban_is_op(buf) ? nx_core_ban_capable(buf) : nx_core_ban_capable(buf) & 0b1001; }
int nx_core_ban_refresh(nx_key buf, int kinds) {
    const auto tab = tab_of(buf);
    const auto* b = shell().buffer(tab);
    const auto* net = shell().network(tab.net);
    if (!b || !net || !net->online()) return 0;
    shell().bans = {tab, 0};
    for (int i = 0; i < NX_BAN_KINDS; ++i) {
        if (!(kinds >> i & 1)) continue;
        ++shell().bans.waiting;
        shell().input(tab, "/quote MODE " + b->name + " +" + ban_modes[static_cast<std::size_t>(i)]);
    }
    return 1;
}
void nx_core_ban_remove(nx_key buf, const char* const* masks, const int* kinds, int n) {
    const auto tab = tab_of(buf);
    const auto* b = shell().buffer(tab);
    const auto* net = shell().network(tab.net);
    if (!b || !net) return;
    const int most = std::clamp(net->support().number("MODES", 3), 1, 12);
    for (int i = 0; i < n; i += most) {
        std::string modes = "-", args;
        for (int j = i; j < std::min(n, i + most); ++j) modes += ban_modes[static_cast<std::size_t>(kinds[j] & 3)], args += " " + std::string{view(masks[j])};
        shell().input(tab, "/quote MODE " + b->name + " " + modes + args);
    }
}
void nx_core_ban_closed(nx_key) { shell().bans = {}; }

// ── links and mentions ──────────────────────────────────────────────────

int nx_core_url_enabled(void) { return nx_core_pref_int("url_grabber"); }
char** nx_core_urls(void) {
    const auto& urls = shell().urls;
    auto** v = static_cast<char**>(std::calloc(urls.size() + 1, sizeof(char*)));
    for (std::size_t i = 0; i < urls.size(); ++i) v[i] = copy(urls[i]);
    return v;
}
void nx_core_urls_clear(void) { shell().urls.clear(); }
int nx_core_urls_save(const char* path) {
    std::string text;
    for (const auto& u : shell().urls) text += u + "\n";
    return store::write_file(view(path), text).has_value();
}

int nx_core_mention_count(void) { return static_cast<int>(shell().mentions.size()); }
void nx_core_mention_get(int i, nx_mention* out) {
    const auto& m = shell().mentions[static_cast<std::size_t>(i)];
    *out = {std::chrono::system_clock::to_time_t(m.at), m.where.c_str(), m.who.c_str(), m.text.c_str(),
            shell().tabs.contains(m.tab) ? key_of(m.tab) : 0};
}
void nx_core_mentions_clear(void) { shell().mentions.clear(); nx_ui_mentions_changed(); }

}  // extern "C"
