// SPDX-License-Identifier: MIT
#include "transfers.hpp"

#include <algorithm>
#include <cstdlib>
#include <iterator>

#include "../client/text.hpp"
#include "../dcc/stream.hpp"

namespace nx::app {
namespace {

using client::next_word, client::NetId, client::Tab, client::wall_clock;
using Model = Core::Model;

std::string folder(std::string path) {
    const auto* home = std::getenv("HOME");
    if (home && (path == "~" || path.starts_with("~/"))) path.replace(0, 1, home);
    return path;
}

/// What to call us there: typed in, or as the server sees us, or "" for the
/// address this computer has.
void own_host(Model& m, NetId net) {
    auto host = m.prefs.text("dcc_ip");
    if (const auto* n = m.hub.network(net); host.empty() && n && m.prefs.on("dcc_ip_from_server"))
        if (const auto* me = n->person(n->nick())) host = me->host;
    m.transfers.own_host(net, std::move(host));
}

}  // namespace

void transfer_options(Model& m) {
    const auto& p = m.prefs;
    const auto size = [&](std::string_view name) { return static_cast<std::uint64_t>(std::max(0, p.number(name))); };
    const auto port = [&](std::string_view name) { return static_cast<std::uint16_t>(std::clamp(p.number(name), 0, 65535)); };
    dcc::Options o;
    o.offers = static_cast<dcc::Options::Offers>(std::clamp(p.number("dcc_auto_recv"), 0, 2));
    o.auto_chat = p.on("dcc_auto_chat");
    o.auto_resume = p.on("dcc_auto_resume");
    o.forget_ended = p.on("dcc_remove");
    o.nick_in_name = p.on("dcc_save_nick");
    o.fill_spaces = p.on("dcc_send_fillspaces");
    o.fast_send = p.on("dcc_fast_send");
    o.folder = folder(p.text("dcc_dir"));
    o.done_folder = folder(p.text("dcc_completed_dir"));
    o.port_first = port("dcc_port_first");
    o.port_last = port("dcc_port_last");
    o.max_send = size("dcc_max_send_cps");
    o.max_get = size("dcc_max_get_cps");
    o.all_send = size("dcc_global_max_send_cps");
    o.all_get = size("dcc_global_max_get_cps");
    o.block = size("dcc_blocksize");
    o.permissions = p.number("dcc_permissions");
    o.timeout = std::chrono::seconds{size("dcc_timeout")};
    o.stall = std::chrono::seconds{size("dcc_stall_timeout")};
    // net_proxy_use: 0 for everything, 1 for the servers only, 2 for this only
    if (auto conf = p.conf(); conf.number("net_proxy_use", 0) != 1) {
        conf.set("net_proxy_use", 0);
        o.proxy = store::make_plan({}, conf, m.dir).proxy;
    }
    m.transfers.options(std::move(o));
}

void transfers_link(Model& m, NetId net, const net::LinkEvent& event) {
    const auto* opened = std::get_if<net::Opened>(&event);
    if (!opened) return;
    const auto* plan = m.hub.plan(net);
    const bool proxied = plan && plan->proxy.kind != net::Proxy::Kind::none;   // then it's the proxy's
    // tests/hostile-text.sh: the server on this computer stands for one out there
    m.transfers.server(net, proxied ? "" : std::getenv("NEXCHAT_DCC_PUBLIC_SERVER") ? "192.0.2.1" : opened->address);
}

void transfers_see(Model& m, const std::vector<client::Hub::NetEvent>& events) {
    for (const auto& [net, e] : events) {
        if (const auto* r = std::get_if<client::happened::DccRequest>(&e.what)) {
            own_host(m, net);
            m.transfers.request({net, e.where}, r->who, r->words);
        } else if (const auto* c = std::get_if<client::happened::NickChanged>(&e.what)) {
            m.transfers.renamed(net, c->from, c->to);
        } else if (std::holds_alternative<client::happened::BufferClosed>(e.what)) {
            const auto* n = m.hub.network(net);
            std::vector<std::string> gone;
            for (const auto& i : m.transfers.items())
                if (i.tab.net == net && i.kind == dcc::Item::Kind::chat && i.state == dcc::Item::State::active && !(n && n->buffer("=" + i.nick)))
                    gone.push_back(i.nick);
            for (const auto& nick : gone) m.transfers.abort_chat(net, nick);
        }
    }
}

bool transfers_typed(Model& m, Tab tab, std::string_view name, std::string_view args) {
    const auto say = [&](std::string text) { m.transfers.say(tab, std::move(text)); };
    if (name == "dcc") {
        own_host(m, tab.net);
        if (!m.transfers.command(tab, args))
            say("Usage: /dcc list, /dcc send|psend [-maxcps=#] <nick> [<file>], /dcc get <nick> [<file>], /dcc chat|pchat <nick>, "
                "or /dcc close send|get|chat <nick> [<file>]");
    } else if (name == "send") {
        own_host(m, tab.net);
        if (!m.transfers.send(tab, args)) say("Usage: /send <nick> [<file>]");
    } else if (name == "msg" && args.starts_with('=')) {
        const auto nick = next_word(args).substr(1);
        if (nick.empty() || args.empty()) say("Usage: /msg =<nick> <message>");
        else if (!m.transfers.chat_line(tab.net, nick, std::string{args})) say("There's no direct chat with " + std::string{nick} + ": /dcc chat " + std::string{nick} + " offers one");
    } else {
        return false;
    }
    return true;
}

std::vector<Core::Out> transfers_done(Model& m, std::vector<client::Hub::NetEvent>& events) {
    std::vector<Core::Out> out;
    const auto now = wall_clock();
    const auto happened = [&](Tab tab, client::What what) {
        const auto* n = m.hub.network(tab.net);
        if (!n) tab = {m.blank, client::BufferId::server};
        else if (!n->buffer(tab.buffer)) tab.buffer = client::BufferId::server;   // closed since
        events.push_back({tab.net, {tab.buffer, now, false, {}, std::move(what)}});
    };
    for (auto& what : m.transfers.take_outs()) {
        std::visit([&]<class T>(T& o) {
            if constexpr (std::is_same_v<T, dcc::Send>) m.hub.request(o.tab.net, o.nick, o.words, now);
            else if constexpr (std::is_same_v<T, dcc::Tell>) happened(o.tab, client::happened::DccNews{std::string{o.event}, std::move(o.args)});
            else if constexpr (std::is_same_v<T, dcc::Say>) happened(o.tab, client::happened::Told{std::move(o.text)});
            else if constexpr (std::is_same_v<T, dcc::Opened>) m.hub.direct(o.net, o.nick, "", false, true, now);
            else if constexpr (std::is_same_v<T, dcc::Spoken>) m.hub.direct(o.net, o.nick, o.text, o.own, false, now);
            else out.push_back(std::move(o));
        }, what);
        std::ranges::move(m.hub.take_events(), std::back_inserter(events));   // in their order
    }
    if (m.transfers.take_changed()) out.push_back(Core::TransfersChanged{});
    return out;
}

Core::Sub transfers_subs(const Model& m) {
    constexpr auto wrap = [](int id, dcc::WireEvent e) -> Core::Msg { return Core::FromWire{id, std::move(e)}; };
    std::vector<Core::Sub> all;
    for (auto& line : m.transfers.lines())
        all.push_back(dcc::wire_stream<wrap, Core::Sub, Core::Msg>("dcc:" + std::to_string(line.id), line.id, std::move(line.options),
                                                                  std::move(line.control)));
    return Core::Sub::batch(std::move(all));
}

// ── Core's messages ─────────────────────────────────────────────────────

void transfer_do(Model& m, const Core::Transfer& t) {
    using Do = Core::Transfer::Do;
    for (const auto& i : m.transfers.items())
        if (i.id == t.id) {
            own_host(m, i.tab.net);
            break;
        }
    switch (t.what) {
        case Do::accept: return m.transfers.accept(t.id);
        case Do::resume: return m.transfers.accept(t.id, true);
        case Do::abort:  return m.transfers.abort(t.id);
        case Do::clear:  return m.transfers.clear();
    }
}

void transfer_wire(Model& m, Core::FromWire w) {
    if (auto* heard = std::get_if<dcc::Heard>(&w.event))
        for (auto& line : heard->lines) line = client::to_utf8(line);
    m.transfers.on_wire(w.id, std::move(w.event));
}

}  // namespace nx::app
