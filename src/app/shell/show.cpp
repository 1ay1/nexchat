// SPDX-License-Identifier: MIT
// What Core reports, told to the UI.
#include <algorithm>
#include <utility>

#include "../../plugin/host.hpp"
#include "shell.hpp"

namespace nx::app {
namespace {

namespace ev = client::happened;
using client::Buffer, client::BufferId, client::Event, client::NetId, client::Tab, client::next_word;
using Weight = Line::Weight;

std::time_t seconds(client::Time t) { return std::chrono::system_clock::to_time_t(t); }
bool same(std::string_view a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::ascii); }
std::string lower(std::string_view s) { return irc::fold(s, irc::CaseMapping::ascii); }

// ── lines ───────────────────────────────────────────────────────────────

client::Time now() { return client::wall_clock(); }

/// A plugin wanted it for itself.
bool eaten(Tab tab, int event, const std::vector<std::string>& args, client::Time at) {
    return plugin::host().printing(tab, text_events[event].name, args, at);
}
/// "Open Context", "Close Context": only plugins hear of these.
void tell_plugins(Tab tab, std::string_view what) { (void)plugin::host().printing(tab, what, {}, now()); }

void print(Tab tab, int event, const std::vector<std::string>& args, client::Time at, unsigned kind = Line::happening) {
    static_assert(unsigned{Line::message} == NX_LINE_MSG && unsigned{Line::own} == NX_LINE_OWN && unsigned{Line::action} == NX_LINE_ACTION &&
                  unsigned{Line::notice} == NX_LINE_NOTICE && unsigned{Line::mention} == NX_LINE_HILIGHT);
    nx_ui_print(key_of(tab), shell().events.text(event, args).c_str(), seconds(at), static_cast<int>(kind));
}

void loud(Tab tab, Weight weight) {
    auto& s = shell();
    const auto it = s.tabs.find(tab);
    if (weight == Weight::none || it == s.tabs.end()) return;
    nx_ui_buffer_activity(key_of(tab), static_cast<int>(weight));
    if (s.front != tab) it->second.weight = std::max(it->second.weight, weight);
}

void grab_urls(std::string_view text) {
    auto& s = shell();
    if (!s.core->prefs.on("url_grabber")) return;
    const auto plain = client::plain_text(text);
    std::string_view rest = plain;
    for (auto word = next_word(rest); !word.empty(); word = next_word(rest)) {
        if (word_type({}, word) != 1 || std::ranges::contains(s.urls, word)) continue;
        s.urls.emplace_back(word);
        const int most = s.core->prefs.number("url_grabber_limit");
        while (most > 0 && std::ssize(s.urls) > most) s.urls.pop_front();
        nx_ui_url_added();
    }
}

// ── tabs ────────────────────────────────────────────────────────────────

int kind_of(Buffer::Kind k) {
    return k == Buffer::Kind::channel ? NX_BUF_CHANNEL : k == Buffer::Kind::query ? NX_BUF_QUERY : NX_BUF_SERVER;
}

void hide_net(NetId id) {
    auto& s = shell();
    std::vector<Tab> gone;
    for (const auto& [tab, shown] : s.tabs)
        if (tab.net == id) gone.push_back(tab);
    for (const auto tab : gone | std::views::reverse) {
        tell_plugins(tab, "Close Context");
        s.tabs.erase(tab);
        nx_ui_buffer_free(key_of(tab));
    }
    if (s.nets.erase(id)) nx_ui_network_free(key_of(id));
}

void show_net(NetId id, bool to_front) {
    auto& s = shell();
    if (s.nets.contains(id)) return;
    const auto name = network_name(id);
    s.nets[id].name = name;
    nx_ui_network_new(key_of(id), name.c_str());
    s.tabs[{id, BufferId::server}].name = name;
    nx_ui_buffer_new(key_of(Tab{id, BufferId::server}), key_of(id), NX_BUF_SERVER, name.c_str(), to_front);
    tell_plugins({id, BufferId::server}, "Open Context");
    // the tab there was with no network has done its work
    if (id != s.core->blank && s.nets.contains(s.core->blank)) hide_net(s.core->blank);
}

void sync_net(NetId id) {
    auto& s = shell();
    const auto it = s.nets.find(id);
    const auto* net = s.network(id);
    if (it == s.nets.end() || !net) return;
    auto& shown = it->second;
    using Phase = client::Hub::Phase;
    const auto phase = s.core->hub.phase(id);
    const bool connected = net->online(), connecting = !connected && (phase == Phase::connecting || phase == Phase::open);
    if (std::pair{connected, connecting} != std::pair{shown.connected, shown.connecting}) {
        shown.connected = connected;
        shown.connecting = connecting;
        nx_ui_network_state(key_of(id), connected, connecting);
    }
    if (net->nick() != shown.nick) nx_ui_network_nick(key_of(id), (shown.nick = net->nick()).c_str());
    if (net->away() != shown.away) nx_ui_network_away(key_of(id), shown.away = net->away());
    if (const auto name = network_name(id); name != shown.name) {
        shown.name = name;
        nx_ui_network_name(key_of(id), name.c_str());
        nx_ui_buffer_rename(key_of(Tab{id, BufferId::server}), name.c_str());
    }
}

void sync_channel(Tab tab) {
    auto& s = shell();
    const auto it = s.tabs.find(tab);
    const auto* b = s.buffer(tab);
    if (it == s.tabs.end() || !b) return;
    auto& shown = it->second;
    if (tab.buffer != BufferId::server && b->name != shown.name) nx_ui_buffer_rename(key_of(tab), (shown.name = b->name).c_str());
    if (b->kind != Buffer::Kind::channel) return;
    if (b->joined != shown.joined) nx_ui_buffer_joined(key_of(tab), shown.joined = b->joined);
    if (b->topic != shown.topic) nx_ui_buffer_topic(key_of(tab), (shown.topic = b->topic).c_str());
    std::string modes, args;
    for (const auto& [mode, arg] : b->modes) {
        modes += mode;
        if (!arg.empty()) args += " " + arg;
    }
    if (!modes.empty()) modes = "+" + modes + args;
    if (modes != shown.modes) nx_ui_buffer_modes(key_of(tab), (shown.modes = modes).c_str());
}

/// Only what changed is told: a channel can have thousands.
void sync_users(Tab tab) {
    auto& s = shell();
    const auto it = s.tabs.find(tab);
    const auto* b = s.buffer(tab);
    if (it == s.tabs.end() || !b || b->kind != Buffer::Kind::channel) return;
    const auto& net = *s.network(tab.net);
    const auto ranks = net.support().prefix_symbols();
    const auto rank = [&](char prefix) { return prefix ? std::min(ranks.find(prefix), ranks.size()) : ranks.size(); };

    struct Placed { std::size_t rank; const std::string* key; Shell::User user; };
    std::vector<Placed> placed;
    const auto op = net.support().prefix_modes().find('o');
    int ops = 0;
    for (const auto& [key, modes] : b->members) {
        const auto* p = net.person(key);
        if (!p) continue;
        const char prefix = net.prefix(*b, key);
        ops += op != ranks.npos && rank(prefix) <= op;
        auto display = client::plain_text(net.about(key, "display-name"));
        if (display == p->nick) display.clear();
        placed.push_back({rank(prefix), &key, {p->nick, std::move(display), prefix, (p->away ? NX_USER_AWAY : 0) | (p->bot ? NX_USER_BOT : 0),
                                               net.support().same(p->nick, net.nick())}});
    }
    // gui_ulist_sort: A-Z with operators first, A-Z, Z-A with operators last, Z-A, as they came
    const int how = s.core->prefs.number("gui_ulist_sort");
    if (how >= 0 && how < 4)
        std::ranges::sort(placed, [&](const Placed& x, const Placed& y) {
            const auto& [a, c] = how >= 2 ? std::pair<const Placed&, const Placed&>{y, x} : std::pair<const Placed&, const Placed&>{x, y};
            if (how % 2 == 0 && a.rank != c.rank) return a.rank < c.rank;
            return *a.key < *c.key;
        });

    auto& shown = it->second;
    std::map<std::string_view, const Shell::User*> now;
    for (const auto& p : placed) now.emplace(p.user.nick, &p.user);
    std::set<std::string, std::less<>> kept;
    for (const auto& u : shown.users) {
        const auto same_one = now.find(u.nick);
        if (same_one != now.end() && *same_one->second == u) kept.insert(u.nick);
        else nx_ui_user_remove(key_of(tab), u.nick.c_str());
    }
    const auto before = shown.users.size();
    shown.users.clear();
    for (auto& p : placed) {
        if (!kept.contains(p.user.nick))
            nx_ui_user_set(key_of(tab), p.user.nick.c_str(), p.user.prefix ? p.user.prefix : ' ', p.user.state, p.user.me,
                           static_cast<int>(shown.users.size()), p.user.display.c_str());
        shown.users.push_back(std::move(p.user));
    }
    if (shown.users.size() != before || shown.ops != ops) {
        shown.ops = ops;
        nx_ui_users_count(key_of(tab), static_cast<int>(shown.users.size()), ops);
    }
}

// ── what happened ───────────────────────────────────────────────────────

void typing(Tab tab, Shell::ShownTab& shown) {
    std::string text;
    for (const auto& [key, nick] : shown.typists) text += (text.empty() ? "" : ", ") + nick;
    if (!text.empty()) text += shown.typists.size() == 1 ? " is typing\xe2\x80\xa6" : " are typing\xe2\x80\xa6";
    if (text != shown.typing) nx_ui_buffer_typing(key_of(tab), (shown.typing = text).c_str());
}

void reacted(Tab tab, Shell::ShownTab& shown, const ev::Reacted& r, client::Time at) {
    auto& on = shown.reactions[r.msgid];
    const std::pair one{r.emoji, r.who};
    if (r.added == std::ranges::contains(on, one)) return;   // said again
    if (r.added && !std::ranges::contains(on, one)) on.push_back(one);
    if (!r.added) std::erase(on, one);
    std::vector<std::pair<std::string, std::vector<std::string>>> by_emoji;
    for (const auto& [emoji, who] : on) {
        auto it = std::ranges::find(by_emoji, emoji, &std::pair<std::string, std::vector<std::string>>::first);
        if (it == by_emoji.end()) it = by_emoji.insert(by_emoji.end(), {emoji, {}});
        it->second.push_back(who);
    }
    std::string summary;
    for (const auto& [emoji, who] : by_emoji) {
        summary += (summary.empty() ? "" : "  ") + emoji + " ";
        if (who.size() > 3) summary += std::to_string(who.size());
        else for (std::size_t i = 0; i < who.size(); ++i) summary += (i ? ", " : "") + who[i];
    }
    const auto* b = shell().buffer(tab);
    const auto message = b ? std::ranges::find(b->recent, r.msgid, &client::Recent::msgid) : decltype(b->recent.begin()){};
    const bool known = b && message != b->recent.end();
    if (known && nx_ui_react(key_of(tab), message->nick.c_str(), client::plain_text(message->text).c_str(), summary.c_str())) return;
    print(tab, event("Generic Message"), {"\x03" "24*\x0f", r.who + (r.added ? " reacted with " : " took back ") + r.emoji + (known ? (r.added ? " to " : " from ") + message->nick : "")}, at);
}

/// Someone else who came (0), left (1) or quit (2), if such lines are folded.
std::optional<std::pair<int, std::string>> passer_by(const Event& e, const Prefs& prefs) {
    if (!prefs.on("irc_group_joinpart") || prefs.on("irc_conf_mode")) return {};
    if (const auto* j = std::get_if<ev::Joined>(&e.what); j && !j->own) return std::pair{0, j->nick};
    if (const auto* p = std::get_if<ev::Parted>(&e.what); p && !p->own) return std::pair{1, p->nick};
    if (const auto* q = std::get_if<ev::Quit>(&e.what)) return std::pair{2, q->nick};
    return {};
}

/// Joins, parts and quits in a row are one line, if the UI can.
bool folded(Tab tab, const Event& e, const Prefs& prefs) {
    const auto who = passer_by(e, prefs);
    return who && nx_ui_joinpart(key_of(tab), who->first, who->second.c_str(), seconds(e.when)) != 0;
}

/// Those of an older page so far, as the UI writes them at the bottom.
void end_run(Tab tab, Shell::ShownTab::Page& page) {
    if (page.people == 0) return;
    const auto names = [](const std::vector<std::string>& all) {
        constexpr std::size_t most = 12;
        std::string out;
        for (std::size_t i = 0; i < std::min(all.size(), most); ++i) out += (i ? ", " : "") + all[i];
        return all.size() > most ? out + " and " + std::to_string(all.size() - most) + " more" : out;
    };
    std::string text = page.alone;
    if (page.people > 1) {
        text = "*\t";
        if (!page.joined.empty()) text += "\x03" "03\u2192\x0f " + names(page.joined) + " joined";
        if (!page.left.empty()) text += (page.joined.empty() ? "" : " \x03" "14\u00b7\x0f ") + std::string{"\x03" "05\u2190\x0f "} + names(page.left) + " left";
        if (page.joined.empty() && page.left.empty()) text += "\x03" "14came and went";
    }
    nx_ui_print_older(key_of(tab), text.c_str(), seconds(page.at), page.kind);
    page.joined.clear(), page.left.clear();
    page.people = 0;
}

bool folded_older(Tab tab, Shell::ShownTab::Page& page, const Event& e, const std::vector<Line>& lines, const Prefs& prefs) {
    const auto who = passer_by(e, prefs);
    if (!who || lines.size() != 1) return end_run(tab, page), false;
    if (page.people++ == 0) {
        page.alone = shell().events.text(lines.front().event, lines.front().args);
        page.kind = static_cast<int>(lines.front().kind);
        page.at = e.when;
    }
    const auto drop = [&](std::vector<std::string>& from) { return std::erase_if(from, [&](const auto& nick) { return same(nick, who->second); }) > 0; };
    if (who->first == 0) drop(page.left), drop(page.joined), page.joined.push_back(who->second);
    else if (!drop(page.joined)) drop(page.left), page.left.push_back(who->second);
    return true;
}

struct Touched {
    std::set<NetId> nets;
    std::set<Tab>   tabs, users;
};

/// With what /chanopt says of this tab in them.
std::optional<Prefs> own_prefs(Tab tab) {
    const auto& core = *shell().core;
    const auto* b = shell().buffer(tab);
    const auto network = network_name(tab.net);
    if (!b || !core.tab_options.any(network, b->name)) return {};
    auto prefs = core.prefs;
    for (const auto& [option, name] : {std::pair{TabOptions::hide_joins, "irc_conf_mode"}, std::pair{TabOptions::strip, "text_stripcolor_msg"}})
        if (const auto on = core.tab_options.get(network, b->name, option)) (void)prefs.set(name, *on ? "1" : "0");
    return prefs;
}

void alert(Tab tab, const std::string& name, const ev::Said& said, bool query, bool away) {
    const auto& core = *shell().core;
    const auto& prefs = core.prefs;
    if ((prefs.on("gui_focus_omitalerts") && nx_ui_focused()) || (prefs.on("away_omit_alerts") && away)) return;
    const std::string which = query ? "priv" : said.mention ? "hilight" : "chans";
    const auto on = [&](TabOptions::Option o, const char* what) { return Core::tab_on(core, tab, o, "input_" + std::string{what} + "_" + which); };
    if (on(TabOptions::alert_taskbar, "flash") && !nx_ui_focused()) nx_ui_flash();
    if (on(TabOptions::alert_beep, "beep")) nx_ui_bell();
    if (!on(TabOptions::alert_balloon, "balloon")) return;
    const auto network = network_name(tab.net);
    const auto title = (query ? "Private message from: " : said.mention ? "Highlighted message from: " : "Channel message from: ") + said.who + " (" + (query ? network : name) + ")";
    nx_ui_notify(title.c_str(), client::plain_text(said.text).c_str(), (network + "\t" + name).c_str());
}

/// Someone who comes or goes and hasn't spoken in the last irc_smart_filter minutes.
bool a_stranger(const Event& e, const Shell::ShownTab& shown, const Prefs& prefs) {
    const int minutes = prefs.number("irc_smart_filter");
    if (minutes <= 0) return false;
    const auto* j = std::get_if<ev::Joined>(&e.what);
    const auto* p = std::get_if<ev::Parted>(&e.what);
    const auto* q = std::get_if<ev::Quit>(&e.what);
    if (!(j && !j->own) && !(p && !p->own) && !q) return false;
    const auto& nick = j ? j->nick : p ? p->nick : q->nick;
    const auto spoke = shown.spoke.find(lower(nick));
    return spoke == shown.spoke.end() || e.when - spoke->second > std::chrono::minutes{minutes};
}

/// "--- While you were away ---": around what the server kept for us.
void marker(Tab tab, const std::string& text, client::Time at) {
    nx_ui_print(key_of(tab), ("\x03" "23*\t--- " + text + " ---").c_str(), seconds(at), 0);
}

/// What a reply is to, in a line.
std::string answered(Tab tab, const std::string& msgid) {
    const auto* b = shell().buffer(tab);
    const auto r = b ? std::ranges::find(b->recent, msgid, &client::Recent::msgid) : decltype(b->recent.begin()){};
    if (!b || r == b->recent.end()) return "replying to an earlier message";
    const auto text = client::plain_text(r->text);
    const auto first = client::cut(std::string_view{text}.substr(0, text.find('\n')), 120);
    const std::string said{first.empty() ? std::string_view{} : first.front()};
    return "replying to " + r->nick + ": " + said + (said.size() < text.size() ? "\xe2\x80\xa6" : "");
}

/// For /catchup, which looked_at() takes it from again if it's on the screen.
void unread(Tab tab, Shell::ShownTab& shown, const Event& e, const ev::Said& said, bool query) {
    constexpr std::size_t most = 3000;
    const auto* b = shell().buffer(tab);
    if (!b || e.when <= b->read) return;        // read on another device
    const auto& net = *shell().network(tab.net);
    const auto answers = std::ranges::find(b->recent, said.reply_to, &client::Recent::msgid);
    const bool to_us = !said.reply_to.empty() && answers != b->recent.end() && net.support().same(answers->nick, net.nick());
    auto text = client::plain_text(said.text);
    std::ranges::replace(text, '\n', ' ');
    shown.unread.push_back({e.when, e.msgid, said.who, std::move(text), said.mention || to_us || (query && said.kind != ev::Said::Kind::notice),
                            said.kind == ev::Said::Kind::action, said.bot});
    if (shown.unread.size() <= most) return;
    shown.unread.pop_front();
    if (shown.looked) --shown.looked;
}

void one(const client::Hub::NetEvent& n, Touched& touched) {
    auto& s = shell();
    const auto& e = n.event;
    const Tab tab{n.net, e.where};
    const auto* net = s.network(n.net);
    if (!net) return;
    if (std::holds_alternative<ev::Connecting>(e.what)) s.hidden.erase(n.net);
    if (s.hidden.contains(n.net)) return;
    show_net(n.net, s.nets.empty() || (std::holds_alternative<ev::Connecting>(e.what) && !s.quietly.erase(network_name(n.net))));
    touched.nets.insert(n.net);
    bouncer_happened(n.net, e);

    if (const auto* opened = std::get_if<ev::BufferOpened>(&e.what)) {
        const auto* b = net->buffer(e.where);
        if (!b) return;   // closed again already
        if (!s.tabs.contains(tab)) {
            s.tabs[tab].name = b->name;
            s.opened.insert(tab);
            nx_ui_buffer_new(key_of(tab), key_of(n.net), kind_of(b->kind), b->name.c_str(), opened->to_front);
            tell_plugins(tab, "Open Context");
        } else if (opened->to_front) {
            nx_ui_buffer_focus(key_of(tab));
        }
        touched.tabs.insert(tab), touched.users.insert(tab);
        return;
    }
    const auto it = s.tabs.find(tab);
    if (it == s.tabs.end()) return;
    auto& shown = it->second;
    // read on another device, or gone: nothing to tell of any more
    const auto* b = s.buffer(tab);
    if (std::holds_alternative<ev::BufferClosed>(e.what) || (std::holds_alternative<ev::ReadUpTo>(e.what) && b && b->read >= b->newest))
        nx_ui_notify_withdraw((network_name(tab.net) + "\t" + shown.name).c_str());
    if (std::holds_alternative<ev::ReadUpTo>(e.what) && b && tab != s.front && tab != s.reading)   // ours comes back too
        shown.forget([&](const auto& u) { return u.at <= b->read; });
    if (const auto* gone = std::get_if<ev::Deleted>(&e.what)) shown.forget([&](const auto& u) { return !u.msgid.empty() && u.msgid == gone->msgid; });
    if (std::holds_alternative<ev::BufferClosed>(e.what)) {
        tell_plugins(tab, "Close Context");
        s.tabs.erase(tab);
        nx_ui_buffer_free(key_of(tab));
        return;
    }
    if (std::holds_alternative<ev::Disconnected>(e.what))   // the pages asked for won't come
        std::erase_if(s.older, [&](const Tab& waiting) {
            if (waiting.net != n.net) return false;
            if (const auto asked = s.tabs.find(waiting); asked != s.tabs.end()) {
                asked->second.page = {};
                nx_ui_older_done(key_of(waiting), -1);
            }
            return true;
        });
    touched.tabs.insert(tab);

    // ── what isn't a line ──
    if (const auto* t = std::get_if<ev::Typing>(&e.what)) {
        const bool done = t->state == ev::Typing::State::done;
        const bool news = done ? shown.typists.erase(lower(t->who)) > 0 : shown.typists.insert_or_assign(lower(t->who), t->who).second;
        if (news && s.core->prefs.on("gui_typing_chat")) {
            const std::vector<std::string> args{"\x03" "24*\x0f", t->who + (done ? " stopped typing" : " started typing")};
            print(tab, event("Generic Message"), args, e.when);
            s.kept.push_back({tab, e.when, s.events.text(event("Generic Message"), args), false});
        }
        if (s.core->prefs.on("gui_typing_show")) typing(tab, shown);
        return;
    }
    if (const auto* r = std::get_if<ev::Reacted>(&e.what)) {
        if (!s.core->prefs.on("gui_reactions")) return;
        if (e.missed && s.older.contains(tab)) shown.page.reactions.emplace_back(*r, e.when);
        else reacted(tab, shown, *r, e.when);
        return;
    }
    if (std::holds_alternative<ev::SendingChanged>(e.what)) return nx_ui_sending(key_of(tab));
    if (const auto* p = std::get_if<ev::PickReply>(&e.what))
        return nx_ui_reply_pick(key_of(tab), p->msgid.empty() ? nullptr : p->msgid.c_str());
    if (const auto* l = std::get_if<ev::Lag>(&e.what)) return nx_ui_network_lag(key_of(n.net), static_cast<double>(l->lag.count()) / 1000.0);
    if (const auto* o = std::get_if<ev::OldLines>(&e.what)) {
        if (!o->older) {
            if (std::exchange(shown.catching_up, false) && o->said > 0)
                marker(tab, std::to_string(o->said) + (o->said == 1 ? " message" : " messages") + " you missed, up to here", e.when);
            return;
        }
        if (!s.older.erase(tab)) return;
        end_run(tab, shown.page);
        nx_ui_older_done(key_of(tab), o->count);
        for (const auto& [reaction, at] : std::exchange(shown.page.reactions, {})) reacted(tab, shown, reaction, at);
        return;
    }
    if (s.listing.contains(n.net)) {
        if (const auto* row = std::get_if<ev::ListRow>(&e.what))
            return nx_ui_chanlist_add(key_of(n.net), row->channel.c_str(), row->users, client::plain_text(row->topic).c_str());
        if (std::holds_alternative<ev::ListEnd>(e.what)) return nx_ui_chanlist_end(key_of(n.net));
    }
    if (s.bans.waiting > 0 && s.bans.tab == tab) {
        if (const auto* m = std::get_if<ev::MaskRow>(&e.what)) {
            const auto kind = std::string_view{"beIq"}.find(m->mode);
            return nx_ui_ban_add(key_of(tab), kind == std::string_view::npos ? 0 : static_cast<int>(kind), m->mask.c_str(), m->by.c_str(), date(m->at).c_str());
        }
        if (std::holds_alternative<ev::MaskEnd>(e.what)) {
            if (--s.bans.waiting == 0) nx_ui_ban_end(key_of(tab));
            return;
        }
    }

    // ── its lines, unless a plugin wants them ──
    const auto own = own_prefs(tab);
    const auto& prefs = own ? *own : s.core->prefs;
    const bool old = e.missed && s.older.contains(tab);
    auto lines = narrate(*net, network_name(n.net), e, prefs);
    if (!e.missed && a_stranger(e, shown, prefs)) lines.clear();
    if (!old && std::erase_if(lines, [&](const Line& l) { return eaten(tab, l.event, l.args, e.when); }) && lines.empty()) {
        if (std::holds_alternative<ev::Said>(e.what)) return;   // the rest of what happened did
    }
    if (!s.tabs.contains(tab)) return;   // it was closed over it

    // ── what changes more than its line ──
    if (const auto* said = std::get_if<ev::Said>(&e.what)) {
        shown.typists.erase(lower(said->who));
        if (prefs.number("irc_smart_filter") > 0) shown.spoke[lower(said->who)] = e.when;
        typing(tab, shown);
        if (!said->own) grab_urls(said->text);
        const bool query = net->buffer(e.where) && net->buffer(e.where)->kind == Buffer::Kind::query;
        const bool notice = said->kind == ev::Said::Kind::notice;
        if (!said->own && !e.missed && (said->mention || (query && !notice))) {
            s.mentions.push_front({e.when, network_name(n.net) + " / " + (query ? "private" : shown.name), said->who, client::plain_text(said->text), tab});
            if (s.mentions.size() > 500) s.mentions.pop_back();
            nx_ui_mentions_changed();
        }
        if (!said->own && !e.missed && (said->mention || !notice)) alert(tab, shown.name, *said, query, net->away());
        if (!said->own && !old && !lines.empty()) unread(tab, shown, e, *said, query);
    }
    if (const auto* o = std::get_if<ev::Online>(&e.what)) {
        if (o->online) s.online.emplace(n.net, lower(o->nick));
        else s.online.erase({n.net, lower(o->nick)});
        nx_ui_lists_changed();
    }
    std::visit([&]<class T>(const T&) {
        constexpr bool members = std::is_same_v<T, ev::Joined> || std::is_same_v<T, ev::Parted> || std::is_same_v<T, ev::Quit> ||
                                 std::is_same_v<T, ev::Kicked> || std::is_same_v<T, ev::Split> || std::is_same_v<T, ev::MembersKnown> ||
                                 std::is_same_v<T, ev::NickChanged> || std::is_same_v<T, ev::ModeChanged> || std::is_same_v<T, ev::Said> ||
                                 std::is_same_v<T, ev::AboutChanged>;
        constexpr bool everywhere = std::is_same_v<T, ev::Disconnected> || std::is_same_v<T, ev::AwayChanged>;
        if constexpr (members) touched.users.insert(tab);
        if constexpr (everywhere)
            for (const auto& [other, unused] : s.tabs)
                if (other.net == n.net) touched.users.insert(other), touched.tabs.insert(other);
    }, e.what);

    // ── the lines ──
    // kept one by one, also when they're shown folded into one
    if (!old)
        for (const auto& line : lines) s.kept.push_back({tab, e.when, s.events.text(line.event, line.args), e.missed});
    if (!e.missed)
        for (const auto& line : lines) play_event(line.event);
    if (old ? folded_older(tab, shown.page, e, lines, prefs) : !lines.empty() && folded(tab, e, prefs)) return;
    if (e.missed && !old && !lines.empty() && !std::exchange(shown.catching_up, true)) marker(tab, "While you were away", e.when);
    if (const auto* said = std::get_if<ev::Said>(&e.what); said && !said->reply_to.empty() && !lines.empty() && prefs.on("gui_replies")) {
        const auto quote = "\x03" "23*\t\x03" "14" + answered(tab, said->reply_to) + "\x0f";
        if (old) nx_ui_print_older(key_of(tab), quote.c_str(), seconds(e.when), 0);
        else nx_ui_print(key_of(tab), quote.c_str(), seconds(e.when), 0);
    }
    for (const auto& line : lines) {
        if (old) {
            nx_ui_print_older(key_of(tab), s.events.text(line.event, line.args).c_str(), seconds(e.when), static_cast<int>(line.kind));
            continue;
        }
        print(tab, line.event, line.args, e.when, line.kind);
        loud(tab, e.missed ? std::min(line.weight, Weight::message) : line.weight);
    }
}

// ── the files, once they're read ────────────────────────────────────────

void ready() {
    auto& s = shell();
    ++s.prefs_version;
    load_settings();
    nx_ui_menus_changed();
    bouncer_start();
    if (!s.core->hub.links().empty()) return;   // their tabs come by themselves
    show_net(s.core->blank, true);
    if (!s.core->prefs.on("gui_slist_skip")) nx_ui_open_network_list();
}

/// Last time's lines, above what's there by now.
void replay(const Core::Replay& r) {
    auto& s = shell();
    if (!s.tabs.contains(r.tab)) return;
    const bool plain = s.core->prefs.on("text_stripcolor_replay");
    for (const auto& line : r.lines)
        nx_ui_print_older(key_of(r.tab), (plain ? client::plain_text(line.text) : line.text).c_str(), seconds(line.at), 0);
    nx_ui_older_done(key_of(r.tab), static_cast<int>(r.lines.size()));
}

void pref_changed(const std::string& name) {
    auto& s = shell();
    ++s.prefs_version;
    if (name == "gui_ulist_sort")
        for (const auto& [tab, shown] : s.tabs) sync_users(tab);
}

}  // namespace

void star(Tab tab, std::string text) {
    const std::vector<std::string> args{"\x03" "24*\x0f", std::move(text)};
    if (!eaten(tab, event("Generic Message"), args, now())) print(tab, event("Generic Message"), args, now());
}

void echo(Tab tab, const std::string& text) {
    nx_ui_print(key_of(tab), text.c_str(), std::time(nullptr), 0);
    shell().kept.push_back({tab, now(), text, false});
    loud(tab, Weight::data);
}

void emit(Tab tab, int which, std::vector<std::string> args, client::Time at) {
    if (eaten(tab, which, args, at) || !shell().tabs.contains(tab)) return;
    // what narrate() says of the same event
    const auto name = text_events[which].name;
    const bool hilight = name.ends_with("Hilight"), own = name.starts_with("Your ") || name.ends_with(" Send");
    const bool act = name.contains("Action"), notice = name.ends_with("Notice") || name == "Notice Send";
    const bool message = act || name.starts_with("Channel M") || name.starts_with("Private M") || name == "Your Message" || name == "Message Send";
    const bool said = message && !name.starts_with("Channel Mode");
    const unsigned kind = (said ? Line::message : 0u) | (own && (said || notice) ? Line::own : 0u) | (act ? Line::action : 0u) |
                          (notice ? Line::notice : 0u) | (hilight ? Line::mention : 0u);
    print(tab, which, args, at, kind);
    shell().kept.push_back({tab, at, shell().events.text(which, args), false});
    loud(tab, kind & Line::own ? Weight::none : hilight || (said && name.starts_with("Private")) ? Weight::mention : said || notice ? Weight::message : Weight::data);
}

void attach(Core::Model& m) {
    shell().core = &m;
    plugin::host().model(m);
    if (m.hooks) return;
    m.hooks = &plugin::host();
    m.tell = [](Core::Out out) {
        show(out);
        shell().news = true;
    };
}

void show(Core::Out& out) {
    auto& s = shell();
    std::visit([&]<class T>(T& o) {
        if constexpr (std::is_same_v<T, Core::Ready>) ready(), s.started = true;
        else if constexpr (std::is_same_v<T, Core::Gone>) plugin::host().end(), s.done = true;
        else if constexpr (std::is_same_v<T, Core::Trouble>) nx_ui_message(o.text.c_str(), 1);
        else if constexpr (std::is_same_v<T, Core::Changed>) {
            if (const auto it = std::ranges::find(s.on_their_way, o.pref, &Core::SetPref::name); it != s.on_their_way.end()) s.on_their_way.erase(it);
            pref_changed(o.pref);
        }
        else if constexpr (std::is_same_v<T, Core::ListsChanged>) nx_ui_lists_changed();
        else if constexpr (std::is_same_v<T, Core::Command>) command(o);
        else if constexpr (std::is_same_v<T, Core::Replay>) replay(o);
        else if constexpr (std::is_same_v<T, Core::TransfersChanged>) nx_ui_dcc_changed();
        else if constexpr (std::is_same_v<T, Core::Output>) for (const auto& line : o.lines) echo(o.tab, line);
        else if constexpr (std::is_same_v<T, dcc::Ask>) transfer_offer(o);
        else if constexpr (std::is_same_v<T, dcc::Choose>) transfer_choose(o);
        else if constexpr (std::is_same_v<T, dcc::Listed>) transfer_listed(o);
        else if constexpr (std::is_same_v<T, Core::Raw>) {
            for (const auto& line : o.lines) nx_ui_rawlog(key_of(o.net), line.c_str(), o.sent);
        }
        else if constexpr (std::is_same_v<T, Core::Happened>) {
            Touched touched;
            for (const auto& e : o.events) one(e, touched);
            for (const auto id : touched.nets) sync_net(id);
            for (const auto tab : touched.tabs) sync_channel(tab);
            for (const auto tab : touched.users) sync_users(tab);
        }
    }, out);
}

std::vector<std::pair<std::string, std::string>> parse_pairs(std::string_view text) {
    std::vector<std::pair<std::string, std::string>> out;
    while (!text.empty()) {
        auto line = client::next_item(text, '\n');
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (line.starts_with("NAME ")) out.emplace_back(line.substr(5), "");
        else if (line.starts_with("CMD ") && !out.empty()) out.back().second = line.substr(4);
    }
    return out;
}

std::string network_name(NetId id) { return Core::name_of(*shell().core, id); }

int word_type(Tab tab, std::string_view word) {
    for (const std::string_view scheme : {"http://", "https://", "irc://", "ircs://", "ftp://", "file://", "mailto:", "magnet:", "git://", "ssh://"})
        if (word.size() > scheme.size() && same(word.substr(0, scheme.size()), scheme)) return 1;
    if (word.size() > 5 && same(word.substr(0, 4), "www.") && word.find('.', 4) != word.npos) return 1;
    if (const auto* b = shell().buffer(tab)) {
        const auto& net = *shell().network(tab.net);
        auto bare = word;
        while (bare.size() > 1 && net.support().prefix_symbols().contains(bare.front())) bare.remove_prefix(1);
        if (b->members.contains(irc::fold(bare, net.support().casemapping())) || net.support().same(bare, b->name)) return net.support().is_channel(bare) ? 2 : 6;
        if (bare.size() > 1 && net.support().is_channel(bare)) return 2;
    }
    const auto dot = word.rfind('.'), at = word.find('@');
    const bool dotted = dot != word.npos && dot > 0 && word.size() - dot > 2 && std::ranges::all_of(word.substr(dot + 1), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    });
    if (at != word.npos && at > 0 && dotted && dot > at + 1) return 5;
    return 0;
}

}  // namespace nx::app
