// SPDX-License-Identifier: MIT
#pragma once
// nx::client — what a network looks like from here (Buffer, Person), and what
// happens on it (Event). Plain values: a UI, a log or a plugin reads them, and
// only Network changes them.

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "../irc/login.hpp"

namespace nx::client {

/// The time of day, as servers and logs have it.
using Time = std::chrono::sys_time<std::chrono::milliseconds>;

template <class T> using ByName = std::map<std::string, T, std::less<>>;

// ── what there is ───────────────────────────────────────────────────────

/// Stays the same for as long as the buffer is open, whatever it's called.
enum class BufferId : std::uint32_t { server = 0 };

/// Someone we share a channel with: known once, however many channels.
struct Person {
    std::string nick, user, host, account, realname;
    bool away = false, bot = false;
    int  channels = 0;
};

/// A message that can still be answered, reacted to or taken back.
struct Recent {
    Time        when;
    std::string msgid, nick, text;
};

/// Said, and not back from the server yet (echo-message). It's in the buffer it
/// will be shown in: the target's, or where it was typed if that has none.
struct Sending {
    std::string label, target, text;
};

/// A tab: the server's own, a channel, or a private chat.
struct Buffer {
    enum class Kind : std::uint8_t { server, channel, query };

    BufferId    id = BufferId::server;
    Kind        kind = Kind::server;
    std::string name;

    // channels
    bool        joined = false;
    bool        wanted = false;            ///< join it again after a reconnect
    bool        names_known = false;       ///< the whole member list has come
    bool        asked_modes = false, asked_made = false;   ///< by us, on joining: nobody waits for the answer
    std::string key;
    std::string topic, topic_by;
    Time        topic_at{};
    std::map<char, std::string> modes;     ///< and their arguments; not the lists (bans)
    ByName<std::string> members;           ///< folded nick -> "ov", highest first

    Time                newest{};          ///< of the messages here
    Time                kept{};            ///< of those from before, in its scrollback
    Time                read{};            ///< up to here, on any of our devices
    std::deque<Recent>  recent;            ///< oldest first
    std::deque<Sending> sending;           ///< oldest first

    /// "=nick", a DCC chat: the server knows nothing of it.
    [[nodiscard]] bool direct() const { return name.starts_with('='); }
};

// ── what happens ────────────────────────────────────────────────────────

namespace happened {

struct BufferOpened { bool to_front; };
struct BufferClosed {};
struct Renamed      { std::string from, by, why = {}; };   ///< the buffer; `by` "" for a query's new nick

struct Said {
    enum class Kind : std::uint8_t { message, action, notice };
    std::string who, text;
    Kind        kind = Kind::message;
    bool        own = false;
    bool        mention = false;
    bool        bot = false;
    char        only = 0;          ///< '@': for the channel's operators only
    std::string target;            ///< whom it was sent to, as sent
    std::string account, reply_to; ///< "" when not said
};
struct Ctcp        { std::string who, command, args, target; bool reply, own; bool ours = false; };   ///< ours: the program answers (Rules::answered)
struct DccRequest  { std::string who, words; };           ///< "SEND photo.jpg 3221225985 4000 1234"
struct DccNews     { std::string event; std::vector<std::string> args; };   ///< from ../dcc: a text event by its name
struct SendingChanged {};
struct Unsent      { std::vector<std::string> texts; };   ///< the connection went first
struct Typing      { std::string who; enum class State : std::uint8_t { active, paused, done } state; };
struct Reacted     { std::string who, msgid, emoji; bool added; };
struct Deleted     { std::string by, msgid, who, text, why; };   ///< who, text: "" if long gone
struct PickReply   { std::string msgid; };                ///< "" to let them choose

struct Joined      { std::string nick, user, host, account, realname; bool own; };
struct Parted      { std::string nick, why; bool own; };
struct Quit        { std::string nick, why; };
struct Kicked      { std::string nick, by, why; bool own; };
struct NickChanged { std::string from, to; bool own; };
struct Split       { std::vector<std::string> nicks; std::string here, there; bool over; };
struct MembersKnown {};
struct AwayChanged { std::string nick, why; bool away; };
struct AccountChanged  { std::string nick, account; };    ///< "" logged out
struct HostChanged     { std::string nick, user, host; };
struct RealnameChanged { std::string nick, realname; };
struct AboutChanged    { std::string who, what, value; }; ///< "display-name", "avatar"…; value "": taken back
struct Invited     { std::string by, nick, channel; };

struct TopicChanged { std::string by, topic; };           ///< by "": as it is on joining
struct TopicSetBy   { std::string by; Time at; };
struct ModeChanged  { std::string by, target, modes; };   ///< "+ov alice bob"
struct ChannelModes { std::string modes; bool asked; };    ///< asked: by the person, not by us on joining
struct ChannelMade  { Time at; bool asked; };

struct ListRow     { std::string channel; int users; std::string topic; };
struct ListEnd     {};
struct MaskRow     { char mode; std::string mask, by; Time at; };   ///< a ban, an exception…
struct MaskEnd     { char mode; };

struct Online      { std::string nick; bool online; };    ///< a friend
struct ReadUpTo    { Time at; };
/// The end of them. older: we scrolled up for them. said: the messages among
/// them, with those of the pages before if it took several.
/// count -1: it couldn't be asked just now.
struct OldLines    { int count; bool older; int said = 0; };
struct SelfAway    { bool away; };
struct Lag         { std::chrono::milliseconds lag; };
struct LoginNews   { irc::LoginEvent what; };

// from Hub, which has the connections
struct Connecting   { std::string host, address; std::uint16_t port = 0; };   ///< address "": looking it up
struct Connected    { std::string address, tls, problem; };   ///< tls: "TLSv1.3, …", or ""; problem: with the certificate
struct Disconnected { std::string why; std::chrono::seconds again_in; };   ///< why "": we left; again_in 0: we don't come back

/// Anything from the server without a case of its own. command: "401", "FAIL".
struct ServerSays  { std::string command; std::vector<std::string> params; bool error; };
/// nexchat itself has something to say ("Usage: /kick <nick> [reason]").
struct Told        { std::string text; };
struct Registered { std::string account, password; };   ///< /register: it's ours now
struct BouncerChanged {};                            ///< what Network::bouncer() says
struct Found       { std::string place, who, text; Said::Kind kind; };   ///< by a search of the bouncer's history
struct SearchEnd   { std::string text; int hits; std::string trouble; }; ///< `trouble`: a line for each place that failed

}  // namespace happened

using What = std::variant<
    happened::BufferOpened, happened::BufferClosed, happened::Renamed, happened::Said, happened::Ctcp,
    happened::DccRequest, happened::DccNews,
    happened::SendingChanged, happened::Unsent, happened::Typing, happened::Reacted, happened::Deleted,
    happened::PickReply, happened::Joined, happened::Parted, happened::Quit, happened::Kicked,
    happened::NickChanged, happened::Split, happened::MembersKnown, happened::AwayChanged,
    happened::AccountChanged, happened::HostChanged, happened::RealnameChanged, happened::AboutChanged, happened::Invited,
    happened::TopicChanged, happened::TopicSetBy, happened::ModeChanged, happened::ChannelModes,
    happened::ChannelMade, happened::ListRow, happened::ListEnd, happened::MaskRow, happened::MaskEnd,
    happened::Online, happened::ReadUpTo, happened::OldLines, happened::SelfAway, happened::Lag,
    happened::LoginNews, happened::Connecting, happened::Connected, happened::Disconnected,
    happened::ServerSays, happened::Told, happened::Registered, happened::BouncerChanged, happened::Found, happened::SearchEnd>;

struct Event {
    BufferId    where = BufferId::server;
    Time        when{};
    bool        missed = false;    ///< from history: don't alert, don't log it again
    std::string msgid;
    What        what;
};

}  // namespace nx::client
