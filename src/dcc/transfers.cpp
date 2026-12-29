// SPDX-License-Identifier: MIT
#include "transfers.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <filesystem>

#include "../client/text.hpp"

namespace nx::dcc {
namespace {

using client::next_word;

constexpr std::ptrdiff_t most_from_one = 8, most_offers = 64;   // waiting; the oldest go
constexpr std::string_view no_address = "0.0.0.199";         // passive: something has to be there

bool same(std::string_view a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::rfc1459); }

std::string_view type_of(Item::Kind k) { return k == Item::Kind::send ? "SEND" : k == Item::Kind::receive ? "RECV" : "CHAT"; }
std::string_view state_of(Item::State s) {
    static constexpr std::string_view names[] = {"Waiting", "Active", "Failed", "Done", "Connecting", "Aborted"};
    return names[static_cast<int>(s)];
}

/// One path with spaces if there is such a file, or several, "each in quotes" or not.
std::vector<std::string> files_in(std::string_view rest) {
    const auto whole = [](std::string_view word) {
        const auto* home = std::getenv("HOME");
        return word.starts_with("~/") && home ? home + std::string{word.substr(1)} : std::string{word};
    };
    std::error_code ec;
    if (std::filesystem::exists(whole(rest), ec)) return {whole(rest)};
    std::vector<std::string> out;
    while (!rest.empty()) {
        if (!rest.starts_with('"')) {
            out.push_back(whole(next_word(rest)));
            continue;
        }
        const auto end = std::min(rest.find('"', 1), rest.size());
        out.push_back(whole(rest.substr(1, end - 1)));
        rest.remove_prefix(std::min(end + 1, rest.size()));
        while (rest.starts_with(' ')) rest.remove_prefix(1);
    }
    std::erase(out, "");
    return out;
}

}  // namespace

// ── the list ────────────────────────────────────────────────────────────

void Transfers::options(Options o) {
    options_ = std::move(o);
    all_send_.limit(options_.all_send);
    all_get_.limit(options_.all_get);
}

Item* Transfers::find(int id) {
    const auto it = std::ranges::find(items_, id, &Item::id);
    return it == items_.end() ? nullptr : &*it;
}
template <class F> Item* Transfers::find(NetId net, std::string_view nick, Kind kind, F&& also) {
    const auto it = std::ranges::find_if(items_, [&](const Item& i) {
        return i.tab.net == net && i.kind == kind && same(i.nick, nick) && also(i);
    });
    return it == items_.end() ? nullptr : &*it;
}

Item& Transfers::add(Tab tab, std::string_view nick, Kind kind) {
    auto& i = items_.emplace_back();
    i.id = ++last_id_;
    i.tab = tab;
    i.nick = nick;
    i.kind = kind;
    changed_ = true;
    outs_.push_back(Listed{kind});
    return i;
}

void Transfers::start(Item& i, Reach reach) {
    auto& w = i.wire;
    using Job = WireOptions::Job;
    w.job = i.kind == Kind::send ? Job::send : i.kind == Kind::receive ? Job::receive : Job::chat;
    // a proxy lets nobody in, and is there to keep our address to ourselves
    w.proxy = options_.proxy;
    w.reach = w.proxy.kind != net::Proxy::Kind::none && reach != Reach::connect ? Reach::answer : reach;
    w.port_first = options_.port_first;
    w.port_last = options_.port_last;
    w.own_host = own_[i.tab.net];
    w.server = servers_[i.tab.net];
    w.permissions = options_.permissions;
    w.fast = options_.fast_send;
    w.block = options_.block;
    w.timeout = options_.timeout;
    w.stall = options_.stall;
    if (i.kind == Kind::receive) w.own_limit = Throttle{options_.max_get};
    w.all_limit = i.kind == Kind::send ? all_send_ : i.kind == Kind::receive ? all_get_ : Throttle{};
    i.control = Control{};
    i.up = changed_ = true;
}

std::vector<Transfers::Line> Transfers::lines() const {
    std::vector<Line> out;
    for (const auto& i : items_)
        if (i.up) out.push_back({i.id, i.wire, i.control});
    return out;
}

void Transfers::end(Item& i, State state) {
    i.state = state;
    i.up = false;
    changed_ = true;
    if (!options_.forget_ended) return;
    const int id = i.id;                           // `i` is moved over
    std::erase_if(items_, [id](const Item& other) { return other.id == id; });
}

void Transfers::clear() {
    if (std::erase_if(items_, [](const Item& i) { return i.ended(); })) changed_ = true;
}

// ── what others ask ─────────────────────────────────────────────────────

void Transfers::request(Tab tab, const std::string& nick, std::string_view words) {
    auto r = parse_request(words);
    if (!r) return tell(tab, "DCC Malformed", {nick, std::string{words}});
    const auto its = [&](const Item& i) { return r->port ? i.request.port == r->port : i.request.token == r->token; };
    switch (r->type) {
        case Request::Type::send:
        case Request::Type::chat:
            if (r->type == Request::Type::chat && !same(r->name, "chat")) return tell(tab, "DCC Generic Offer", {std::string{words}, nick});
            if (!answered(tab, nick, *r)) offered(tab, nick, std::move(*r));
            return;
        case Request::Type::resume: {
            auto* i = find(tab.net, nick, Kind::send, [&](const Item& s) { return s.up && s.state == State::waiting && its(s); });
            if (!i || r->size >= i->size || !i->control.start_at(r->size)) return;
            i->pos = r->size;
            changed_ = true;
            tell(i->tab, "DCC RESUME Request", {nick, i->file, std::to_string(r->size)});
            r->type = Request::Type::accept;
            outs_.push_back(Send{i->tab, nick, write_request(*r)});
            return;
        }
        case Request::Type::accept: {
            auto* i = find(tab.net, nick, Kind::receive, [&](const Item& s) { return s.up && s.asked && its(s); });
            // more than we have would leave a hole
            if (i && r->size <= i->asked && i->control.start_at(r->size)) i->pos = r->size, changed_ = true;
            return;
        }
    }
}

/// They opened a port for what we offered passively.
bool Transfers::answered(Tab tab, const std::string& nick, const Request& r) {
    if (r.token.empty() || r.port == 0) return false;
    const auto kind = r.type == Request::Type::chat ? Kind::chat : Kind::send;
    auto* i = find(tab.net, nick, kind, [&](const Item& s) { return !s.theirs && s.request.token == r.token; });
    if (!i) return false;
    if (!i->up || i->state != State::waiting) return true;   // said twice
    // someone out there, and an address on this computer: a trick to have us knock on our own doors
    if ((r.address.starts_with("127.") || r.address == "::1") && !is_private(servers_[tab.net])) {
        changed_ = true;
        failed(*i, {Failed::Why::error, "they say they're at " + r.address + ", and that's this computer"});
        return true;
    }
    i->state = State::connecting;
    i->control.go(r.address, r.port);
    changed_ = true;
    return true;
}

void Transfers::offered(Tab tab, const std::string& nick, Request r) {
    const bool chat = r.type == Request::Type::chat;
    const auto kind = chat ? Kind::chat : Kind::receive;
    const auto waits = [](const Item& i) { return i.theirs && i.state == State::waiting; };
    if (find(tab.net, nick, kind, [&](const Item& i) {
            return i.theirs && !i.ended() && i.request.name == r.name && i.request.port == r.port && i.request.token == r.token
                && i.request.address == r.address;
        }))
        return;                                    // said twice
    const auto from_them = [&](const Item& i) { return waits(i) && i.tab.net == tab.net && same(i.nick, nick); };
    if (std::ranges::count_if(items_, from_them) >= most_from_one)
        items_.erase(std::ranges::find_if(items_, from_them));
    if (std::ranges::count_if(items_, waits) >= most_offers)
        items_.erase(std::ranges::find_if(items_, waits));

    auto& i = add(tab, nick, kind);
    const int id = i.id;
    i.theirs = true;
    i.size = r.size;
    i.peer = r.port ? r.address : "";
    if (!chat) {
        auto from = nick + ".";
        std::ranges::replace_if(from, [](char c) { return c == '/' || c == '\\'; }, '_');
        i.file = safe_name(r.name);
        if (options_.nick_in_name) i.file = safe_name(from + i.file);
    }
    i.request = std::move(r);
    if (chat) tell(tab, "DCC CHAT Offer", {nick});
    else tell(tab, "DCC SEND Offer", {nick, i.file, std::to_string(i.size), i.peer});

    // someone out there, and an address in here: it may be a trick to have us knock on our own doors
    const bool odd = !i.peer.empty() && is_private(i.peer) && !is_private(servers_[tab.net]);
    const bool take = chat ? options_.auto_chat : options_.offers == Options::Offers::save;
    if (take && !odd) return accept(id);
    if (!chat && !take && options_.offers == Options::Offers::listed) return;
    outs_.push_back(Ask{id, (chat ? nick + " offers a direct chat." : nick + " offers you \"" + i.file + "\" (" + std::to_string(i.size) + " bytes).")
                                + (odd ? " It's at " + i.peer + ", an address on your own network." : "") + " Accept?"});
}

// ── what the wire says ──────────────────────────────────────────────────

void Transfers::on_wire(int id, WireEvent event) {
    auto* const i = find(id);
    if (!i || !i->up) return;                      // stopped, and it hasn't noticed yet
    changed_ = changed_ || !std::holds_alternative<Heard>(event);
    if (const auto* e = std::get_if<Ready>(&event)) {
        ready(*i, *e);
    } else if (const auto* e = std::get_if<Partial>(&event)) {
        i->asked = e->at;
        Request r = i->request;
        r.type = Request::Type::resume;
        r.size = e->at;
        outs_.push_back(Send{i->tab, i->nick, write_request(r)});
    } else if (auto* e = std::get_if<Connected>(&event)) {
        i->state = State::active;
        i->peer = std::move(e->address);
        if (i->kind == Kind::chat) {
            outs_.push_back(Opened{i->tab.net, i->nick});
            tell(i->tab, "DCC CHAT Connect", {i->nick, i->peer});
        } else {
            tell(i->tab, i->kind == Kind::send ? "DCC SEND Connect" : "DCC RECV Connect", {i->nick, i->peer, i->file});
        }
    } else if (const auto* e = std::get_if<Progress>(&event)) {
        i->pos = e->at;
        i->cps = e->cps;
    } else if (auto* e = std::get_if<Heard>(&event)) {
        for (auto& line : e->lines) outs_.push_back(Spoken{i->tab.net, i->nick, std::move(line), false});
    } else if (auto* e = std::get_if<Finished>(&event)) {
        if (i->kind == Kind::chat) return failed(*i, {Failed::Why::error, "they closed it"});
        i->pos = i->size;
        i->cps = e->cps;
        if (i->kind == Kind::send) {
            tell(i->tab, "DCC SEND Complete", {i->file, i->nick, std::to_string(e->cps)});
        } else {
            if (const auto name = std::filesystem::path{e->path}.filename().string(); name != i->file) tell(i->tab, "DCC Rename", {i->file, name});
            tell(i->tab, "DCC RECV Complete", {i->file, e->path, i->nick, std::to_string(e->cps)});
        }
        end(*i, State::done);
    } else if (const auto* e = std::get_if<Failed>(&event)) {
        failed(*i, *e);
    }
}

/// The port is open, or it's theirs to open: now they can be told.
void Transfers::ready(Item& i, const Ready& r) {
    Request out = i.request;
    if (i.theirs) {                                // their passive offer: the same back, with our port
        out.address = r.address;
        out.port = r.port;
        outs_.push_back(Send{i.tab, i.nick, write_request(out)});
        return;
    }
    out.type = i.kind == Kind::chat ? Request::Type::chat : Request::Type::send;
    out.name = i.kind == Kind::chat ? "chat" : i.file;
    if (options_.fill_spaces) std::ranges::replace(out.name, ' ', '_');
    out.address = r.port ? r.address : no_address;
    out.port = r.port;
    out.size = i.size = r.size;
    out.token = r.port ? "" : std::to_string(i.id);
    outs_.push_back(Send{i.tab, i.nick, write_request(out)});
    if (i.kind == Kind::chat) tell(i.tab, "DCC CHAT Offering", {i.nick});
    else tell(i.tab, "DCC Offer", {i.file, i.nick, i.wire.path});
    i.request = std::move(out);
}

void Transfers::failed(Item& i, const Failed& f) {
    using Why = Failed::Why;
    const std::string type{type_of(i.kind)};
    if (f.why == Why::timeout) tell(i.tab, "DCC Timeout", {type, i.file, i.nick});
    else if (f.why == Why::stalled) tell(i.tab, "DCC Stall", {type, i.file, i.nick});
    else if (f.why == Why::file && i.kind == Kind::receive) tell(i.tab, "DCC RECV File Open Error", {i.file, f.text});
    else if (i.kind == Kind::chat) tell(i.tab, "DCC CHAT Failed", {i.nick, i.peer, std::to_string(i.request.port), f.text});
    else if (f.why != Why::file && i.state != State::active) tell(i.tab, "DCC Conection Failed", {type, i.nick, f.text});
    else if (i.kind == Kind::send) tell(i.tab, "DCC SEND Failed", {i.file, i.nick, f.text});
    else tell(i.tab, "DCC RECV Failed", {i.file, i.wire.path, i.nick, f.text});
    end(i, State::failed);
}

// ── what the person asks ────────────────────────────────────────────────

bool Transfers::command(Tab tab, std::string_view args) {
    const auto what = irc::fold(next_word(args), irc::CaseMapping::ascii);
    if (what.empty() || what == "list") return list(tab), true;
    if (what == "send") return send_files(tab, args, Reach::listen, "dcc send");
    if (what == "psend") return send_files(tab, args, Reach::answer, "dcc psend");
    if (what == "chat") return chat(tab, next_word(args), Reach::listen);
    if (what == "pchat") return chat(tab, next_word(args), Reach::answer);
    const auto file_of = [](std::string_view s) { return s.size() > 1 && s.front() == '"' && s.back() == '"' ? s.substr(1, s.size() - 2) : s; };
    if (what == "get") {
        const auto nick = next_word(args), file = file_of(args);
        if (nick.empty()) return false;
        const auto* i = find(tab.net, nick, Kind::receive, [&](const Item& r) {
            return r.state == State::waiting && !r.up && (file.empty() || r.file == file || r.request.name == file);
        });
        if (i) accept(i->id);
        else tell(tab, "No DCC", {});
        return true;
    }
    if (what == "close") {
        const auto type = irc::fold(next_word(args), irc::CaseMapping::ascii);
        const auto nick = next_word(args);
        if (nick.empty() || (type != "send" && type != "get" && type != "chat")) return false;
        close(tab, type == "send" ? Kind::send : type == "get" ? Kind::receive : Kind::chat, nick, file_of(args));
        return true;
    }
    return false;
}

bool Transfers::send(Tab tab, std::string_view args) { return send_files(tab, args, Reach::either, "send"); }

bool Transfers::send_files(Tab tab, std::string_view args, Reach reach, std::string_view command) {
    std::string again{command};
    auto most = options_.max_send;
    auto nick = next_word(args);
    if (constexpr std::string_view flag = "-maxcps="; nick.starts_with(flag)) {
        const auto number = nick.substr(flag.size());
        if (const auto [end, ec] = std::from_chars(number.data(), number.data() + number.size(), most);
            number.empty() || ec != std::errc{} || end != number.data() + number.size()) return false;
        again += " " + std::string{nick};
        nick = next_word(args);
    }
    if (nick.empty()) return false;
    if (args.empty()) return outs_.push_back(Choose{tab, std::string{nick}, again + " " + std::string{nick}}), true;
    for (auto& path : files_in(args)) {
        auto& i = add(tab, nick, Kind::send);
        i.file = safe_name(path);
        i.wire.path = std::move(path);
        i.wire.own_limit = Throttle{most};
        start(i, reach);
    }
    return true;
}

bool Transfers::chat(Tab tab, std::string_view nick, Reach reach) {
    if (nick.empty()) return false;
    if (const auto* theirs = find(tab.net, nick, Kind::chat, [](const Item& i) { return i.theirs && i.state == State::waiting; })) {
        accept(theirs->id);
    } else if (find(tab.net, nick, Kind::chat, [](const Item& i) { return i.up; })) {
        tell(tab, "DCC CHAT Reoffer", {std::string{nick}});
    } else {
        start(add(tab, nick, Kind::chat), reach);
    }
    return true;
}

bool Transfers::chat_line(NetId net, std::string_view nick, const std::string& text) {
    auto* const i = find(net, nick, Kind::chat, [](const Item& c) { return c.up && c.state == State::active; });
    if (!i) return false;
    i->control.say(text);
    outs_.push_back(Spoken{net, i->nick, text, true});
    return true;
}

void Transfers::accept(int id, bool resume) {
    auto* const i = find(id);
    if (!i || !i->theirs || i->state != State::waiting) return tell(i ? i->tab : Tab{}, "DCC Offer Not Valid", {});
    const bool passive = i->request.port == 0;
    if (passive && options_.proxy.kind != net::Proxy::Kind::none)
        return failed(*i, {Failed::Why::error, "they can't connect to you: DCC goes through a proxy here"});
    if (i->kind == Kind::receive) {
        i->wire.path = options_.folder;
        i->wire.done_folder = options_.done_folder;
        i->wire.name = i->file;
        i->wire.size = i->size;
        i->wire.resume = resume || options_.auto_resume;
    }
    i->wire.host = i->request.address;
    i->wire.port = i->request.port;
    i->state = State::connecting;
    start(*i, passive ? Reach::listen : Reach::connect);
}

void Transfers::abort(int id) {
    auto* const i = find(id);
    if (!i || i->ended()) return;
    if (i->kind == Kind::chat) tell(i->tab, "DCC CHAT Abort", {i->nick});
    else tell(i->tab, i->kind == Kind::send ? "DCC SEND Abort" : "DCC RECV Abort", {i->nick, i->file});
    end(*i, State::aborted);
}
void Transfers::renamed(NetId net, std::string_view from, const std::string& to) {
    for (auto& i : items_) {
        if (i.tab.net != net || !same(i.nick, from) || (i.kind == Kind::chat && i.state == State::active)) continue;
        i.nick = to;
        changed_ = true;
    }
}
void Transfers::abort_chat(NetId net, std::string_view nick) {
    if (const auto* i = find(net, nick, Kind::chat, [](const Item& c) { return c.up; })) abort(i->id);
}

void Transfers::close(Tab tab, Kind kind, std::string_view nick, std::string_view file) {
    std::vector<int> these;
    for (const auto& i : items_)
        if (i.tab.net == tab.net && i.kind == kind && !i.ended() && same(i.nick, nick) && (file.empty() || i.file == file || i.request.name == file))
            these.push_back(i.id);
    for (const int id : these) abort(id);
    if (these.empty()) tell(tab, "No DCC", {});
}

void Transfers::list(Tab tab) {
    if (items_.empty()) return outs_.push_back(Say{tab, "There are no transfers or direct chats"});
    tell(tab, "DCC Header", {});
    for (const auto& i : items_)
        outs_.push_back(Say{tab, std::string{type_of(i.kind)} + "  " + i.nick + "  " + std::string{state_of(i.state)} + "  " + std::to_string(i.size)
                                     + "  " + std::to_string(i.pos) + "  " + i.file});
}

}  // namespace nx::dcc
