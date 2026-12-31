// SPDX-License-Identifier: MIT
// The connection: lines in, batches, logging in, timers, and lines out.
#include "network.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace nx::client {
namespace {

using namespace std::chrono_literals;

constexpr auto ping_every = 30s;
constexpr auto probe_wait = 8s;
constexpr auto ison_every = 60s;
constexpr std::size_t most_batches = 256;             // open at once; no server has reason to
constexpr std::size_t most_text = 64 * 1024;          // of one multi-line message
constexpr std::size_t most_labels = 512;
constexpr std::size_t line_limit = 510;

bool is_history(std::string_view type) {
    return type == "chathistory" || type == "draft/chathistory" || type == "znc.in/playback";
}
bool is_multiline(std::string_view type) { return type == "draft/multiline" || type == "multiline"; }
bool is_split(std::string_view type) { return type == "netsplit" || type == "netjoin"; }

}  // namespace

Network::Network(Settings settings, std::shared_ptr<const Rules> rules)
    : settings_(std::move(settings)), rules_(rules ? std::move(rules) : std::make_shared<const Rules>()) {
    buffers_.emplace(BufferId::server, Buffer{});
    if (!settings_.login.nicks.empty()) nick_ = settings_.login.nicks.front();
}

const Buffer* Network::buffer(BufferId id) const {
    const auto it = buffers_.find(id);
    return it == buffers_.end() ? nullptr : &it->second;
}

const Buffer* Network::buffer(std::string_view name) const {
    const auto it = by_name_.find(key(name));
    return it == by_name_.end() ? nullptr : buffer(it->second);
}

const Person* Network::person(std::string_view nick) const {
    const auto it = people_.find(key(nick));
    return it == people_.end() ? nullptr : &it->second;
}

char Network::prefix(const Buffer& channel, std::string_view nick) const {
    const auto it = channel.members.find(key(nick));
    if (it == channel.members.end() || it->second.empty()) return 0;
    const auto at = support_.prefix_modes().find(it->second.front());
    return at < support_.prefix_symbols().size() ? support_.prefix_symbols()[at] : 0;
}

// ── the connection ──────────────────────────────────────────────────────

void Network::begin(Time now) {
    now_ = now;
    ctx_ = Context{};
    ctx_.when = now;
}

Step Network::opened(Connection c, Time now) {
    begin(now);
    const auto old_names = support_.casemapping();
    support_ = irc::ISupport{};
    if (support_.casemapping() != old_names) refold(old_names);
    account_.clear();
    bouncer_ = {};
    ready_ = false;
    last_heard_ = last_ping_ = opened_at_ = now;

    auto config = settings_.login;
    config.tls = c.tls;
    config.tls_verified = c.verified;
    config.plain_without_tls = c.local;
    config.nonce = std::move(c.nonce);
    if (!config.nicks.empty()) nick_ = config.nicks.front();

    auto& caps = config.caps;
    caps.insert(caps.end(), {
        "server-time", "message-tags", "batch", "echo-message", "labeled-response", "multi-prefix",
        "userhost-in-names", "away-notify", "account-notify", "account-tag", "extended-join", "chghost",
        "setname", "invite-notify", "cap-notify", "extended-monitor", "standard-replies",
        "draft/message-redaction", "draft/read-marker", "draft/channel-rename", "draft/account-registration"});
    caps.insert(caps.end(), {"soju.im/bouncer-networks", "soju.im/bouncer-networks-notify", "soju.im/search", "draft/persistence"});
    if (settings_.history > 0) {
        caps.insert(caps.end(), {"draft/chathistory", "chathistory"});
        config.caps_without_history = {"znc.in/playback"};
        if (settings_.history_events) caps.emplace_back("draft/event-playback");
    }
    if (settings_.multiline) caps.emplace_back("draft/multiline");
    if (settings_.metadata) caps.emplace_back("draft/metadata-2");
    if (away_) caps.emplace_back("draft/pre-away"), config.away = away_why_;

    login_.emplace(std::move(config));
    on_login(login_->start());
    return done();
}

Step Network::closed(Time now) {
    begin(now);
    for (auto& [id, b] : buffers_) {
        if (!b.sending.empty()) {
            happened::Unsent unsent;
            for (auto& s : b.sending) unsent.texts.push_back(std::move(s.text));
            b.sending.clear();
            emit(id, std::move(unsent));
        }
        b.joined = b.names_known = false;
        b.members.clear();
    }
    if (online()) {
        // what was still on its way is asked for again, whatever was said since
        for (const auto& [name, c] : catching_)
            if (auto* b = find(name); b && still(c.asked)) b->newest = std::min(b->newest, c.from);
        // (the latest of a tab that's open aren't: what was said there since is where to go on from)
        bool waiting = targets_asked_ && still(*targets_asked_);
        for (const auto& [name, asked] : latest_)
            if (still(asked) && !find(name)) waiting = true;
        if (!waiting) last_seen_ = last_heard_;
    }
    login_.reset();
    people_.clear();
    batches_.clear();
    labels_.clear();
    quiet_who_.clear();
    leaving_.clear();
    online_.clear();
    older_.clear();
    catching_.clear();
    latest_.clear();
    targets_asked_.reset();
    typists_.clear();
    new_password_.clear();
    ctcp_answers_.clear();
    about_.clear();
    metadata_asked_.clear();
    metadata_later_.clear();
    metadata_begun_ = metadata_off_ = false;
    if (std::exchange(bouncer_, {}).kind != Bouncer::Kind::none) emit(BufferId::server, happened::BouncerChanged{});
    lost_ = {};
    isons_ = 0;
    here_.clear();
    keys_typed_.clear();
    newest_then_.clear();
    join_at_.reset();
    answer_by_.reset();
    typing_in_.reset();
    ready_ = false;
    return done();
}

Step Network::line(std::string_view raw, Time now) {
    begin(now);
    last_heard_ = now;
    answer_by_.reset();
    if (const auto m = irc::parse(raw); m && login_) handle(*m, raw);
    return done();
}

Step Network::tick(Time now) {
    begin(now);
    const auto since_tick = now - std::exchange(last_tick_, now);
    if (!login_) return done();

    // the machine slept, or the clock was set: count from here
    if (since_tick > ping_every || since_tick < 0s) {
        last_heard_ = last_ison_ = now;
        last_ping_ = Time{};
        if (answer_by_) answer_by_ = now + probe_wait;
    }
    if (now - last_heard_ > settings_.dead_after || (answer_by_ && now >= *answer_by_)) {
        hang_up({}, "the server doesn't answer");
        return done();
    }
    if (!online()) return done();

    if (now - last_ping_ >= ping_every || playback_open()) {
        last_ping_ = now;
        send(net::Lane::urgent, "PING", {"nx" + std::to_string(now.time_since_epoch().count())});
    }
    if (join_at_ && now >= *join_at_) join_wanted();
    if (ready_ && watched_ != rules_->friends) {   // /notify
        std::string gone;
        for (const auto& nick : watched_) {
            if (is_friend(nick)) continue;
            online_.erase(key(nick));
            if (!is_lost(nick)) gone.append(gone.empty() ? "" : ",").append(nick);
            if (gone.size() < line_limit / 2) continue;
            if (support_.has("MONITOR")) send(net::Lane::books, "MONITOR", {"-", gone});
            gone.clear();
        }
        if (!gone.empty() && support_.has("MONITOR")) send(net::Lane::books, "MONITOR", {"-", gone});
        last_ison_ = now;
        watch_friends();
    }
    if (ready_ && !support_.has("MONITOR") && now - last_ison_ >= ison_every) {
        last_ison_ = now;
        watch_friends();
    }
    regain();
    std::erase_if(typists_, [&](const auto& t) {
        if (now < t.second) return false;
        if (buffers_.contains(t.first.first)) emit(t.first.first, happened::Typing{t.first.second, happened::Typing::State::done});
        return true;
    });
    metadata_tick();
    mark_read();
    return done();
}

Step Network::probe(Time now) {
    begin(now);
    if (!online()) return done();
    last_ping_ = now;
    answer_by_ = now + probe_wait;
    send(net::Lane::urgent, "PING", {"nx" + std::to_string(now.time_since_epoch().count())});
    return done();
}

Step Network::back(Time now) {
    begin(now);
    away_ = false;
    if (online()) send(net::Lane::urgent, "AWAY", {});
    return done();
}

void Network::hang_up(std::string last, std::string why) {
    if (!step_.hang_up) step_.hang_up = HangUp{std::move(last), std::move(why)};
}

void Network::on_login(irc::LoginStep s) {
    for (auto& line : s.send) step_.send.push_back({net::Lane::urgent, std::move(line)});
    for (auto& event : s.events) {
        if (const auto* welcome = std::get_if<irc::event::Welcome>(&event)) {
            nick_ = welcome->nick;
        } else if (const auto* refused = std::get_if<irc::event::Refused>(&event)) {
            hang_up({}, refused->why);
        } else if (std::holds_alternative<irc::event::StsUpgrade>(event)) {
            hang_up({}, {});
        }
        emit(BufferId::server, happened::LoginNews{std::move(event)});
    }
}

/// The greeting is over, so the server's features are known.
void Network::ready() {
    if (std::exchange(ready_, true)) return;
    if (away_ && !has("draft/pre-away")) send(net::Lane::chore, "AWAY", {away_why_});
    bouncer_caps();
    regain_begin();
    watch_friends();
    last_ison_ = now_;
    metadata_begin();
    bouncer_begin();

    for (const auto& typed : settings_.commands)
        run_command(BufferId::server, std::string_view{typed}.substr(typed.starts_with('/') ? 1 : 0));
    // private messages since we were last here (a week, the first time)
    if (settings_.history > 0 && (has_history() || has_playback())) {
        for (const auto& [id, b] : buffers_)
            if (b.kind == Buffer::Kind::query) newest_then_[key(b.name)] = b.newest;
        targets_asked_ = now_;
    }
    if (settings_.history > 0 && has_history()) {
        const auto since = last_seen_ == Time{} ? now_ - 24h * 7 : last_seen_;
        // channels count too, so as many as they give; and our clock may be behind theirs
        const int most = support_.number("CHATHISTORY", 0);
        send(net::Lane::show, "CHATHISTORY",
             {"TARGETS", "timestamp=" + format_time(since), "timestamp=" + format_time(now_ + 24h),
              std::to_string(most > 0 ? std::min(most, 1000) : 50)});
    } else if (settings_.history > 0 && has_playback()) {
        send(net::Lane::show, "PRIVMSG", {"*playback", "List *"});
    }
    if (!settings_.identify.empty() && account_.empty() && settings_.identify.find_first_of("\r\n") == std::string::npos) {
        step_.send.push_back({net::Lane::chore, settings_.identify});
        join_at_ = now_ + settings_.join_delay;
    } else if (!settings_.q_password.empty()) {
        send(net::Lane::chore, "PRIVMSG", {Settings::q_service, "CHALLENGE"});
        join_at_ = now_ + settings_.join_delay;
    } else {
        join_wanted();
    }
}

void Network::want(std::string_view channel) {
    const auto name = next_word(channel);
    linked_.push_back({std::string{name}, std::string{channel}});
}

void Network::join_wanted() {
    join_at_.reset();
    std::vector<Channel> with_key, others;
    std::set<std::string> seen;
    const auto want = [&](const std::string& name, const std::string& channel_key) {
        if (name.empty() || !seen.insert(key(name)).second) return;
        if (const auto* b = buffer(name); b && b->joined) return;
        (channel_key.empty() ? others : with_key).push_back({name, channel_key});
    };
    for (const auto& [id, b] : buffers_)
        if (b.wanted) want(b.name, b.key);
    for (const auto& c : settings_.channels) want(c.name, c.key);
    for (const auto& c : std::exchange(linked_, {})) {
        joins_typed_.insert(key(c.name));   // as if typed: it comes to the front
        want(c.name, c.key);
    }

    // as many to a line as the server takes; those with a key come first
    std::size_t most = 100;
    if (auto targets = support_.get("TARGMAX")) {
        for (auto rest = *targets; !rest.empty();) {
            auto item = next_item(rest, ',');
            if (next_item(item, ':') != "JOIN" || item.empty()) continue;
            std::size_t n = 0;
            for (const char c : item) n = c >= '0' && c <= '9' ? std::min<std::size_t>(n * 10 + (c - '0'), 1000) : 0;
            if (n) most = n;
        }
    }
    with_key.insert(with_key.end(), std::make_move_iterator(others.begin()), std::make_move_iterator(others.end()));
    std::string names, keys;
    std::size_t count = 0;
    const auto flush = [&] {
        if (keys.empty() && !names.empty()) send(net::Lane::chore, "JOIN", {names});
        else if (!names.empty()) send(net::Lane::chore, "JOIN", {names, keys});
        names.clear(), keys.clear(), count = 0;
    };
    for (const auto& c : with_key) {
        if (count == most || names.size() + keys.size() + c.name.size() + c.key.size() + 10 > line_limit) flush();
        names.append(count ? "," : "").append(c.name);
        if (!c.key.empty()) keys.append(count ? "," : "").append(c.key);
        ++count;
    }
    flush();
}

bool Network::is_friend(std::string_view nick) const {
    return std::ranges::any_of(rules_->friends, [&](const auto& f) { return support_.same(f, nick); });
}

/// And the nick we'd like back, last.
void Network::watch_friends() {
    isons_ = 0;
    here_.clear();
    watched_ = rules_->friends;
    const bool monitor = support_.has("MONITOR");
    const char* const separator = monitor ? "," : " ";
    std::string list;
    const auto flush = [&] {
        if (list.empty()) return;
        if (monitor) send(net::Lane::books, "MONITOR", {"+", list});
        else if (send(net::Lane::books, "ISON", {list})) ++isons_;
        list.clear();
    };
    const auto most = static_cast<std::size_t>(std::max(support_.number("MONITOR", 0), 0));
    std::size_t count = 0;
    const auto add = [&](const std::string& nick) {
        if (monitor && most && count++ >= most) return false;
        if (list.size() + nick.size() + 20 > line_limit) flush();
        if (!list.empty()) list += separator;
        list += nick;
        return true;
    };
    for (const auto& nick : rules_->friends)
        if (!add(nick)) break;
    if (!lost_.nick.empty() && (is_friend(lost_.nick) || add(lost_.nick))) lost_.monitored = monitor;
    flush();
}

// ── one line ────────────────────────────────────────────────────────────

Network::Context Network::context_of(const Message& m) {
    Context c;
    c.when = now_;
    if (m.tags.empty()) return c;
    if (const auto time = m.tags.get("time"))
        if (const auto t = parse_time(*time)) c.when = *t;
    if (auto id = m.tags.get("msgid")) c.msgid = std::move(*id);
    if (auto label = m.tags.get("label")) {
        c.label = std::move(*label);
        if (const auto it = labels_.find(c.label); it != labels_.end()) {
            c.answer_to = it->second;
            labels_.erase(it);
        }
    }
    auto ref = m.tags.get("batch");
    for (int depth = 0; ref && !ref->empty() && depth < 8; ++depth) {
        const auto it = batches_.find(*ref);
        if (it == batches_.end()) break;
        auto& b = it->second;
        if (!c.answer_to) c.answer_to = b.answer_to;
        if (c.label.empty()) c.label = b.label;
        if (!c.split && is_split(b.type)) c.split = &b;
        if (!c.history && is_history(b.type)) c.history = &b;
        ref = b.parent;
    }
    return c;
}

void Network::handle(const Message& m, std::string_view raw) {
    if (m.is("BATCH")) return on_batch(m, raw);

    if (const auto ref = m.tags.get("batch")) {
        const auto it = batches_.find(*ref);
        if (it != batches_.end() && it->second.type == "soju.im/search") return found(m);
        if (it != batches_.end() && is_multiline(it->second.type) && (m.is("PRIVMSG") || m.is("NOTICE"))) {
            auto& b = it->second;
            if (b.first.empty()) b.first = raw;
            else if (b.text.size() < most_text && !m.tags.has("draft/multiline-concat")) b.text += '\n';
            if (b.text.size() < most_text) b.text += m.param(1);
            return;
        }
    }

    ctx_ = context_of(m);
    if (ctx_.history) return replay(m);
    if (m.source.nick == "irc.znc.in") bouncer_is(Bouncer::Kind::znc);   // its caps don't tell: Ergo has them too

    const bool was_online = online();
    on_login(login_->on(m));
    if (m.is("PING")) {
        if (was_online) send(net::Lane::urgent, "PONG", {m.last()});
        return;
    }
    dispatch(m);
}

void Network::dispatch(const Message& m) {
    if (m.numeric) return on_numeric(m);

    using Handler = void (Network::*)(const Message&);
    static const std::unordered_map<std::string_view, Handler> handlers{
        {"PRIVMSG", &Network::on_message},   {"NOTICE", &Network::on_message},
        {"TAGMSG", &Network::on_tagmsg},     {"REDACT", &Network::on_redact},
        {"MARKREAD", &Network::on_markread}, {"CHATHISTORY", &Network::on_chathistory},
        {"REGISTER", &Network::on_register}, {"VERIFY", &Network::on_register},
        {"JOIN", &Network::on_join},         {"PART", &Network::on_part},
        {"QUIT", &Network::on_quit},         {"KICK", &Network::on_kick},
        {"NICK", &Network::on_nick},         {"MODE", &Network::on_mode},
        {"TOPIC", &Network::on_topic},       {"INVITE", &Network::on_invite},
        {"AWAY", &Network::on_away},         {"ACCOUNT", &Network::on_account},
        {"CHGHOST", &Network::on_chghost},   {"SETNAME", &Network::on_setname},
        {"RENAME", &Network::on_rename},     {"PONG", &Network::on_pong},
        {"FAIL", &Network::on_standard_reply}, {"WARN", &Network::on_standard_reply},
        {"NOTE", &Network::on_standard_reply}, {"METADATA", &Network::on_metadata},
        {"BOUNCER", &Network::on_bouncer},   {"PERSISTENCE", &Network::on_persistence},
    };
    std::string name{m.command};
    for (char& c : name) c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
    if (const auto it = handlers.find(name); it != handlers.end()) return (this->*it->second)(m);
    if (name == "CAP") {   // they may be offered later on
        bouncer_caps();
        return metadata_begin();
    }
    if (name == "AUTHENTICATE" || name == "ACK") return;
    server_says(m, name == "ERROR");
}

/// From history: it's shown, and nothing about who is where changes.
void Network::replay(const Message& m) {
    auto& history = *ctx_.history;
    const auto where = history.where;
    const bool message = m.is("PRIVMSG") || m.is("NOTICE");
    ++history.lines;
    if (ctx_.when > history.last) history.edge.clear();
    if (ctx_.when >= history.last) {
        history.last = ctx_.when, history.last_id = ctx_.msgid;
        if (!message) {   // said() knows a message again, nothing knows these
            std::string what{m.command};
            what.append(" ").append(m.source.nick);
            for (const auto p : m.params()) what.append(" ").append(p);
            if (std::ranges::contains(history.skip, what)) return history.edge.push_back(std::move(what));
            history.edge.push_back(std::move(what));
        }
    }
    if (ctx_.when <= history.had) return;
    const auto shown = [&](What what) {
        ++history.count;
        emit(where, std::move(what));
    };
    const std::string who{m.source.nick};

    if (m.is("PRIVMSG") || m.is("NOTICE")) return on_message(m);
    if (m.is("TAGMSG")) return on_tagmsg(m);
    if (m.is("REDACT")) return on_redact(m);
    if (!settings_.history_events || is_me(who)) return;

    if (m.is("JOIN")) {
        const auto account = m.params().size() > 1 && m.param(1) != "*" ? m.param(1) : std::string_view{};
        shown(happened::Joined{who, std::string{m.source.user}, std::string{m.source.host},
                               std::string{account}, std::string{m.param(2)}, false});
    } else if (m.is("PART")) {
        shown(happened::Parted{who, std::string{m.param(1)}, false});
    } else if (m.is("QUIT")) {
        shown(happened::Quit{who, std::string{m.param(0)}});
    } else if (m.is("KICK")) {
        shown(happened::Kicked{std::string{m.param(1)}, who, std::string{m.param(2)}, is_me(m.param(1))});
    } else if (m.is("NICK")) {
        shown(happened::NickChanged{who, std::string{m.param(0)}, false});
    } else if (m.is("TOPIC")) {
        shown(happened::TopicChanged{who, std::string{m.param(1)}});
    } else if (m.is("MODE")) {
        std::string modes;
        for (const auto p : m.params().subspan(std::min<std::size_t>(1, m.params().size())))
            modes.append(modes.empty() ? "" : " ").append(p);
        shown(happened::ModeChanged{who, std::string{m.param(0)}, std::move(modes)});
    }
}

void Network::on_batch(const Message& m, std::string_view raw) {
    auto ref = m.param(0);
    if (ref.size() < 2) return;
    const bool opens = ref.front() == '+';
    ref.remove_prefix(1);

    if (!opens) {
        if (auto node = batches_.extract(std::string{ref})) end_batch(std::move(node.mapped()));
        return;
    }
    if (batches_.size() >= most_batches) return;

    const auto c = context_of(m);
    Batch b;
    b.type = m.param(1);
    for (const auto p : m.params().subspan(std::min<std::size_t>(2, m.params().size()))) b.params.emplace_back(p);
    b.parent = m.tags.get("batch").value_or("");
    b.answer_to = c.answer_to;
    b.label = c.label;
    if (is_multiline(b.type)) b.opening = raw;
    b.end = m.tags.has("draft/chathistory-end");
    if (is_history(b.type) && !b.params.empty()) {
        // a private chat that isn't open: said() opens it, for what isn't ignored
        const auto* there = find(b.params.front());
        if (there) b.where = there->id;
        if (const auto caught = catching_.find(key(b.params.front())); caught != catching_.end()) {
            b.skip = std::move(caught->second.edge);
        } else if (b.type == "znc.in/playback") {
            // ZNC sends all it has, every time we come
            b.had = there ? there->kept : kept(b.params.front());
            if (there && there->recent.size() >= most_recent)
                b.had = std::max(b.had, there->recent.front().when - std::chrono::milliseconds{1});
        }
    }
    if (b.type == "metadata" && !b.answer_to && !b.params.empty()) b.answer_to = metadata_asker(b.params.front());
    batches_.insert_or_assign(std::string{ref}, std::move(b));
}

void Network::end_batch(Batch b) {
    if (is_multiline(b.type)) {
        const auto opening = irc::parse(b.opening), first = irc::parse(b.first);
        if (!opening || !first) return;
        ctx_ = context_of(*opening);
        ctx_.label = b.label;
        ctx_.answer_to = b.answer_to;
        if (auto* history = ctx_.history) {
            ++history->lines;
            if (ctx_.when >= history->last) history->last = ctx_.when, history->last_id = ctx_.msgid;
        }
        said(*first, std::move(b.text));
    } else if (is_split(b.type)) {
        for (auto& [where, nicks] : b.nicks)
            emit(where, happened::Split{std::move(nicks), b.params.empty() ? "" : b.params[0],
                                        b.params.size() < 2 ? "" : b.params[1], b.type == "netjoin"});
    } else if (is_history(b.type) && !b.params.empty()) {
        const auto name = key(b.params.front());
        if (older_.erase(name) > 0) return emit(b.where, happened::OldLines{b.count, true, b.said});
        latest_.erase(name);
        if (next_page(b)) return;
        if (b.lines == 0 && has_playback()) return;   // ZNC's own, which the module left empty: ours comes yet
        const auto caught = catching_.extract(name);
        emit(b.where, happened::OldLines{b.count, false, caught ? caught.mapped().said : b.said});
    } else if (b.type == "draft/chathistory-targets" || b.type == "chathistory-targets") {
        targets_asked_.reset();
    } else if (b.type == "metadata" && b.answer_to && b.count == 0 && !b.params.empty()) {
        tell(*b.answer_to, "Nothing is set for " + b.params.front() + ".");
    } else if (b.type == "soju.im/bouncer-networks") {
        bouncer_listed();
    } else if (b.type == "soju.im/search") {
        search_batch_ended();
    }
}

// ── out ─────────────────────────────────────────────────────────────────

void Network::emit(BufferId where, What what) {
    if (!buffers_.contains(where)) where = BufferId::server;
    step_.events.push_back({where, ctx_.when, ctx_.history != nullptr, ctx_.msgid, std::move(what)});
}

bool Network::send(net::Lane lane, std::string_view command, Params params, std::string_view tags,
                   std::optional<BufferId> about) {
    auto line = irc::compose(command, params);
    if (!line) {
        tell(about.value_or(BufferId::server), "Not sent: " + std::string{irc::describe(line.error())} + ".");
        return false;
    }
    if (!tags.empty()) *line = "@" + std::string{tags} + " " + *line;
    step_.send.push_back({lane, std::move(*line), about && focused(*about)});
    return true;
}

std::string Network::new_label(BufferId where, bool join) {
    if (!has("labeled-response") || !has("batch") || labels_.size() >= most_labels) return {};
    auto label = (join ? "nxj" : "nx") + std::to_string(++label_count_);
    labels_.emplace(label, where);
    return label;
}

bool Network::ask(BufferId where, std::string_view command, Params params) {
    const auto label = settings_.answers_here ? new_label(where, command == "JOIN") : std::string{};
    return send(net::Lane::command, command, params, label.empty() ? "" : "label=" + label, where);
}

void Network::ask_raw(BufferId where, std::string line) {
    if (line.empty()) return;
    if (line.find_first_of(std::string_view{"\r\n\0", 3}) != line.npos)
        return tell(where, "Not sent: that's more than one line.");
    if (line.front() != '@' && settings_.answers_here)
        if (const auto label = new_label(where); !label.empty()) line = "@label=" + label + " " + line;
    step_.send.push_back({net::Lane::command, std::move(line), focused(where)});
}

bool Network::can_tag(std::string_view client_tag) const {
    if (!has("message-tags")) return false;
    auto denied = support_.get("CLIENTTAGDENY").value_or("");
    bool all = false, this_one = false;
    while (!denied.empty()) {
        const auto item = next_item(denied, ',');
        if (item == "*") all = true;
        else if (item == client_tag) this_one = true;
        else if (item.starts_with('-') && item.substr(1) == client_tag) return true;
    }
    return !all && !this_one;
}

}  // namespace nx::client
