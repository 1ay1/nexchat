// SPDX-License-Identifier: MIT
#include "narrate.hpp"

#include <algorithm>
#include <charconv>
#include <ctime>
#include <utility>

#include "text_events.hpp"

namespace nx::app {
namespace {

namespace ev = client::happened;
using client::Buffer, client::Event, client::Network;
using Weight = Line::Weight;

std::string number(long n) { return std::to_string(n); }

std::string span_of(long seconds) {
    const long h = seconds / 3600, m = seconds / 60 % 60, s = seconds % 60;
    const auto two = [](long n) { return (n < 10 ? "0" : "") + number(n); };
    return (h >= 24 ? number(h / 24) + "d " : "") + two(h % 24) + ":" + two(m) + ":" + two(s);
}

std::string joined(const std::vector<std::string>& words, std::size_t from = 0) {
    std::string out;
    for (std::size_t i = from; i < words.size(); ++i) out += (out.empty() ? "" : " ") + words[i];
    return out;
}

struct Narrator {
    const Network&     net;
    std::string_view   name;                    ///< the network's
    const Event&       e;
    const Prefs&       prefs;
    const Buffer*      buffer = net.buffer(e.where);
    std::vector<Line>  out;

    void line(int event, std::vector<std::string> args, unsigned kind = Line::happening, Weight weight = Weight::data) {
        out.push_back({event, std::move(args), kind, weight});
    }
    void star(std::string text, int colour = 24) {
        line(event("Generic Message"), {"\x03" + number(colour) + "*\x0f", std::move(text)});
    }
    [[nodiscard]] std::string here() const { return buffer ? buffer->name : ""; }
    [[nodiscard]] bool in(Buffer::Kind k) const { return buffer && buffer->kind == k; }
    [[nodiscard]] std::string mode_of(const std::string& nick) const {
        const char c = buffer ? net.prefix(*buffer, nick) : '\0';
        return c ? std::string(1, c) : "";
    }
    [[nodiscard]] std::string host_of(const std::string& nick) const {
        const auto* p = net.person(nick);
        return p && !p->host.empty() ? p->user + "@" + p->host : "";
    }
    /// Joins, parts and quits, where they aren't wanted.
    [[nodiscard]] bool quiet() const { return prefs.on("irc_conf_mode"); }

    // ── what's said ─────────────────────────────────────────────────────
    void operator()(const ev::Said& s) {
        if (!s.text.contains('\n')) return one_line(s);
        // several lines in one message: each is shown as one of theirs
        for (std::string_view rest = s.text; !rest.empty();) {
            auto part = s;
            part.text = client::next_item(rest, '\n');
            if (!part.text.empty()) one_line(part);
        }
    }
    void one_line(const ev::Said& s) {
        using Kind = ev::Said::Kind;
        const bool channel = in(Buffer::Kind::channel), chat = in(Buffer::Kind::query);
        auto text = prefs.on("text_stripcolor_msg") ? client::plain_text(s.text) : s.text;
        const bool ours_only = s.own && channel && s.target.size() > 1 && net.support().same(std::string_view{s.target}.substr(1), here());   // /msg @#here
        if (const char only = ours_only ? s.target.front() : s.only; only && channel) text.insert(0, "\x03" "14(to " + std::string{only} + here() + ")\x0f ");   // not everyone sees it
        if (s.own) {
            const bool elsewhere = !s.target.empty() && !ours_only && !net.support().same(s.target, here());
            if (s.kind == Kind::notice) return line(event("Notice Send"), {s.target, text}, Line::notice | Line::own, Weight::none);
            if (elsewhere) return line(event("Message Send"), {s.target, text}, Line::message | Line::own, Weight::none);
            const bool act = s.kind == Kind::action;
            return line(act ? event("Your Action") : event("Your Message"), {s.who, text, mode_of(s.who), ""},
                        Line::message | Line::own | (act ? Line::action : 0u), Weight::none);
        }
        if (s.kind == Kind::notice) {
            if (channel && !net.support().same(s.target, net.nick())) return line(event("Channel Notice"), {s.who, here(), text}, Line::notice, Weight::message);
            if (s.who.contains('.') || s.who.empty()) return line(event("Server Notice"), {text, s.who}, Line::notice);
            return line(event("Notice"), {s.who, text}, Line::notice, Weight::message);
        }
        const bool act = s.kind == Kind::action;
        const unsigned kind = Line::message | (act ? Line::action : 0u) | (s.mention ? Line::mention : 0u);
        // a colour of their own, unless the whole line already stands out
        const auto who = (prefs.on("text_color_nicks") && !(s.mention && channel)
                          ? "\x03" + number(nick_colour(s.who)) + s.who + "\x0f" : s.who) + (s.bot ? " \x03" "14bot\x0f" : "");
        if (channel) {
            const int which = act ? (s.mention ? event("Channel Action Hilight") : event("Channel Action"))
                                  : (s.mention ? event("Channel Msg Hilight") : event("Channel Message"));
            return line(which, {who, text, mode_of(s.who), ""}, kind, s.mention ? Weight::mention : Weight::message);
        }
        const int which = act ? (chat ? event("Private Action to Dialog") : event("Private Action"))
                              : (chat ? event("Private Message to Dialog") : event("Private Message"));
        line(which, {who, text, ""}, kind, Weight::mention);
    }
    void operator()(const ev::Ctcp& c) {
        const auto what = c.args.empty() ? c.command : c.command + " " + c.args;
        if (c.own) return line(event("CTCP Send"), {c.target, what}, Line::happening, Weight::none);
        if (c.reply) return star("CTCP " + c.command + " answer from \x03" "18" + c.who + "\x0f: " + c.args);
        if (net.support().is_channel(c.target)) return line(event("CTCP Generic to Channel"), {what, c.who, c.target});
        line(event("CTCP Generic"), {what, c.who});
    }
    void operator()(const ev::DccNews& d) {
        const auto it = std::ranges::find(text_events, d.event, &TextEvent::name);
        if (it == std::end(text_events)) return;
        const bool offer = d.event == "DCC SEND Offer" || d.event == "DCC CHAT Offer";   // someone waits for an answer
        line(static_cast<int>(it - std::begin(text_events)), d.args, Line::happening, offer ? Weight::mention : Weight::data);
    }
    void operator()(const ev::Unsent& u) {
        for (const auto& t : u.texts) star("Not sent: " + t, 20);
    }
    void operator()(const ev::Deleted& d) {
        const auto whose = d.who.empty() ? "a message" : "\x03" "18" + d.who + "\x0f's message \"" + client::plain_text(d.text) + "\"";
        star("\x03" "18" + d.by + "\x0f deleted " + whose + (d.why.empty() ? "" : " (" + d.why + ")"));
    }

    // ── who is where ────────────────────────────────────────────────────
    void operator()(const ev::Joined& j) {
        if (j.own) return line(event("You Join"), {j.nick, here(), j.user + "@" + j.host, j.account});
        if (!quiet()) line(event("Join"), {j.nick, here(), j.user + "@" + j.host, j.account});
    }
    void operator()(const ev::Parted& p) {
        if (!p.own && quiet()) return;
        const auto host = host_of(p.nick);
        if (p.why.empty()) return line(p.own ? event("You Part") : event("Part"), {p.nick, host, here()});
        line(p.own ? event("You Part with Reason") : event("Part with Reason"), {p.nick, host, here(), p.why});
    }
    void operator()(const ev::Quit& q) {
        if (!quiet()) line(event("Quit"), {q.nick, q.why, host_of(q.nick)});
    }
    void operator()(const ev::Kicked& k) {
        if (k.own) return line(event("You Kicked"), {k.nick, here(), k.by, k.why}, Line::happening, Weight::mention);
        line(event("Kick"), {k.by, k.nick, here(), k.why});
    }
    void operator()(const ev::NickChanged& n) {
        if (n.own) return line(event("Your Nick Changing"), {n.from, n.to});
        if (!prefs.on("irc_hide_nickchange")) line(event("Change Nick"), {n.from, n.to});
    }
    void operator()(const ev::Split& s) {
        constexpr std::size_t shown = 12;
        std::string who;
        for (std::size_t i = 0; i < std::min(shown, s.nicks.size()); ++i) who += (i ? ", " : "") + s.nicks[i];
        if (s.nicks.size() > shown) who += " and " + number(static_cast<long>(s.nicks.size() - shown)) + " more";
        const auto where = s.here.empty() ? "" : " (" + s.here + " and " + s.there + ")";
        star(s.over ? "Back after the netsplit" + where + ": " + who : "Netsplit" + where + ", gone: " + who);
    }
    void operator()(const ev::Renamed& r) {
        if (!r.by.empty()) star("\x03" "18" + r.by + "\x0f renamed \x03" "22" + r.from + "\x0f to \x03" "22" + here() + "\x0f" + (r.why.empty() ? "" : " (" + r.why + ")"), 22);
    }
    void operator()(const ev::Invited& i) {
        if (net.support().same(i.nick, net.nick()))
            return line(event("Invited"), {i.channel, i.by, std::string{name}}, Line::happening, Weight::mention);
        line(event("Invited Other"), {i.channel, i.by, i.nick, std::string{name}});
    }
    void operator()(const ev::Online& o) {
        line(o.online ? event("Notify Online") : event("Notify Offline"), {o.nick, std::string{name}, std::string{name}});
    }

    // ── the channel ─────────────────────────────────────────────────────
    void operator()(const ev::TopicChanged& t) {
        const auto text = prefs.on("text_stripcolor_topic") ? client::plain_text(t.topic) : t.topic;
        if (!t.by.empty()) return line(event("Topic Change"), {t.by, text, here()});
        if (!t.topic.empty()) line(event("Topic"), {here(), text});
    }
    void operator()(const ev::TopicSetBy& t) { line(event("Topic Creation"), {here(), t.by, date(t.at)}); }
    void operator()(const ev::ChannelMade& m) { if (m.asked) line(event("Channel Creation"), {here(), date(m.at)}); }
    void operator()(const ev::ChannelModes& m) { if (m.asked) line(event("Channel Modes"), {here(), m.modes}); }
    void operator()(const ev::ModeChanged& m) {
        if (prefs.on("irc_raw_modes") || !net.support().is_channel(m.target))
            return line(event("Raw Modes"), {m.by, m.modes + (net.support().is_channel(m.target) ? "" : " on " + m.target)});
        std::string_view rest = m.modes;
        const auto letters = client::next_word(rest);
        std::vector<std::string_view> args;
        for (auto w = client::next_word(rest); !w.empty(); w = client::next_word(rest)) args.push_back(w);
        for (const auto& [adding, mode, arg] : net.support().parse_modes(letters, args)) mode_line(m.by, adding, mode, std::string{arg});
    }
    void mode_line(const std::string& by, bool on, char mode, std::string arg) {
        // $1 of "Channel Half-Operator" is said to be who got it, but HexChat always gave who did it
        switch (mode) {
            case 'o': return line(on ? event("Channel Operator") : event("Channel DeOp"), {by, arg});
            case 'h': return line(on ? event("Channel Half-Operator") : event("Channel DeHalfOp"), {by, arg});
            case 'v': return line(on ? event("Channel Voice") : event("Channel DeVoice"), {by, arg});
            case 'b': return line(on ? event("Channel Ban") : event("Channel UnBan"), {by, arg});
            case 'e': return line(on ? event("Channel Exempt") : event("Channel Remove Exempt"), {by, arg});
            case 'I': return line(on ? event("Channel INVITE") : event("Channel Remove Invite"), {by, arg});
            case 'k': return on ? line(event("Channel Set Key"), {by, arg}) : line(event("Channel Remove Keyword"), {by});
            case 'l': return on ? line(event("Channel Set Limit"), {by, arg}) : line(event("Channel Remove Limit"), {by});
            case 'q':   // an owner on some servers, a quiet on others
                if (net.support().is_list('q')) return line(on ? event("Channel Quiet") : event("Channel UnQuiet"), {by, arg});
                break;
            default: break;
        }
        line(event("Channel Mode Generic"), {by, on ? "+" : "-", std::string(1, mode), here() + (arg.empty() ? "" : " " + arg)});
    }
    void operator()(const ev::MaskRow& r) { line(event("Ban List"), {here(), r.mask, r.by, date(r.at)}); }
    void operator()(const ev::ListRow& r) {
        star("\x03" "22" + r.channel + "\x0f " + number(r.users) + "  " + client::plain_text(r.topic), 29);
    }

    // ── the connection ──────────────────────────────────────────────────
    void operator()(const ev::Connecting& c) {
        if (c.address.empty()) return line(event("Server Lookup"), {c.host});
        line(event("Connecting"), {c.host, c.address, number(c.port)});
    }
    void operator()(const ev::Connected& c) {
        if (!c.tls.empty()) line(event("SSL Message"), {"Encrypted: " + c.tls, c.address});
        if (!c.problem.empty()) star("The server's certificate isn't to be trusted: " + c.problem, 20);
        line(event("Connected"), {});
    }
    void operator()(const ev::Disconnected& d) {
        line(event("Disconnected"), {d.why.empty() ? "you left" : d.why}, Line::happening, d.why.empty() ? Weight::data : Weight::message);
        if (d.again_in.count() > 0) star("Trying again in " + number(d.again_in.count()) + (d.again_in.count() == 1 ? " second" : " seconds") + "\xe2\x80\xa6", 23);
    }
    void operator()(const ev::LoginNews& l) {
        if (const auto* f = std::get_if<irc::event::SaslFailed>(&l.what)) star("Couldn't log in: " + f->why, 20);
        if (const auto* r = std::get_if<irc::event::Refused>(&l.what)) line(event("Server Error"), {r->why});
    }
    void operator()(const ev::SelfAway& a) { star(a.away ? "You're marked as away" : "You're no longer marked as away"); }
    void operator()(const ev::Told& t) { star(t.text); }

    void operator()(const ev::ServerSays& s) {
        const auto& p = s.params;
        const auto at = [&](std::size_t i) { return i < p.size() ? p[i] : std::string{}; };
        const auto last = p.empty() ? std::string{} : p.back();
        if (s.command == "FAIL" || s.command == "WARN" || s.command == "NOTE") {
            const int whole = s.command == "FAIL" ? event("Fail") : s.command == "WARN" ? event("Warn") : event("Note");
            const int about = s.command == "FAIL" ? event("Fail Command") : s.command == "WARN" ? event("Warn Command") : event("Note Command");
            if (at(0) == "*" || at(0).empty()) return line(whole, {at(1), last});
            return line(about, {at(0), at(1), last});
        }
        if (s.command == "WALLOPS") return line(event("Receive Wallops"), {at(0), last});
        if (s.command == "ERROR") return line(event("Server Error"), {last});
        int numeric = 0;
        std::from_chars(s.command.data(), s.command.data() + s.command.size(), numeric);
        switch (numeric) {
            case 311: case 314: return line(event("WhoIs Name Line"), {at(0), at(1), at(2), last});
            case 312: return line(event("WhoIs Server Line"), {at(0), at(1) + " (" + last + ")"});
            case 301: return line(event("WhoIs Away Line"), {at(0), last});
            case 307: return line(event("WhoIs Identified"), {at(0), last});
            case 317: {
                long idle = 0;
                const auto text = at(1), since = at(2);
                std::from_chars(text.data(), text.data() + text.size(), idle);
                if (p.size() > 3) return line(event("WhoIs Idle Line with Signon"), {at(0), span_of(idle), date(client::parse_unix(since))});
                return line(event("WhoIs Idle Line"), {at(0), span_of(idle)});
            }
            case 318: case 369: return line(event("WhoIs End"), {at(0)});
            case 319: return line(event("WhoIs Channel/Oper Line"), {at(0), last});
            case 330: return line(event("WhoIs Authenticated"), {at(0), last, at(1)});
            case 338: case 378: return line(event("WhoIs Special"), {at(0), joined(p, 1), s.command});
            case 313: case 320: case 335: case 379: case 671: return line(event("WhoIs Special"), {at(0), last, s.command});
            case 372: case 375:
                if (!prefs.on("irc_skip_motd")) line(event("Motd"), {last, std::string{name}, s.command});
                return;
            case 265: case 266: return line(event("Server Text"), {last, std::string{name}, s.command});   // the text has the numbers
            case 376: return;
            case 760: case 761: return line(event("WhoIs Special"), {at(0), at(1) + ": " + last, s.command});
            case 766: return line(event("WhoIs Special"), {at(0), at(1) + ": not set", s.command});
            default: break;
        }
        if (s.error) return star(joined(p), 20);
        line(event("Server Text"), {joined(p), std::string{name}, s.command});
    }

    template <class Other> void operator()(const Other&) {}   // for the member list, the topic bar…
};

}  // namespace

std::vector<Line> narrate(const Network& network, std::string_view name, const Event& e, const Prefs& prefs) {
    Narrator n{network, name, e, prefs};
    std::visit(n, e.what);
    return std::move(n.out);
}

int nick_colour(std::string_view nick) noexcept {
    constexpr int readable[] = {19, 20, 22, 24, 25, 26, 27, 28, 29};
    unsigned sum = 0;
    for (const char c : nick) sum += static_cast<unsigned char>(c);
    return readable[sum % std::size(readable)];
}

std::string date(client::Time t) {
    const auto when = std::chrono::system_clock::to_time_t(t);
    std::tm here{};
#ifdef _WIN32
    localtime_s(&here, &when);
#else
    localtime_r(&when, &here);
#endif
    char text[64];
    return {text, std::strftime(text, sizeof text, "%a %b %e %H:%M:%S %Y", &here)};
}

}  // namespace nx::app
