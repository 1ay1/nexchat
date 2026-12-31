// SPDX-License-Identifier: MIT
// What's said: messages, CTCP, reactions, typing, deleting, read markers, and
// saying something ourselves.
#include <algorithm>
#include <array>
#include <charconv>
#include <utility>

#include "network.hpp"

namespace nx::client {
namespace {

using namespace std::chrono_literals;
using happened::Said;

constexpr std::size_t message_limit = 512;   // CR LF, and the prefix others see, included
constexpr auto typing_every = 3s;
constexpr auto ctcp_window = 30s;
constexpr std::size_t ctcp_most = 5;         // answers in that time; more is someone flooding us

std::string text(std::string_view s) { return std::string{s}; }

/// `key=1234` in "max-bytes=4096,max-lines=24".
std::size_t limit_in(std::string_view list, std::string_view name, std::size_t otherwise) {
    while (!list.empty()) {
        auto item = next_item(list, ',');
        if (next_item(item, '=') != name) continue;
        std::size_t n = 0;
        const auto [end, ec] = std::from_chars(item.data(), item.data() + item.size(), n);
        if (ec == std::errc{} && n > 0) return n;
    }
    return otherwise;
}

/// "IDENTIFY hunter2", to NickServ: sent by /id and the like, and not for a tab.
bool tells_password(std::string_view target, std::string_view words) {
    const auto same = [](std::string_view a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::ascii); };
    target = target.substr(0, target.find('@'));
    if (!same(target, "NickServ") && !same(target, "NS")) return false;
    const auto verb = next_word(words);
    return std::ranges::any_of(std::array{"IDENTIFY", "ID", "LOGIN", "GHOST", "REGISTER", "RECOVER", "REGAIN", "RELEASE"},
                               [&](const char* v) { return same(verb, v); });
}

}  // namespace

// ── theirs ──────────────────────────────────────────────────────────────

/// The buffer something sent to `target` belongs in; nothing: the server's.
char Network::only_for(std::string_view target) const {
    if (target.size() < 2 || !support_.is_channel(target.substr(1)) || by_name_.contains(key(target))) return 0;
    // some servers take it and don't say so: then it's those who have a sign
    const auto signs = support_.get("STATUSMSG").value_or(support_.prefix_symbols());
    return signs.contains(target.front()) ? target.front() : '\0';
}

Buffer* Network::place_of(const Message& m, std::string_view target, bool open_query) {
    if (only_for(target)) target.remove_prefix(1);
    if (support_.is_channel(target)) return find(target);

    const bool own = is_me(m.source.nick);
    const auto other = own ? target : m.source.nick;
    if (other.empty() || m.source.is_server()) return nullptr;
    // a bot answering in private what was asked in a channel
    if (const auto context = m.tags.get("+draft/channel-context"))
        if (auto* b = find(*context); b && b->members.contains(key(other))) return b;
    if (auto* b = find(other)) return b;
    return open_query ? &open(other, false) : nullptr;
}

void Network::said(const Message& m, std::string words) {
    if (znc_answered(m) || playback_listed(m)) return;
    auto target = m.param(0);
    const auto& from = m.source;
    const bool own = is_me(from.nick);
    const bool notice = m.is("NOTICE");
    const auto names = support_.casemapping();

    const bool is_ctcp = words.starts_with('\x01');
    const bool action = words.starts_with("\x01" "ACTION") && (words.size() == 7 || words[7] == ' ' || words[7] == '\x01');
    if (is_ctcp) {
        words.erase(0, action ? std::min<std::size_t>(8, words.size()) : 1);
        if (words.ends_with('\x01')) words.pop_back();
    }

    const char only = only_for(target);
    const bool to_channel = only || support_.is_channel(target);

    if (!own && !from.is_server()) {
        const auto kind = is_ctcp && !action ? (words.starts_with("DCC ") ? Rules::dcc : Rules::ctcp)
                        : notice             ? Rules::notice
                        : to_channel         ? Rules::channel
                                             : Rules::priv;
        if (rules_->ignored(from, kind, names)) return;
    }
    if (to_channel && leaving_.contains(key(only ? target.substr(1) : target))) return;
    if (!ctx_.history) update_person(from);
    // only the real one: anyone can be called Q elsewhere
    if (notice && !settings_.q_password.empty() && !ctx_.history && from.nick == "Q" && from.host == "CServe.quakenet.org" && words.starts_with("CHALLENGE ")) {
        auto rest = std::string_view{words}.substr(10);
        const auto challenge = next_word(rest);
        if (rest.contains("HMAC-SHA-256"))
            send(net::Lane::chore, "PRIVMSG", {Settings::q_service, "CHALLENGEAUTH " + settings_.q_account + " " + irc::challenge_answer(settings_.q_account, settings_.q_password, challenge)});
    }

    if (is_ctcp && !action) {
        if (ctx_.history) return;
        const auto* there = place_of(m, target, false);
        return ctcp(m, there ? there->id : BufferId::server, words);
    }

    // sent from another tab, to someone without one: it's shown there
    auto* waited = own && !ctx_.history ? arrived(target, words) : nullptr;
    if (own && !waited && tells_password(target, words)) return;
    // what we asked ZNC's modules by ourselves
    if (own && !waited && !ctx_.history && target.starts_with('*') && bouncer_.kind == Bouncer::Kind::znc) return;
    auto* b = waited ? waited : place_of(m, target, !notice || ctx_.history);
    const auto who = from.nick.empty() ? std::string_view{server_name_} : from.nick;
    if (b && ctx_.history) {
        const bool known = std::ranges::any_of(b->recent, [&](const Recent& r) {
            if (!r.msgid.empty() && !ctx_.msgid.empty()) return r.msgid == ctx_.msgid;
            return r.text == words && support_.same(r.nick, who) && std::chrono::abs(r.when - ctx_.when) <= 1s;
        });
        if (known) return;
        if (ctx_.history->where == BufferId::server) ctx_.history->where = b->id;
        ++ctx_.history->count;
        ++ctx_.history->said;
    }

    Said what;
    what.who = who;
    what.kind = action ? Said::Kind::action : notice ? Said::Kind::notice : Said::Kind::message;
    what.own = own;
    what.only = only;
    what.target = target;
    what.account = m.tags.get("account").value_or("");
    what.reply_to = m.tags.get("+draft/reply").value_or("");
    auto* const person = find_person(who);
    if (person && m.tags.has("bot")) person->bot = true;
    what.bot = m.tags.has("bot") || (person && person->bot);
    what.mention = !own && !from.is_server() && rules_->mentions(words, nick_, who, names);
    what.text = words;
    if (b) {
        typists_.erase({b->id, what.who});
        if (!waited || waited == &shown_in(BufferId::server, target))
            remember(*b, {ctx_.when, ctx_.msgid, what.who, std::move(words)});
        emit(b->id, std::move(what));
    } else {
        const bool here = settings_.notices_here && !from.is_server() && !from.nick.empty() && buffers_.contains(front_);
        emit(ctx_.answer_to.value_or(here ? front_ : BufferId::server), std::move(what));
    }
}

void Network::remember(Buffer& b, Recent r) {
    b.newest = std::max(b.newest, r.when);
    const auto at = std::ranges::upper_bound(b.recent, r.when, {}, &Recent::when);
    b.recent.insert(at, std::move(r));
    if (b.recent.size() > most_recent) b.recent.pop_front();
}

/// The server has something of ours: it, and what we said before it.
Buffer* Network::arrived(std::string_view target, std::string_view words) {
    for (auto& [id, b] : buffers_) {
        const auto to = [&](const Sending& s) { return support_.same(s.target, target); };
        auto it = ctx_.label.empty() ? b.sending.end() : std::ranges::find(b.sending, ctx_.label, &Sending::label);
        if (it == b.sending.end())
            it = std::ranges::find_if(b.sending, [&](const Sending& s) { return to(s) && s.text == words; });
        if (it == b.sending.end()) continue;
        it = b.sending.erase(it);
        b.sending.erase(std::remove_if(b.sending.begin(), it, to), it);
        emit(id, happened::SendingChanged{});
        return &b;
    }
    return nullptr;
}

Buffer& Network::shown_in(BufferId where, std::string_view target) {
    if (only_for(target)) target.remove_prefix(1);
    auto* b = find(target);
    return b ? *b : buffers_.at(where);
}

/// It's on its way: shown when it comes back, or right now if it won't.
void Network::sent(BufferId where, std::string_view target, std::string label, Said what) {
    auto& b = shown_in(where, target);
    if (has("echo-message")) {
        b.sending.push_back({std::move(label), text(target), std::move(what.text)});
        return emit(b.id, happened::SendingChanged{});
    }
    what.who = nick_;
    what.own = true;
    what.target = target;
    if (&b == &shown_in(BufferId::server, target) && b.id != BufferId::server) remember(b, {now_, {}, nick_, what.text});
    emit(b.id, std::move(what));
}

void Network::ctcp(const Message& m, BufferId where, std::string_view words) {
    const auto all = words;
    std::string command{next_word(words)};
    for (char& c : command) c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
    const bool reply = m.is("NOTICE"), own = is_me(m.source.nick);
    if (command == "DCC" && !reply && !support_.is_channel(m.param(0))) {
        if (!own && !m.source.is_server()) emit(where, happened::DccRequest{text(m.source.nick), text(words)});
        return;
    }
    std::string answer;
    bool ours = false;
    if (!reply && !own && !m.source.empty()) {
        ours = std::ranges::any_of(rules_->answered, [&](const auto& a) { return irc::same_name(a, command, irc::CaseMapping::ascii); });
        if (ours) {}
        else if (command == "PING") answer = text(all);
        else if (command == "VERSION" && !settings_.version.empty()) answer = "VERSION " + settings_.version;
        else if (command == "TIME") answer = "TIME " + format_time(now_);
        else if (command == "CLIENTINFO") answer = "CLIENTINFO ACTION CLIENTINFO DCC PING TIME VERSION";
    }
    if (ours || !answer.empty()) {
        while (!ctcp_answers_.empty() && now_ - ctcp_answers_.front() > ctcp_window) ctcp_answers_.pop_front();
        if (ctcp_answers_.size() >= ctcp_most) ours = false, answer.clear();
        else ctcp_answers_.push_back(now_);
    }
    emit(where, happened::Ctcp{text(m.source.nick), command, text(words), text(m.param(0)), reply, own, ours});
    if (!answer.empty()) send(net::Lane::chore, "NOTICE", {m.source.nick, "\x01" + answer + "\x01"});
}

void Network::on_tagmsg(const Message& m) {
    const auto& from = m.source;
    const bool own = is_me(from.nick);
    const auto kind = support_.is_channel(m.param(0)) ? Rules::channel : Rules::priv;
    if (!own && rules_->ignored(from, kind, support_.casemapping())) return;
    const auto* b = place_of(m, m.param(0), false);
    if (!b) return;

    if (const auto state = m.tags.get("+typing"); state && !own && !ctx_.history) {
        using enum happened::Typing::State;
        if (*state == "active" || *state == "paused") typists_[{b->id, text(from.nick)}] = now_ + (*state == "active" ? 6s : 30s);   // unless they say so again
        else typists_.erase({b->id, text(from.nick)});
        emit(b->id, happened::Typing{text(from.nick), *state == "active" ? active : *state == "paused" ? paused : done});
    }
    auto about = m.tags.get("+draft/reply");
    if (!about || about->empty()) return;
    for (const bool added : {true, false})
        if (auto emoji = m.tags.get(added ? "+draft/react" : "+draft/unreact"); emoji && !emoji->empty())
            emit(b->id, happened::Reacted{text(from.nick), *about, std::move(*emoji), added});
}

void Network::on_redact(const Message& m) {
    const auto kind = support_.is_channel(m.param(0)) ? Rules::channel : Rules::priv;
    if (!is_me(m.source.nick) && rules_->ignored(m.source, kind, support_.casemapping())) return;
    auto* b = place_of(m, m.param(0), false);
    if (!b) return;
    happened::Deleted what{text(m.source.nick), text(m.param(1)), {}, {}, text(m.param(2))};
    if (const auto it = std::ranges::find(b->recent, m.param(1), &Recent::msgid); it != b->recent.end()) {
        what.who = std::move(it->nick);
        what.text = std::move(it->text);
        b->recent.erase(it);
    }
    emit(b->id, std::move(what));
}

void Network::on_markread(const Message& m) {
    auto* b = find(m.param(0));
    auto stamp = m.param(1);
    if (!b || next_item(stamp, '=') != "timestamp") return;
    const auto t = parse_time(stamp);
    if (!t || *t <= b->read) return;
    b->read = *t;
    emit(b->id, happened::ReadUpTo{*t});
}

/// REGISTER or VERIFY: SUCCESS or VERIFICATION_REQUIRED, the account, a message.
void Network::on_register(const Message& m) {
    const auto where = ctx_.answer_to.value_or(BufferId::server);
    const std::string account{m.param(1)}, words{m.params().size() > 2 ? m.last() : std::string_view{}};
    const auto more = words.empty() ? std::string{} : ": " + words;
    if (m.param(0) == "VERIFICATION_REQUIRED") return tell(where, "Not yet" + more + ". When you have it, type /verify and the code");
    if (m.param(0) != "SUCCESS" || account.empty()) return;
    tell(where, "Account " + account + " is yours" + more);
    if (!new_password_.empty()) emit(where, happened::Registered{account, std::exchange(new_password_, {})});
}

/// CHATHISTORY TARGETS nick time: someone wrote to us while we were away.
void Network::on_chathistory(const Message& m) {
    if (m.param(0) != "TARGETS" || m.param(1).empty() || support_.is_channel(m.param(1))) return;
    auto* b = find(m.param(1));
    const auto since = last_seen_ == Time{} ? now_ - 24h * 7 : last_seen_;
    if (b) {
        const auto then = newest_then_.find(key(b->name));
        const auto had = then != newest_then_.end() ? then->second : std::min(b->newest, since);
        if (const auto t = parse_time(m.param(2)); t && *t <= had) return;
        return fetch_history(*b, had);
    }
    int count = settings_.history;
    if (const int most = support_.number("CHATHISTORY", 0); most > 0) count = std::min(count, most);
    latest_[key(m.param(1))] = now_;
    send(net::Lane::show, "CHATHISTORY",
         {"LATEST", m.param(1), "timestamp=" + format_time(std::max(since, kept(m.param(1)))), std::to_string(count)});
}

/// FAIL, WARN, NOTE: command, code, what it's about, and a description.
void Network::on_standard_reply(const Message& m) {
    const bool error = m.is("FAIL");
    if (error && bouncer_refused(m)) return;
    if (error && m.param(0) == "METADATA") return (void)metadata_refused(m);
    if (error && m.param(0) == "CHATHISTORY") {   // no more of it: don't keep them waiting
        for (std::size_t i = 2; i + 1 < m.params().size(); ++i) {
            if (m.param(i) == "TARGETS") targets_asked_.reset();
            latest_.erase(key(m.param(i)));
            if (const auto* b = find(m.param(i))) {
                if (older_.erase(key(b->name))) emit(b->id, happened::OldLines{0, true});
                else if (const auto caught = catching_.extract(key(b->name)); caught && caught.mapped().said) emit(b->id, happened::OldLines{0, false, caught.mapped().said});
            }
        }
    }
    std::optional<BufferId> where = ctx_.answer_to;
    for (std::size_t i = 2; !where && i + 1 < m.params().size(); ++i)
        if (const auto* b = find(m.param(i))) where = b->id;
    server_says(m, error, where);
    if (!error || ctx_.label.empty()) return;
    for (auto& [id, b] : buffers_)
        if (std::erase_if(b.sending, [&](const Sending& s) { return s.label == ctx_.label; }))
            emit(id, happened::SendingChanged{});
}

void Network::on_pong(const Message& m) {
    auto token = m.last();
    if (!token.starts_with("nx")) return server_says(m, false);
    token.remove_prefix(2);
    long long sent = 0;
    const auto [end, ec] = std::from_chars(token.data(), token.data() + token.size(), sent);
    if (ec != std::errc{} || end != token.data() + token.size()) return;
    const auto lag = now_.time_since_epoch().count() - sent;
    if (lag >= 0 && lag < 3'600'000) emit(BufferId::server, happened::Lag{std::chrono::milliseconds{lag}});
    if (has_playback()) playback_ended(Time{Time::duration{sent}});
}

// ── ours ────────────────────────────────────────────────────────────────

/// Bytes of text that fit in one message, as others get it.
std::size_t Network::room_for(std::string_view command, std::string_view target) const {
    const auto* me = person(nick_);
    const std::size_t user = me && !me->user.empty() ? me->user.size() : 11;
    const std::size_t host = me && !me->host.empty() ? me->host.size() : 63;
    // ":nick!user@host COMMAND target :" and CR LF
    const auto around = 1 + nick_.size() + 1 + user + 1 + host + 1 + command.size() + 1 + target.size() + 2 + 2;
    return around + 64 < message_limit ? message_limit - around : 64;
}

void Network::say(BufferId where, std::string_view target, std::string_view words, Said::Kind kind,
                  std::string_view reply_to) {
    if (target.starts_with('=')) {   // a DCC chat goes on without the server
        const auto line = kind == Said::Kind::action ? "\x01" "ACTION " + text(words) + "\x01" : text(words);
        step_.unhandled.push_back({"msg", text(target) + " " + line});
        return;
    }
    if (!online()) return tell(where, "Not connected: nothing was sent.");
    const bool action = kind == Said::Kind::action;
    const std::string_view command = kind == Said::Kind::notice ? "NOTICE" : "PRIVMSG";
    if (kind == Said::Kind::message && words.contains('\n') && has("draft/multiline") && has("batch"))
        return say_multiline(where, target, words, reply_to);

    const bool echo = has("echo-message");
    const auto room = room_for(command, target) - (action ? 9 : 0);
    const auto reply_tag = reply_to.empty() ? std::string{} : "+draft/reply=" + irc::escape_tag(reply_to);
    std::string_view rest = words;
    while (!rest.empty()) {
        auto line = next_item(rest, '\n');
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (line.empty() && !action) continue;
        for (const auto piece : cut(line, room)) {
            auto label = echo ? new_label(where) : std::string{};
            std::string tags = label.empty() ? std::string{} : "label=" + label;
            if (!reply_tag.empty()) tags.append(tags.empty() ? "" : ";").append(reply_tag);
            const auto body = action ? "\x01" "ACTION " + text(piece) + "\x01" : text(piece);
            if (!send(net::Lane::talk, command, {target, body}, tags, where)) return;
            Said what;
            what.text = piece;
            what.kind = kind;
            what.reply_to = reply_to;
            sent(where, target, std::move(label), std::move(what));
        }
        if (action && rest.empty()) break;
    }
    if (typing_in_ == where) typing_in_.reset();   // a message says so by itself
}

/// Several lines as one message (draft/multiline), or as few as it takes.
void Network::say_multiline(BufferId where, std::string_view target, std::string_view words,
                            std::string_view reply_to) {
    const auto limits = login_->value("draft/multiline");
    const auto most_bytes = limit_in(limits, "max-bytes", 4096), most_lines = limit_in(limits, "max-lines", 24);
    const auto room = room_for("PRIVMSG", target);
    const bool echo = has("echo-message");

    struct Piece { std::string_view text; bool goes_on; };
    std::vector<Piece> pieces;
    while (words.ends_with('\n')) words.remove_suffix(1);
    for (auto rest = words; !rest.empty();) {
        auto line = next_item(rest, '\n');
        if (line.ends_with('\r')) line.remove_suffix(1);
        bool goes_on = false;
        for (const auto piece : cut(line, std::min(room, most_bytes))) {
            pieces.push_back({piece, goes_on});
            goes_on = true;
        }
    }

    for (std::size_t i = 0; i < pieces.size();) {
        while (i < pieces.size() && pieces[i].text.empty()) ++i;   // one can't be blank lines only
        std::size_t end = i, bytes = 0;
        std::string whole;
        while (end < pieces.size() && end - i < most_lines) {
            const auto more = pieces[end].text.size() + (end > i && !pieces[end].goes_on ? 1 : 0);
            if (end > i && bytes + more > most_bytes) break;
            bytes += more;
            if (end > i && !pieces[end].goes_on) whole += '\n';
            whole += pieces[end++].text;
        }
        if (end == i) break;

        auto label = echo ? new_label(where) : std::string{};
        std::string tags = label.empty() ? std::string{} : "label=" + label;
        if (!reply_to.empty()) tags.append(tags.empty() ? "" : ";").append("+draft/reply=" + irc::escape_tag(reply_to));
        const auto ref = "m" + std::to_string(++label_count_);
        if (!send(net::Lane::talk, "BATCH", {"+" + ref, "draft/multiline", target}, tags, where)) return;
        for (; i < end; ++i)
            send(net::Lane::talk, "PRIVMSG", {target, pieces[i].text},
                 "batch=" + ref + (pieces[i].goes_on ? ";draft/multiline-concat" : ""), where);
        send(net::Lane::talk, "BATCH", {"-" + ref}, {}, where);

        Said what;
        what.text = std::move(whole);
        what.reply_to = reply_to;
        sent(where, target, std::move(label), std::move(what));
    }
    if (typing_in_ == where) typing_in_.reset();
}

Step Network::reply(BufferId where, std::string_view msgid, std::string_view words, Time now) {
    begin(now);
    const auto* b = buffer(where);
    if (!b || where == BufferId::server) return done();
    if (can_tag("draft/reply") && !msgid.empty()) {
        say(where, b->name, words, Said::Kind::message, msgid);
    } else {   // as people do it by hand
        const auto it = std::ranges::find(b->recent, msgid, &Recent::msgid);
        const auto to = it == b->recent.end() || msgid.empty() ? std::string{} : it->nick + ": ";
        say(where, b->name, to + text(words), Said::Kind::message);
    }
    return done();
}

void Network::send_react(BufferId where, std::string_view msgid, std::string_view emoji, bool add) {
    const auto* b = buffer(where);
    if (!b || where == BufferId::server || b->direct() || msgid.empty() || emoji.empty()) return;
    const std::string_view tag = add ? "draft/react" : "draft/unreact";
    if (!online() || !can_tag(tag)) return tell(where, "This server doesn't pass reactions on.");
    const auto tags = "+" + text(tag) + "=" + irc::escape_tag(emoji) + ";+draft/reply=" + irc::escape_tag(msgid);
    if (send(net::Lane::talk, "TAGMSG", {b->name}, tags, where) && !has("echo-message"))
        emit(where, happened::Reacted{nick_, text(msgid), text(emoji), add});
}

Step Network::react(BufferId where, std::string_view msgid, std::string_view emoji, bool add, Time now) {
    begin(now);
    send_react(where, msgid, emoji, add);
    return done();
}

Step Network::typing(BufferId where, bool words, Time now) {
    begin(now);
    const auto* b = buffer(where);
    if (!settings_.typing || !b || where == BufferId::server || b->direct() || !online() || !can_tag("typing")) return done();
    if (b->kind == Buffer::Kind::channel && !b->joined) return done();
    if (words) {
        if (typing_in_ == where && now - typing_sent_ < typing_every) return done();
        typing_in_ = where;
        typing_sent_ = now;
        send(net::Lane::chore, "TAGMSG", {b->name}, "+typing=active", where);
    } else if (typing_in_ == where) {
        typing_in_.reset();
        send(net::Lane::chore, "TAGMSG", {b->name}, "+typing=done", where);
    }
    return done();
}

// ── past the server (../dcc) ────────────────────────────────────────────

Step Network::request(std::string_view nick, std::string_view words, Time now) {
    begin(now);
    if (online()) send(net::Lane::command, "PRIVMSG", {nick, "\x01" + text(words) + "\x01"});
    return done();
}

Step Network::direct(std::string_view nick, std::string_view words, bool own, bool to_front, Time now) {
    begin(now);
    const auto name = "=" + text(nick);
    const auto id = open(name, to_front).id;
    if (words.empty()) return done();
    Said what;
    what.who = own ? nick_ : text(nick);
    what.own = own;
    what.target = own ? name : nick_;
    if (words.starts_with("\x01" "ACTION ")) {
        what.kind = Said::Kind::action;
        words.remove_prefix(8);
        if (words.ends_with('\x01')) words.remove_suffix(1);
    }
    what.mention = !own && rules_->mentions(words, nick_, nick, support_.casemapping());
    what.text = words;
    emit(id, std::move(what));
    return done();
}

// ── reading ─────────────────────────────────────────────────────────────

Step Network::focus(std::optional<BufferId> where, Time now) {
    begin(now);
    if (where) front_ = *where;
    mark_read();   // the one we leave
    focus_ = where;
    mark_read();
    return done();
}

/// What's in front has been read: our other devices would like to know.
void Network::mark_read() {
    if (!focus_ || focus_ == BufferId::server || !online() || !has("draft/read-marker")) return;
    const auto it = buffers_.find(*focus_);
    if (it == buffers_.end()) return;
    auto& b = it->second;
    if (b.direct() || b.newest <= b.read) return;
    b.read = b.newest;
    send(net::Lane::show, "MARKREAD", {b.name, "timestamp=" + format_time(b.read)});
}

Step Network::older(BufferId where, Time oldest, Time now) {
    begin(now);
    const auto* b = buffer(where);
    if (!b || where == BufferId::server || b->direct() || !online() || !has_history()) return done();
    if (catching_up(where)) {
        emit(where, happened::OldLines{-1, true});
        return done();
    }
    if (!older_.insert(key(b->name)).second) return done();   // asked already
    int count = 100;
    if (const int most = support_.number("CHATHISTORY", 0); most > 0) count = std::min(count, most);
    send(net::Lane::show, "CHATHISTORY",
         {"BEFORE", b->name, "timestamp=" + format_time(oldest), std::to_string(count)}, {}, where);
    return done();
}

}  // namespace nx::client
