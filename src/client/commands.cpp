// SPDX-License-Identifier: MIT
// What's typed: text, and the commands that are about a network. The others
// (/set, /server, /load…) come back in Step::unhandled for the program.
// docs/commands.md is what each of them does.
#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

#include "network.hpp"

namespace nx::client {

using happened::Said;

namespace {

std::string text(std::string_view s) { return std::string{s}; }

struct Emoji { std::string_view name, emoji; };
constexpr std::array emojis{
    Emoji{"+1", "👍"},     Emoji{"-1", "👎"},   Emoji{"heart", "❤️"}, Emoji{"lol", "😂"},   Emoji{"tada", "🎉"},
    Emoji{"eyes", "👀"},   Emoji{"check", "✅"}, Emoji{"x", "❌"},     Emoji{"fire", "🔥"},  Emoji{"thanks", "🙏"},
    Emoji{"sad", "😢"},    Emoji{"wow", "😮"},  Emoji{"think", "🤔"}, Emoji{"wave", "👋"},  Emoji{"100", "💯"},
    Emoji{"rocket", "🚀"}, Emoji{"clap", "👏"},
};
std::string_view emoji_for(std::string_view name) {
    const auto it = std::ranges::find(emojis, name, &Emoji::name);
    return it == emojis.end() ? name : it->emoji;
}

}  // namespace

struct Commands {
    /// Where a command was typed, and what follows it.
    struct At {
        Network&         net;
        BufferId         where;
        std::string_view args;

        [[nodiscard]] const Buffer& buffer() const { return net.buffers_.at(where); }
        [[nodiscard]] bool in_channel() const { return buffer().kind == Buffer::Kind::channel; }
        [[nodiscard]] bool is_channel(std::string_view s) const { return net.support_.is_channel(s); }
        void ask(std::string_view command, Network::Params params) const { net.ask(where, command, params); }
    };
    using Run = bool (*)(At&);   // false: used wrong, say how it goes
    enum Needs : std::uint8_t { nothing, online, channel };
    struct Entry {
        std::string_view name;
        Needs            needs;
        Run              run;
        std::string_view usage;
    };

    // ── talking ─────────────────────────────────────────────────────────

    static void say_here(At& a, Said::Kind kind) {
        if (a.where == BufferId::server) return a.net.tell(a.where, "This isn't a channel or a private chat: nothing was sent.");
        const auto& b = a.buffer();
        if (b.kind == Buffer::Kind::channel && !b.joined && a.net.online())
            return a.net.tell(a.where, "You're not in " + b.name + ": nothing was sent.");
        a.net.say(a.where, b.name, a.args, kind);
    }
    static bool say(At& a) {
        if (!a.args.empty()) say_here(a, Said::Kind::message);
        return true;
    }
    static bool me(At& a) {
        if (a.args.empty()) return false;
        say_here(a, Said::Kind::action);
        return true;
    }
    static bool to_someone(At& a, Said::Kind kind) {
        auto target = text(next_word(a.args));
        if (target == ".") target = a.net.last_messaged_;
        if (target.empty() || a.args.empty()) return false;
        if (!a.is_channel(target)) a.net.last_messaged_ = target;
        a.net.say(a.where, target, a.args, kind);
        return true;
    }
    static bool msg(At& a) {
        if (a.args.starts_with('=')) {   // over a DCC chat
            a.net.step_.unhandled.push_back({"msg", text(a.args)});
            return true;
        }
        return to_someone(a, Said::Kind::message);
    }
    static bool notice(At& a) { return to_someone(a, Said::Kind::notice); }
    static bool query(At& a) {
        auto nick = next_word(a.args);
        const bool to_front = nick != "-nofocus";
        if (!to_front) nick = next_word(a.args);
        if (nick.empty() || a.is_channel(nick)) return false;
        const bool known = a.net.find(nick) != nullptr;
        const auto id = a.net.open(nick, to_front).id;
        if (!known && !nick.starts_with('=')) a.net.fetch_history(a.net.buffers_.at(id));   // what you said to each other before
        if (!a.args.empty()) a.net.say(id, a.net.buffers_.at(id).name, a.args, Said::Kind::message);
        return true;
    }
    static bool send_ctcp(At& a, std::string_view command) {
        const auto target = next_word(a.args);
        if (target.empty() || a.args.empty()) return false;
        auto word = text(next_word(a.args));
        for (char& c : word) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const auto body = "\x01" + word + (a.args.empty() ? "" : " ") + text(a.args) + "\x01";
        if (a.net.send(net::Lane::command, command, {target, body}, {}, a.where) && !a.net.has("echo-message"))
            a.net.emit(a.where, happened::Ctcp{a.net.nick_, word, text(a.args), text(target), command == "NOTICE", true});
        return true;
    }
    static bool ctcp(At& a) { return send_ctcp(a, "PRIVMSG"); }
    static bool nctcp(At& a) { return send_ctcp(a, "NOTICE"); }
    static bool ping(At& a) {
        const auto stamp = std::to_string(a.net.now_.time_since_epoch().count());
        const auto target = next_word(a.args);
        if (target.empty()) return lagcheck(a);
        a.net.send(net::Lane::command, "PRIVMSG", {target, "\x01PING " + stamp + "\x01"}, {}, a.where);
        return true;
    }
    static bool lagcheck(At& a) {
        a.net.last_ping_ = a.net.now_;
        return a.net.send(net::Lane::command, "PING", {"nx" + std::to_string(a.net.now_.time_since_epoch().count())});
    }
    static bool wallchop(At& a) {
        if (a.args.empty()) return false;
        a.net.say(a.where, "@" + a.buffer().name, a.args, Said::Kind::notice);
        return true;
    }

    // ── answering a message ─────────────────────────────────────────────

    /// The newest message here, of `nick` if one is given.
    static const Recent* newest(const At& a, std::string_view nick, bool others = false) {
        const auto& recent = a.buffer().recent;
        const auto it = std::find_if(recent.rbegin(), recent.rend(), [&](const Recent& r) {
            if (r.msgid.empty() || (others && a.net.is_me(r.nick))) return false;
            return nick.empty() || a.net.support_.same(r.nick, nick);
        });
        return it == recent.rend() ? nullptr : &*it;
    }
    static bool nothing_from(At& a, std::string_view nick) {
        a.net.tell(a.where, nick.empty() ? "There's no message here to do that with."
                                         : "There's no message of " + text(nick) + "'s here to do that with.");
        return true;
    }
    static bool reply(At& a) {
        const auto nick = next_word(a.args);
        if (nick.empty()) {
            a.net.emit(a.where, happened::PickReply{});
            return true;
        }
        const auto* r = newest(a, nick);
        const bool tag = a.net.can_tag("draft/reply");
        if (a.args.empty()) {
            if (!r) return nothing_from(a, nick);
            a.net.emit(a.where, happened::PickReply{r->msgid});
        } else if (r && tag) {
            a.net.say(a.where, a.buffer().name, a.args, Said::Kind::message, text(r->msgid));
        } else {
            a.net.say(a.where, a.buffer().name, text(nick) + a.net.settings_.addressee_suffix + " " + text(a.args), Said::Kind::message);
        }
        return true;
    }
    static bool do_react(At& a, bool add) {
        auto first = next_word(a.args);
        std::string_view nick;
        if (!a.args.empty()) nick = std::exchange(first, next_word(a.args));
        if (first.empty()) return false;
        if (!a.net.can_tag("draft/react")) a.net.tell(a.where, "This server doesn't pass reactions on.");
        else if (const auto* r = newest(a, nick)) a.net.send_react(a.where, text(r->msgid), emoji_for(first), add);
        else nothing_from(a, nick);
        return true;
    }
    static bool react(At& a) { return do_react(a, true); }
    static bool unreact(At& a) { return do_react(a, false); }
    static bool delete_message(At& a) {
        if (!a.net.has("draft/message-redaction")) {
            a.net.tell(a.where, "This server can't delete messages.");
            return true;
        }
        const auto nick = next_word(a.args);
        const auto* r = newest(a, nick.empty() ? std::string_view{a.net.nick_} : nick);
        if (!r) return nothing_from(a, nick);
        if (a.args.empty()) a.ask("REDACT", {a.buffer().name, r->msgid});
        else a.ask("REDACT", {a.buffer().name, r->msgid, a.args});
        return true;
    }

    // ── channels ────────────────────────────────────────────────────────

    static bool join(At& a) {
        const auto names = next_word(a.args), keys = next_word(a.args);
        if (names.empty()) return false;
        std::string ask_for;
        auto keys_left = keys;
        for (auto rest = names; !rest.empty();) {
            const auto name = next_item(rest, ',');
            const auto channel_key = next_item(keys_left, ',');
            if (name.empty()) continue;
            auto* b = a.net.find(name);
            if (b && b->joined) {
                a.net.emit(b->id, happened::BufferOpened{true});
                continue;
            }
            if (b && !channel_key.empty()) b->key = channel_key;
            else if (!channel_key.empty()) a.net.keys_typed_[a.net.key(name)] = channel_key;
            a.net.joins_typed_.insert(a.net.key(name));
            ask_for.append(ask_for.empty() ? "" : ",").append(name);
        }
        if (ask_for.empty()) return true;
        // some were left out: then the keys would go to the wrong ones
        if (keys.empty() || ask_for.size() != names.size()) a.ask("JOIN", {ask_for});
        else a.ask("JOIN", {ask_for, keys});
        return true;
    }
    static bool part(At& a) {
        auto rest = a.args;
        auto channels = text(next_word(rest));
        if (a.is_channel(channels)) a.args = rest;
        else if (a.in_channel()) channels = a.buffer().name;
        else return false;
        const auto why = a.args.empty() ? std::string_view{a.net.settings_.part_message} : a.args;
        if (why.empty()) a.ask("PART", {channels});
        else a.ask("PART", {channels, why});
        return true;
    }
    static bool cycle(At& a) {
        auto name = text(next_word(a.args));
        if (name.empty() && a.in_channel()) name = a.buffer().name;
        const auto* b = a.net.buffer(name);
        if (!b || b->kind != Buffer::Kind::channel) return false;
        const auto channel_key = b->key;
        a.ask("PART", {name});
        if (channel_key.empty()) a.ask("JOIN", {name});
        else a.ask("JOIN", {name, channel_key});
        return true;
    }
    static bool topic(At& a) {
        auto rest = a.args;
        auto channel = text(next_word(rest));
        if (a.is_channel(channel)) a.args = rest;
        else if (a.in_channel()) channel = a.buffer().name;
        else return false;
        if (a.args.empty()) a.ask("TOPIC", {channel});
        else a.ask("TOPIC", {channel, a.args});
        return true;
    }
    static bool names(At& a) {
        auto channel = text(next_word(a.args));
        if (channel.empty() && a.in_channel()) channel = a.buffer().name;
        if (channel.empty()) return false;
        a.ask("NAMES", {channel});
        return true;
    }
    static bool list(At& a) {
        a.net.ask_raw(a.where, "LIST" + (a.args.empty() ? "" : " " + text(a.args)));
        return true;
    }
    static bool invite(At& a) {
        const auto nick = next_word(a.args);
        auto channel = text(next_word(a.args));
        if (channel.empty() && a.in_channel()) channel = a.buffer().name;
        if (nick.empty() || channel.empty()) return false;
        a.ask("INVITE", {nick, channel});
        return true;
    }
    static bool mode(At& a) {
        auto rest = a.args;
        auto target = text(next_word(rest));
        const bool named = !target.empty() && target.front() != '+' && target.front() != '-';
        if (named) a.args = rest;
        else target = a.in_channel() ? a.buffer().name : a.net.nick_;
        a.net.ask_raw(a.where, "MODE " + target + (a.args.empty() ? "" : " " + text(a.args)));
        return true;
    }

    // ── keeping order ───────────────────────────────────────────────────

    /// One mode for many, as many to a line as the server takes.
    static void set_modes(At& a, char sign, char letter, const std::vector<std::string>& who) {
        const auto most = static_cast<std::size_t>(std::clamp(a.net.support_.number("MODES", 3), 1, 20));
        for (std::size_t i = 0; i < who.size(); i += most) {
            std::string line = "MODE " + a.buffer().name + " " + sign;
            const auto end = std::min(i + most, who.size());
            line.append(end - i, letter);
            for (auto j = i; j < end; ++j) line += " " + who[j];
            a.net.ask_raw(a.where, std::move(line));
        }
    }
    template <char sign, char letter> static bool give(At& a) {
        std::vector<std::string> who;
        while (!a.args.empty()) who.emplace_back(next_word(a.args));
        set_modes(a, sign, letter, who);
        return !who.empty();
    }
    /// Everyone who has it not (+) or has it (-), but us.
    template <char sign, char letter> static bool give_all(At& a) {
        std::vector<std::string> who;
        for (const auto& [name, modes] : a.buffer().members)
            if (const auto* p = a.net.person(name); p && !a.net.is_me(p->nick) && modes.contains(letter) == (sign == '-'))
                who.push_back(p->nick);
        set_modes(a, sign, letter, who);
        return true;
    }
    static void kick_one(At& a, std::string_view nick, std::string_view why) {
        if (why.empty()) a.ask("KICK", {a.buffer().name, nick});
        else a.ask("KICK", {a.buffer().name, nick, why});
    }
    static bool kick(At& a) {
        const auto nick = next_word(a.args);
        if (nick.empty()) return false;
        kick_one(a, nick, a.args);
        return true;
    }
    static bool mkick(At& a) {
        // the others with a say first, or they'd get to answer
        std::vector<std::pair<bool, std::string>> who;
        for (const auto& [name, modes] : a.buffer().members)
            if (const auto* p = a.net.person(name); p && !a.net.is_me(p->nick)) who.emplace_back(modes.empty(), p->nick);
        std::ranges::stable_sort(who, {}, [](const auto& w) { return w.first; });
        for (const auto& [plain, nick] : who) kick_one(a, nick, a.args);
        return true;
    }
    /// A nick's mask, by its host. type: 0 *!*@*.host  1 *!*@host
    /// 2 *!*user@*.host  3 *!*user@host. A mask stays as it is.
    static std::string mask_of(const At& a, std::string_view who, std::string_view type) {
        if (who.find_first_of("!@*?:$") != who.npos) return text(who);
        const auto* p = a.net.person(who);
        if (!p || p->host.empty()) return text(who) + "!*@*";
        const int kind = type.size() == 1 && type[0] >= '0' && type[0] <= '3' ? type[0] - '0' : a.net.settings_.ban_type;
        std::string host = p->host;
        if (kind == 0 || kind == 2) {
            const bool cloak = host.contains('/') || host.contains(':');
            const bool address = host.find_first_not_of("0123456789.") == host.npos;
            if (address && host.contains('.')) host = host.substr(0, host.rfind('.')) + ".*";
            else if (!cloak && std::ranges::count(host, '.') >= 2) host = "*" + host.substr(host.find('.'));
        }
        auto user = std::string_view{p->user};
        if (user.starts_with('~')) user.remove_prefix(1);
        return "*!*" + (kind >= 2 ? text(user) : std::string{}) + "@" + host;
    }
    static bool ban_with(At& a, char letter) {
        const auto who = next_word(a.args);
        if (who.empty()) {
            a.net.ask_raw(a.where, "MODE " + a.buffer().name + " +" + letter);   // the list
            return true;
        }
        set_modes(a, '+', letter, {mask_of(a, who, next_word(a.args))});
        return true;
    }
    static bool has_quiet(At& a) {
        if (a.net.support_.is_list('q')) return true;
        a.net.tell(a.where, "This server can't quiet people.");
        return false;
    }
    static bool ban(At& a) { return ban_with(a, 'b'); }
    static bool quiet(At& a) { return !has_quiet(a) || ban_with(a, 'q'); }
    static bool unban(At& a) { return give<'-', 'b'>(a); }
    static bool unquiet(At& a) { return !has_quiet(a) || give<'-', 'q'>(a); }
    static bool kickban(At& a) {
        const auto nick = next_word(a.args);
        if (nick.empty()) return false;
        set_modes(a, '+', 'b', {mask_of(a, nick, {})});
        kick_one(a, nick, a.args);
        return true;
    }

    // ── ourselves ───────────────────────────────────────────────────────

    static bool nick(At& a) {
        const auto name = next_word(a.args);
        if (name.empty()) return false;
        if (a.net.online()) {
            if (!a.net.is_lost(name)) a.net.regain_stop();
            a.ask("NICK", {name});
        } else {   // for the next connection
            auto& nicks = a.net.settings_.login.nicks;
            std::erase(nicks, name);
            nicks.insert(nicks.begin(), text(name));
            a.net.nick_ = name;
        }
        return true;
    }
    static bool away(At& a) {
        const auto& usual = a.net.settings_.away_message;
        a.net.away_why_ = !a.args.empty() ? text(a.args) : !usual.empty() ? usual : "Away";
        a.ask("AWAY", {a.net.away_why_});
        return true;
    }
    static bool back(At& a) {
        a.ask("AWAY", {});
        return true;
    }
    static bool setname(At& a) {
        if (a.args.empty()) return false;
        if (a.net.has("setname")) a.ask("SETNAME", {a.args});
        else a.net.tell(a.where, "This server can't change your real name while you're connected.");
        return true;
    }
    static bool set_own(At& a, std::string_view what) {
        if (a.args.empty()) return false;
        a.net.ask_metadata(a.where, "*", "SET", what, a.args);
        return true;
    }
    static bool displayname(At& a) { return set_own(a, "display-name"); }
    static bool avatar(At& a) { return set_own(a, "avatar"); }
    static bool metadata(At& a) {
        constexpr std::array<std::string_view, 5> verbs{"SET", "UNSET", "GET", "CLEAR", "LIST"};
        const auto is_verb = [&](std::string_view w) {
            return std::ranges::any_of(verbs, [&](auto v) { return irc::same_name(v, w, irc::CaseMapping::ascii); });
        };
        auto word = next_word(a.args);
        std::string_view target = "*";
        if (!word.empty() && !is_verb(word)) {
            target = word;
            word = next_word(a.args);
        }
        std::string verb = word.empty() ? "LIST" : text(word);
        for (char& c : verb) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (!is_verb(verb)) return false;
        if (verb == "CLEAR" || verb == "LIST") {
            a.net.ask_metadata(a.where, target, verb);
            return true;
        }
        auto what = next_word(a.args);
        if (what.empty()) return false;
        if (verb != "GET") {   // UNSET is a SET of nothing
            if (verb == "UNSET") a.args = {};
            a.net.ask_metadata(a.where, target, "SET", what, a.args);
            return true;
        }
        for (; !what.empty(); what = next_word(a.args)) a.net.ask_metadata(a.where, target, verb, what);
        return true;
    }
    static bool to_nickserv(At& a, std::string_view words) {
        a.net.send(net::Lane::command, "PRIVMSG", {"NickServ", words}, {}, a.where);
        return true;
    }
    static bool id(At& a) { return !a.args.empty() && to_nickserv(a, "IDENTIFY " + text(a.args)); }
    static bool ghost(At& a) { return !a.args.empty() && to_nickserv(a, "GHOST " + text(a.args)); }
    static bool register_account(At& a) {
        const auto password = next_word(a.args), email = next_word(a.args);
        if (password.empty()) return false;
        if (a.net.has("draft/account-registration")) {
            a.net.new_password_ = password;
            a.ask("REGISTER", {"*", email.empty() ? std::string_view{"*"} : email, password});
        } else
            to_nickserv(a, "REGISTER " + text(password) + (email.empty() ? "" : " " + text(email)));
        return true;
    }
    static bool verify(At& a) {
        const auto code = next_word(a.args);
        if (code.empty()) return false;
        if (a.net.has("draft/account-registration")) a.ask("VERIFY", {a.net.nick_, code});
        else to_nickserv(a, "CONFIRM " + text(code));
        return true;
    }

    // ── the connection ──────────────────────────────────────────────────

    static bool quote(At& a) {
        if (a.args.empty()) return false;
        a.net.ask_raw(a.where, text(a.args));
        return true;
    }
    static bool bouncer(At& a) { return a.net.bouncer_command(a.where, a.args); }
    static bool quit(At& a) {
        const auto why = a.args.empty() ? std::string_view{a.net.settings_.quit_message} : a.args;
        const auto line = why.empty() ? irc::compose("QUIT", {}) : irc::compose("QUIT", {why});
        a.net.hang_up(line.value_or("QUIT"), {});
        return true;
    }
    static bool flushq(At& a) {
        a.net.step_.forget_queue = true;
        for (auto& [id, b] : a.net.buffers_)
            if (!std::exchange(b.sending, {}).empty()) a.net.emit(id, happened::SendingChanged{});
        return true;
    }
    static bool close(At& a) {
        if (!a.args.empty() || a.where == BufferId::server) {   // -m: every private chat
            a.net.step_.unhandled.push_back({"close", text(a.args)});
            return true;
        }
        close_buffer(a.net, a.where);
        return true;
    }
    static void close_buffer(Network& net, BufferId where) {
        const auto* b = net.buffer(where);
        if (!b || where == BufferId::server) return;
        if (b->joined && net.online()) {
            const auto& why = net.settings_.part_message;
            if (why.empty()) net.send(net::Lane::command, "PART", {b->name});
            else net.send(net::Lane::command, "PART", {b->name, why});
            net.leaving_.insert(net.key(b->name));
        }
        net.remove(where);
    }

    static constexpr std::array table{   // sorted
        Entry{"avatar", online, avatar, "<link>"},
        Entry{"away", online, away, "[<reason>]"},
        Entry{"back", online, back, ""},
        Entry{"ban", channel, ban, "<mask> [<bantype>]"},
        Entry{"bouncer", nothing, bouncer, "[list | add <name> <host>[:port] [-notls] [<nick>] | del <name> | on | off | setup | set | log | remove]"},
        Entry{"close", nothing, close, "[-m]"},
        Entry{"ctcp", online, ctcp, "<nick> <message>"},
        Entry{"cycle", online, cycle, "[<channel>]"},
        Entry{"dehop", channel, give<'-', 'h'>, "<nick>"},
        Entry{"delete", online, delete_message, "[<nick> [<reason>]]"},
        Entry{"deop", channel, give<'-', 'o'>, "<nick>"},
        Entry{"devoice", channel, give<'-', 'v'>, "<nick>"},
        Entry{"displayname", online, displayname, "<name>"},
        Entry{"flushq", online, flushq, ""},
        Entry{"ghost", online, ghost, "<nick> [<password>]"},
        Entry{"hop", channel, give<'+', 'h'>, "<nick>"},
        Entry{"id", online, id, "<password>"},
        Entry{"invite", online, invite, "<nick> [<channel>]"},
        Entry{"join", online, join, "<channel> [<key>]"},
        Entry{"kick", channel, kick, "<nick> [<reason>]"},
        Entry{"kickban", channel, kickban, "<nick> [<reason>]"},
        Entry{"lagcheck", online, lagcheck, ""},
        Entry{"list", online, list, ""},
        Entry{"mdehop", channel, give_all<'-', 'h'>, ""},
        Entry{"mdeop", channel, give_all<'-', 'o'>, ""},
        Entry{"me", nothing, me, "<action>"},
        Entry{"metadata", online, metadata, "[<nick or #channel>] [set <key> <text> | unset <key> | get <key>... | clear]"},
        Entry{"mhop", channel, give_all<'+', 'h'>, ""},
        Entry{"mkick", channel, mkick, "[<reason>]"},
        Entry{"mode", online, mode, "<channel or nick> <+/-modes> [<values>]"},
        Entry{"mop", channel, give_all<'+', 'o'>, ""},
        Entry{"msg", nothing, msg, "<nick> <message>"},
        Entry{"names", online, names, "[<channel>]"},
        Entry{"nctcp", online, nctcp, "<nick> <message>"},
        Entry{"nick", nothing, nick, "<nickname>"},
        Entry{"notice", online, notice, "<nick or channel> <message>"},
        Entry{"op", channel, give<'+', 'o'>, "<nick>"},
        Entry{"part", online, part, "[<channel>] [<reason>]"},
        Entry{"ping", online, ping, "[<nick or channel>]"},
        Entry{"query", nothing, query, "[-nofocus] <nick> [<message>]"},
        Entry{"quiet", channel, quiet, "<mask> [<quiettype>]"},
        Entry{"quit", nothing, quit, "[<reason>]"},
        Entry{"quote", online, quote, "<text>"},
        Entry{"react", online, react, "[<nick>] <emoji>"},
        Entry{"register", online, register_account, "<password> [<email>]"},
        Entry{"reply", online, reply, "[<nick> [<message>]]"},
        Entry{"say", nothing, say, "<text>"},
        Entry{"setname", online, setname, "<real name>"},
        Entry{"topic", online, topic, "[<topic>]"},
        Entry{"unban", channel, unban, "<mask> [<mask>...]"},
        Entry{"unquiet", channel, unquiet, "<mask> [<mask>...]"},
        Entry{"unreact", online, unreact, "[<nick>] <emoji>"},
        Entry{"verify", online, verify, "<code>"},
        Entry{"voice", channel, give<'+', 'v'>, "<nick>"},
        Entry{"wallchop", channel, wallchop, "<message>"},
    };
};

static_assert(std::ranges::is_sorted(Commands::table, {}, &Commands::Entry::name));

void Network::run_command(BufferId where, std::string_view typed) {
    if (!buffers_.contains(where)) return;
    std::string name{next_word(typed)};
    if (name.empty()) return;
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    const auto it = std::ranges::lower_bound(Commands::table, name, {}, &Commands::Entry::name);
    if (it == Commands::table.end() || it->name != name) {
        step_.unhandled.push_back({std::move(name), std::string{typed}});
        return;
    }
    if (it->needs != Commands::nothing && !online()) return tell(where, "Not connected. Try /server or /reconnect.");
    if (it->needs == Commands::channel && buffers_.at(where).kind != Buffer::Kind::channel)
        return tell(where, "/" + name + " is for a channel: type it in one.");
    Commands::At at{*this, where, typed};
    if (!it->run(at)) tell(where, "Usage: /" + name + " " + std::string{it->usage});
}

Step Network::command(BufferId where, std::string_view typed, Time now) {
    begin(now);
    run_command(where, typed);
    return done();
}

Step Network::input(BufferId where, std::string_view typed, Time now) {
    begin(now);
    if (!buffers_.contains(where) || typed.empty()) return done();
    if (typed.starts_with('/')) {
        run_command(where, typed.substr(1));
    } else {
        Commands::At at{*this, where, typed};
        Commands::say_here(at, Said::Kind::message);
    }
    return done();
}

Step Network::close(BufferId where, Time now) {
    begin(now);
    Commands::close_buffer(*this, where);
    return done();
}

}  // namespace nx::client
