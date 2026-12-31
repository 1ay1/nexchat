// SPDX-License-Identifier: MIT
// What stays online for us: soju (soju.im/bouncer-networks, soju.im/search),
// ZNC (its *status and *controlpanel), and networks that do it themselves
// (draft/persistence). docs/bouncer.md is what a person sees of it.
#include "bouncer.hpp"

#include <algorithm>
#include <charconv>
#include <utility>

#include "network.hpp"

namespace nx::client {
namespace {

using Kind = Bouncer::Kind;

constexpr std::size_t most_networks = 500;   // no person is on that many
constexpr std::size_t most_text = 300;       // of a name: it ends up in the Network List

bool same(std::string_view a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::ascii); }

/// Goes into a line, and for ZNC into a command, as one word.
bool is_word(std::string_view s) { return !s.empty() && s.find_first_of(" \r\n:;") == s.npos; }

int number(std::string_view s) {
    int n = 0;
    std::from_chars(s.data(), s.data() + s.size(), n);
    return n;
}

/// Any server can send these, and they end up in the Network List's file: a
/// newline would start a line of its own there.
std::string tidy(std::string s) {
    for (char& c : s)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
    if (s.size() > most_text) s.resize(cut(s, most_text).front().size());
    return s;
}

/// "name=Libera;host=irc.libera.chat;state=connected"; only what changed.
void apply(Bouncer::Net& n, std::string_view attributes) {
    while (!attributes.empty()) {
        auto value = next_item(attributes, ';');
        const auto what = next_item(value, '=');
        auto text = tidy(irc::unescape_tag(value));
        if (what == "name") n.name = std::move(text);
        else if (what == "host") n.host = std::move(text);
        else if (what == "nickname") n.nick = std::move(text);
        else if (what == "username") n.username = std::move(text);
        else if (what == "realname") n.realname = std::move(text);
        else if (what == "state") n.state = std::move(text);
        else if (what == "error") n.error = std::move(text);
        else if (what == "port") n.port = std::clamp(number(text), 0, 65535);
        else if (what == "tls") n.tls = text != "0";
    }
    if (n.state == "connected") n.error.clear();
}

/// "| ergo | Yes | irc.libera.chat | ayush | 3 |"
std::vector<std::string> cells(std::string_view row) {
    std::vector<std::string> out;
    row.remove_prefix(1);
    while (!row.empty()) {
        auto cell = next_item(row, '|');
        while (cell.starts_with(' ')) cell.remove_prefix(1);
        while (cell.ends_with(' ')) cell.remove_suffix(1);
        out.push_back(tidy(std::string{cell}));
    }
    return out;
}

}  // namespace

std::string_view name_of(Kind k) noexcept {
    switch (k) {
        case Kind::soju: return "soju";
        case Kind::znc: return "ZNC";
        case Kind::persist: return "the network itself";
        case Kind::none: break;
    }
    return "";
}

const Bouncer::Net* Bouncer::find(std::string_view name) const {
    auto it = std::ranges::find_if(networks, [&](const Net& n) { return same(n.label(), name); });
    if (it == networks.end()) it = std::ranges::find(networks, name, &Net::id);
    return it == networks.end() ? nullptr : &*it;
}

std::optional<BouncerAddress> parse_bouncer_address(std::string_view args) {
    BouncerAddress a;
    auto host = next_word(args);
    bool plus = false, said = false;
    // a second colon is an IPv6 address, which has its port after ]
    if (const auto colon = host.rfind(':'); colon != host.npos && (host.find(':') == colon || host[colon - 1] == ']')) {
        auto port = host.substr(colon + 1);
        plus = port.starts_with('+');
        if (plus) port.remove_prefix(1);
        a.port = number(port);
        said = true;
        if (a.port <= 0 || a.port > 65535) return {};
        host = host.substr(0, colon);
    }
    if (host.starts_with('[') && host.ends_with(']')) host = host.substr(1, host.size() - 2);
    a.host = host;
    if (said && a.port == 6667 && !plus) a.tls = false;
    while (!args.empty()) {
        const auto word = next_word(args);
        if (same(word, "-notls")) a.tls = false;
        else a.nick = word;
    }
    if (!a.tls && !said) a.port = 6667;
    if (a.host.empty() || a.host.find_first_of(" \r\n;/") != a.host.npos) return {};
    return a;
}

// ── what it is ──────────────────────────────────────────────────────────

/// A bouncer counts for more than what the network behind it offers.
void Network::bouncer_is(Kind kind) {
    auto& b = bouncer_;
    if (b.kind == kind || b.is_bouncer()) return;
    b.kind = kind;
    emit(BufferId::server, happened::BouncerChanged{});
}

void Network::bouncer_caps() {
    if (has("soju.im/bouncer-networks")) bouncer_is(Kind::soju);
    else if (has("draft/persistence")) bouncer_is(Kind::persist);
}

/// Logged in, and the greeting is over.
void Network::bouncer_begin() {
    bouncer_caps();
    if (bouncer_.is_bouncer()) {
        // with -notify soju's list comes by itself, and may have already
        if (!bouncer_.known) bouncer_refresh();
        return;
    }
    if (!has("draft/persistence")) return;
    if (settings_.stay_online) {
        send(net::Lane::chore, "PERSISTENCE", {"SET", "ON"});
    } else {
        bouncer_.stay_asked = true;
        send(net::Lane::books, "PERSISTENCE", {"GET"});
    }
}

void Network::bouncer_refresh() {
    if (bouncer_.kind == Kind::znc) {
        bouncer_.table = true;
        bouncer_.rows.clear();
        send(net::Lane::books, "PRIVMSG", {"*status", "ListNetworks"});
    } else if (has("soju.im/bouncer-networks")) {
        send(net::Lane::books, "BOUNCER", {"LISTNETWORKS"});
    }
}

// ── soju ────────────────────────────────────────────────────────────────

/// BOUNCER NETWORK <id> <attributes, or * when it's gone>, and the answers to
/// ADDNETWORK, CHANGENETWORK and DELNETWORK.
void Network::on_bouncer(const Message& m) {
    const auto verb = m.param(0), id = m.param(1);
    auto& b = bouncer_;
    if (!same(verb, "NETWORK")) {
        if (same(verb, "ADDNETWORK")) tell(BufferId::server, "Added: the bouncer is connecting to it now.");
        else if (same(verb, "CHANGENETWORK")) tell(BufferId::server, "Saved on the bouncer.");
        else if (same(verb, "DELNETWORK")) tell(BufferId::server, "Removed from the bouncer.");
        if (!has("soju.im/bouncer-networks-notify")) bouncer_refresh();
        return;
    }
    if (id.empty()) return;
    bouncer_is(Kind::soju);
    const auto ref = m.tags.get("batch");
    const auto batch = ref ? batches_.find(*ref) : batches_.end();
    const bool listing = batch != batches_.end() && batch->second.type == "soju.im/bouncer-networks";

    auto it = std::ranges::find(b.networks, id, &Bouncer::Net::id);
    if (m.param(2) == "*") {
        if (it != b.networks.end()) b.networks.erase(it);
    } else {
        const bool is_new = it == b.networks.end();
        if (is_new && b.networks.size() >= most_networks) return;
        if (is_new) {
            b.networks.push_back({});
            it = std::prev(b.networks.end());
            it->id = tidy(std::string{id});
        }
        if (listing) b.listed.push_back(it->id);
        const auto was = it->state;
        apply(*it, m.param(2));
        // the one we're on: we're still connected to soju, so nothing else would say it
        if (!is_new && b.bound == it->id && was != it->state) {
            if (it->state == "disconnected")
                tell(BufferId::server, "soju lost " + it->label() + (it->error.empty() ? "" : ": " + it->error) +
                                           ". It keeps trying; you'll see it here when it's back.");
            else if (it->state == "connected") tell(BufferId::server, "soju is back on " + it->label() + ".");
        }
    }
    if (!listing) emit(BufferId::server, happened::BouncerChanged{});
}

/// The whole list has come: what isn't in it is gone.
void Network::bouncer_listed() {
    auto& b = bouncer_;
    const auto listed = std::exchange(b.listed, {});
    std::erase_if(b.networks, [&](const Bouncer::Net& n) { return !std::ranges::contains(listed, n.id); });
    b.known = true;
    bouncer_is(Kind::soju);
    emit(BufferId::server, happened::BouncerChanged{});
}

/// FAIL BOUNCER, PERSISTENCE or SEARCH; false for any other.
bool Network::bouncer_refused(const Message& m) {
    auto& b = bouncer_;
    if (same(m.param(0), "SEARCH") && b.search) {
        auto& s = *b.search;
        if (!s.places.empty()) {
            s.trouble += (s.trouble.empty() ? "" : "\n") + s.places.front() + ": " + std::string{m.last()};
            s.places.pop_front();
        }
        search_ended();
        return true;
    }
    const bool stay = same(m.param(0), "PERSISTENCE");
    if (!stay && !same(m.param(0), "BOUNCER")) return false;
    // Ergo only says how it stands to accounts: nobody asked for that
    if (stay && std::exchange(b.stay_asked, false) && !b.stay_wanted) return true;
    if (stay) b.stay_wanted.reset();
    tell(BufferId::server, "The bouncer said no: " + std::string{m.last()});
    return true;
}

// ── the network itself ──────────────────────────────────────────────────

/// PERSISTENCE STATUS <what we asked for> <what it does>
void Network::on_persistence(const Message& m) {
    if (!same(m.param(0), "STATUS")) return;
    auto& b = bouncer_;
    b.stay_asked = false;
    b.stays = same(m.param(2), "ON");
    bouncer_is(Kind::persist);
    if (std::exchange(b.stay_wanted, {}))
        tell(BufferId::server, *b.stays ? "The network will keep you online now, also while nexchat is closed."
                                        : "The network won't keep you online after you quit any more.");
    emit(BufferId::server, happened::BouncerChanged{});
}

// ── ZNC ─────────────────────────────────────────────────────────────────

/// What ZNC's modules answer to something we asked by ourselves.
bool Network::znc_answered(const Message& m) {
    auto& b = bouncer_;
    if (b.kind != Kind::znc || ctx_.history) return false;
    const auto from = m.source.nick, text = m.param(1);
    if (same(from, "*controlpanel") && !b.jobs.empty()) {
        auto& job = b.jobs.front();
        if (job.refused.empty() && text.starts_with("Error: ")) job.refused = text.substr(7);
        if (--job.answers > 0) return true;
        tell(BufferId::server, job.refused.empty() ? job.done : "ZNC said no: " + job.refused);
        b.jobs.pop_front();
        if (b.jobs.empty()) bouncer_refresh();
        return true;
    }
    if (!same(from, "*status") || !b.table) return false;
    const auto done = [&] {
        b.networks = std::exchange(b.rows, {});
        b.table = false;
        b.known = true;
        emit(BufferId::server, happened::BouncerChanged{});
        return true;
    };
    if (text == "You have no networks" || text.starts_with("You have no networks.")) return done();
    if (text.starts_with('+')) return b.rows.empty() || done();   // a border: the last one ends it
    if (!text.starts_with('|')) return false;
    const auto row = cells(text);
    if (row.empty() || row[0].empty() || row[0] == "Network" || b.rows.size() >= most_networks) return true;
    const auto cell = [&](std::size_t i) { return i < row.size() ? row[i] : std::string{}; };
    Bouncer::Net n;
    n.id = n.name = row[0];
    n.state = same(cell(1), "Yes") ? "connected" : "disconnected";
    n.host = cell(2);
    n.nick = std::string{irc::Source::parse(cell(3)).nick};
    b.rows.push_back(std::move(n));
    return true;
}

void Network::ask_playback(std::string_view name, Time since) {
    const auto ms = std::chrono::floor<std::chrono::milliseconds>(since).time_since_epoch().count();
    catching_[key(name)] = {.page = 0, .from = since, .asked = now_};
    send(net::Lane::show, "PRIVMSG", {"*playback", std::format("Play {} {}.{:03}", name, ms / 1000, ms % 1000)});
}

bool Network::playback_open() const {
    if (!has_playback()) return false;
    return (targets_asked_ && *targets_asked_ >= last_ping_) || std::ranges::any_of(catching_, [&](const auto& c) { return c.second.asked >= last_ping_; });
}

/// It says nothing when there's nothing. But ZNC answers a PING itself, in its
/// turn: what was asked before that one has its answer. (It passes them on to
/// the network, too, so one for everything.)
void Network::playback_ended(Time asked_before) {
    if (targets_asked_ && *targets_asked_ < asked_before) targets_asked_.reset();
    std::erase_if(catching_, [&](const auto& c) {
        if (c.second.asked >= asked_before) return false;
        if (const auto* b = find(c.first); b && c.second.said) emit(b->id, happened::OldLines{0, false, c.second.said});
        return true;
    });
}

/// "nick 1700000000.12 1700000100.34", what the playback module has of whom:
/// asked for on connecting, as CHATHISTORY TARGETS is elsewhere.
bool Network::playback_listed(const Message& m) {
    if (!targets_asked_ || !has_playback() || !same(m.source.nick, "*playback")) return false;
    std::string_view rest = m.param(1);
    const auto name = next_item(rest, ' '), first = next_item(rest, ' ');
    const auto whole = [](std::string_view t) { return parse_unix(t.substr(0, t.find('.'))); };
    const auto last = whole(rest);
    if (name.empty() || whole(first) == Time{} || last == Time{}) return false;
    if (support_.is_channel(name)) return true;   // asked for when we're in it
    auto had = std::max(last_seen_, kept(name));
    if (const auto* b = find(name)) {
        const auto then = newest_then_.find(key(name));
        had = then != newest_then_.end() ? then->second : std::min(b->newest, last_seen_);
    }
    if (last + std::chrono::seconds{1} > had) ask_playback(name, had);
    return true;
}

// ── its history ─────────────────────────────────────────────────────────

/// One message of a soju.im/search batch.
void Network::found(const Message& m) {
    if (!bouncer_.search || (!m.is("PRIVMSG") && !m.is("NOTICE"))) return;
    auto& s = *bouncer_.search;
    ctx_ = context_of(m);
    ++s.hits;
    std::string text{m.param(1)};
    const bool action = text.starts_with("\x01" "ACTION ");
    if (action) {
        text.erase(0, 8);
        if (text.ends_with('\x01')) text.pop_back();
    }
    using SaidKind = happened::Said::Kind;
    emit(BufferId::server, happened::Found{s.places.empty() ? std::string{m.param(0)} : s.places.front(), std::string{m.source.nick},
                                           std::move(text), action ? SaidKind::action : m.is("NOTICE") ? SaidKind::notice : SaidKind::message});
}

/// That place has been answered; the last one ends the search.
void Network::search_ended() {
    auto& search = bouncer_.search;
    if (!search || !search->places.empty()) return;
    auto s = *std::exchange(search, {});
    emit(BufferId::server, happened::SearchEnd{std::move(s.text), s.hits, std::move(s.trouble)});
}

void Network::search_batch_ended() {
    if (!bouncer_.search) return;
    if (auto& places = bouncer_.search->places; !places.empty()) places.pop_front();
    search_ended();
}

// ── /bouncer ────────────────────────────────────────────────────────────

void Network::tell_bouncer(BufferId where) {
    const auto& b = bouncer_;
    if (b.kind == Kind::none)
        return tell(where, "This is a plain IRC server: when nexchat is closed, you're not in your channels and miss what's said.");
    if (b.kind == Kind::persist)
        return tell(where, b.stays.value_or(false) ? "You stay online on this network even when nexchat is closed."
                                                   : "This network can keep you online when nexchat is closed. Turn it on with /bouncer on");
    tell(where, "Connected through " + std::string{name_of(b.kind)} + ". Its networks:");
    if (b.networks.empty()) tell(where, "  (none yet: add one with /bouncer add <name> <host>[:port])");
    for (const auto& n : b.networks)
        tell(where, "  " + n.label() + (!b.bound.empty() && b.bound == n.id ? " (this tab)" : "") + "  " + n.host +
                        (n.port ? ":" + std::to_string(n.port) : "") + "  " + n.state + (n.error.empty() ? "" : " - " + n.error));
}

void Network::bouncer_add(BufferId where, std::string_view name, const BouncerAddress& a) {
    const auto port = std::to_string(a.port);
    if (bouncer_.kind == Kind::soju) {
        std::string about = "name=" + irc::escape_tag(name) + ";host=" + irc::escape_tag(a.host) + ";port=" + port + ";tls=" + (a.tls ? "1" : "0");
        if (!a.nick.empty()) about += ";nickname=" + irc::escape_tag(a.nick);
        ask(where, "BOUNCER", {"ADDNETWORK", about});
        return;
    }
    // $me is only in newer ones; the name we log in with is in all
    const std::string who = settings_.login.user.substr(0, settings_.login.user.find_first_of("/@")) + " " + std::string{name};
    const auto panel = [&](const std::string& words) { send(net::Lane::command, "PRIVMSG", {"*controlpanel", words}, {}, where); };
    panel("AddNetwork " + who);
    panel("AddServer " + who + " " + a.host + " " + (a.tls ? "+" : "") + port);
    if (!a.nick.empty()) panel("SetNetwork Nick " + who + " " + a.nick);
    bouncer_.jobs.push_back({a.nick.empty() ? 2 : 3, std::string{name} + " added: the bouncer is connecting to it now.", {}});
}

void Network::bouncer_drop(BufferId where, std::string_view name) {
    const auto* n = bouncer_.find(name);
    if (!n) return tell(where, "There's no network " + std::string{name} + " on the bouncer.");
    if (bouncer_.kind == Kind::soju) return (void)ask(where, "BOUNCER", {"DELNETWORK", n->id});
    const auto user = settings_.login.user.substr(0, settings_.login.user.find_first_of("/@"));
    send(net::Lane::command, "PRIVMSG", {"*controlpanel", "DelNetwork " + user + " " + n->id}, {}, where);
    bouncer_.jobs.push_back({1, "Removed from the bouncer.", {}});
}

/// `<#channel,nick,…> <text>`: what /lastlog -s asks for.
void Network::bouncer_search(BufferId where, std::string_view args) {
    if (!has("soju.im/search")) return tell(where, "This server can't search its history (it takes soju).");
    if (bouncer_.search) return tell(where, "A search on the bouncer is still running.");
    Bouncer::Search s;
    auto places = next_word(args);
    s.text = args;
    while (!places.empty())
        if (const auto place = next_item(places, ','); is_word(place) &&
            send(net::Lane::command, "SEARCH", {"in=" + irc::escape_tag(place) + ";text=" + irc::escape_tag(args) + ";limit=100"}, {}, where))
            s.places.emplace_back(place);
    if (s.places.empty()) return tell(where, "No channels or private chats here to search.");
    bouncer_.search = std::move(s);
}

/// False: used wrong. What isn't about this connection (setup, set, log…) is
/// the program's.
bool Network::bouncer_command(BufferId where, std::string_view args) {
    const auto all = args;
    const auto verb = next_word(args);
    const bool shown = same(verb, "LIST");
    if ((verb.empty() && (!online() || bouncer_.kind == Kind::none)) || same(verb, "SETUP") || same(verb, "SET") || same(verb, "LOG") ||
        same(verb, "REMOVE")) {
        step_.unhandled.push_back({"bouncer", std::string{all}});
        return true;
    }
    if (!online()) return tell(where, "Not connected."), true;
    if (verb.empty() || shown) {
        tell_bouncer(where);
        bouncer_refresh();
        return true;
    }
    if (same(verb, "SEARCH")) return !args.empty() && (bouncer_search(where, args), true);
    if (same(verb, "ON") || same(verb, "OFF")) {
        if (!has("draft/persistence")) return tell(where, "This network can't keep you online by itself."), true;
        bouncer_.stay_wanted = same(verb, "ON");
        ask(where, "PERSISTENCE", {"SET", *bouncer_.stay_wanted ? "ON" : "OFF"});
        return true;
    }
    const bool add = same(verb, "ADD");
    if (!add && !same(verb, "DEL")) return false;
    const auto name = next_word(args);
    if (name.empty() || (add && args.empty())) return false;
    if (!bouncer_.is_bouncer()) return tell(where, "Not connected to a bouncer."), true;
    if (!add) return bouncer_drop(where, name), true;
    const auto address = parse_bouncer_address(args);
    if (!address || !is_word(name) || (bouncer_.kind == Kind::znc && !is_word(address->host)))
        return tell(where, "The name and address can't have spaces, \":\" or \";\" in them."), true;
    bouncer_add(where, name, *address);
    return true;
}

}  // namespace nx::client
