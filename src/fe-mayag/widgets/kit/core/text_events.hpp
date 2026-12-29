// SPDX-License-Identifier: MIT
#pragma once
// text_events.hpp — how each thing that happens is printed
//
// Every line the client prints is a text event: a name, a format and the
// arguments it was given. The format is a small template language:
//
//   $1..$9   the arguments          $t   the column break (nick | message)
//   %B bold  %C colour (%C18, %C18,20)  %U underline  %I italic
//   %R reverse  %H hidden  %O reset  %% a percent sign
//
// It expands to the mIRC control codes the chat box already draws, so a
// user's edited format and a server's own colours go through one renderer.
// The defaults below are nexchat's own (MIT); the Text Events window edits them.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nx::kit::core {

/// Every event, in the order the Text Events window lists them.
enum class Ev : std::uint8_t {
    ban_list, banned, cap_list, change_nick, chan_action, chan_action_hilight, chan_creation, chan_message,
    chan_mode, chan_msg_hilight, chan_notice, chan_url, connected, connecting, ctcp_generic, ctcp_send,
    disconnected, generic, invited, join, kick, motd, nick_in_use, notice, notice_send, part, part_reason,
    private_action, private_message, quit, raw_modes, server_error, server_text, topic, topic_change,
    topic_creation, user_away, whois, you_joined, you_kicked, you_parted, your_action, your_message,
    your_nick_change, message_send, notify_online, notify_offline,
    count_
};

inline constexpr std::size_t event_count = static_cast<std::size_t>(Ev::count_);

/// The channel's metadata: someone came, went, changed name or set a mode.
/// The chat can fold runs of these into one quiet line.
[[nodiscard]] constexpr bool is_meta(Ev e) noexcept {
    return e == Ev::join || e == Ev::part || e == Ev::part_reason || e == Ev::quit || e == Ev::change_nick
        || e == Ev::chan_mode;
}

struct EventFormat {
    std::string name, format;
    std::vector<std::string> args;   ///< what $1, $2 ... are, for the editor
    friend bool operator==(const EventFormat&, const EventFormat&) = default;
};

namespace detail {
struct EventDef {
    std::string_view name, format;
    std::array<std::string_view, 4> args;
};
// Colours: 18 nick, 19 highlight, 20 you, 22 channel, 23 good news,
// 24 bad news, 26 operator, 28 old name, 29 server, 30 dim
inline constexpr std::array<EventDef, event_count> event_defs{{
    {"Ban List", "%C26--%O$tban on %C22$1%O: %C18$2%O set by %C26$3%O, $4", {"Channel", "Mask", "Set by", "When"}},
    {"Banned", "%C24!!%O$tcan't join %C22$1%O: you are banned", {"Channel"}},
    {"Capability List", "%C29--%O$tserver capabilities: %C30$2%O", {"Server", "Capabilities"}},
    {"Change Nick", "%C30--%O$t%C28$1%O is now %C18$2%O", {"Old nick", "New nick"}},
    {"Channel Action", "%C18*%O$t%B$1%B $2", {"Nick", "Action", "Mode char"}},
    {"Channel Action Hilight", "%C19*%O$t%C19%B$1%B $2", {"Nick", "Action", "Mode char"}},
    {"Channel Creation", "%C30--%O$t%C22$1%O was created %C30$2%O", {"Channel", "When"}},
    {"Channel Message", "%C30$3%O$1$t$2", {"Nick", "Text", "Mode char"}},
    {"Channel Mode", "%C26--%O$t%C26$1%O set %B$2%B on %C22$3%O", {"Nick", "Modes", "Channel"}},
    {"Channel Msg Hilight", "%C19$3%B$1%B$t%C19$2", {"Nick", "Text", "Mode char"}},
    {"Channel Notice", "%C18-$1/$2-%O$t$3", {"From", "Channel", "Text"}},
    {"Channel Url", "%C29--%O$turl for %C22$1%O: %U$2", {"Channel", "URL"}},
    {"Connected", "%C23--%O$tconnected, registering...", {}},
    {"Connecting", "%C29--%O$tconnecting to %C29$1%O (%C30$2%O) port $3...", {"Host", "Address", "Port"}},
    {"CTCP Generic", "%C26--%O$t%C18$2%O asked for %B$1%B", {"Request", "Nick"}},
    {"CTCP Send", "%C30>$1<%O$tctcp %B$2%B", {"Receiver", "Request"}},
    {"Disconnected", "%C24--%O$tdisconnected: $1", {"Reason"}},
    {"Generic Message", "$1$t$2", {"Left", "Right"}},
    {"Invited", "%C23--%O$t%C18$2%O invites you to %C22$1%O", {"Channel", "From", "Server"}},
    {"Join", "%C23-->%O$t%C18$1%O %C30($3)%O joined %C22$2%O", {"Nick", "Channel", "Host", "Account"}},
    {"Kick", "%C24<--%O$t%C26$1%O kicked %C18$2%O from %C22$3%O %C30($4)%O", {"Kicker", "Nick", "Channel", "Reason"}},
    {"Motd", "%C29%O$t$1", {"Text"}},
    {"Nick Clash", "%C24!!%O$t%C18$1%O is taken, trying %C18$2%O", {"Nick", "Next try"}},
    {"Notice", "%C18-$1-%O$t$2", {"From", "Text"}},
    {"Notice Send", "%C30->$1<-%O$t$2", {"To", "Text"}},
    {"Part", "%C24<--%O$t%C18$1%O %C30($2)%O left %C22$3%O", {"Nick", "Host", "Channel"}},
    {"Part with Reason", "%C24<--%O$t%C18$1%O %C30($2)%O left %C22$3%O %C30($4)%O", {"Nick", "Host", "Channel", "Reason"}},
    {"Private Action", "%C18*%O$t%B$1%B $2", {"Nick", "Action"}},
    {"Private Message", "%C18$1$t%O$2", {"Nick", "Text"}},
    {"Quit", "%C24<--%O$t%C18$1%O quit %C30($2)%O", {"Nick", "Reason", "Host"}},
    {"Raw Modes", "%C26--%O$t%C26$1%O set modes %B$2%B", {"Nick", "Modes"}},
    {"Server Error", "%C24!!%O$t$1", {"Text"}},
    {"Server Text", "%C29--%O$t$1", {"Text", "Server", "Numeric"}},
    {"Topic", "%C22--%O$ttopic of %C22$1%O: $2", {"Channel", "Topic"}},
    {"Topic Change", "%C22--%O$t%C18$1%O changed the topic: $2", {"Nick", "Topic", "Channel"}},
    {"Topic Creation", "%C30--%O$tset by %C18$2%O %C30$3%O", {"Channel", "By", "When"}},
    {"User Away", "%C30--%O$t%C18$1%O is away: %C30$2", {"Nick", "Reason"}},
    {"WhoIs", "%C26--%O$t%C18$1%O $2", {"Nick", "Text"}},
    {"You Joined", "%C23-->%O$tyou joined %C22$2%O", {"Nick", "Channel", "Host"}},
    {"You Kicked", "%C24<--%O$t%C26$4%O kicked you from %C22$3%O %C30($5)%O", {"You", "Nick", "Channel", "Kicker"}},
    {"You Parted", "%C24<--%O$tyou left %C22$3%O", {"You", "Host", "Channel"}},
    {"Your Action", "%C20*%O$t%C20%B$1%B%O $2", {"Nick", "Action", "Mode char"}},
    {"Your Message", "%C30$3%O%C20$1%O$t$2", {"Nick", "Text", "Mode char"}},
    {"Your Nick Changing", "%C30--%O$tyou are now %C20$2%O", {"Old nick", "New nick"}},
    {"Message Send", "%C30>%C18$1%C30<%O$t$2", {"To", "Text"}},
    {"Notify Online", "%C23--%O$tyour friend %C18$1%O is online on %C29$2%O", {"Nick", "Network"}},
    {"Notify Offline", "%C30--%O$tyour friend %C18$1%O went offline on %C29$2%O", {"Nick", "Network"}},
}};
}  // namespace detail

[[nodiscard]] constexpr std::string_view event_name(Ev e) noexcept {
    return detail::event_defs[static_cast<std::size_t>(e)].name;
}

/// The colour a nick is drawn in, the same in the chat and the user list:
/// a hash of its bytes into the palette's readable colours (no black,
/// white, greys or near-identical yellows).
[[nodiscard]] constexpr int nick_color(std::string_view nick) noexcept {
    constexpr int slots[] = {19, 20, 22, 24, 25, 26, 27, 28, 29};
    unsigned sum = 0;
    for (const unsigned char ch : nick) sum += ch;
    return slots[sum % std::size(slots)];
}

/// `nick` wrapped in its colour (a bare ^C after it ends the colour only).
[[nodiscard]] inline std::string colored_nick(std::string_view nick) {
    const int c = nick_color(nick);
    std::string s{'\x03'};
    s += static_cast<char>('0' + c / 10);
    s += static_cast<char>('0' + c % 10);
    s += nick;
    s += '\x03';
    return s;
}

/// The shipped formats, in Ev order.
[[nodiscard]] inline std::vector<EventFormat> default_text_events() {
    std::vector<EventFormat> out;
    out.reserve(event_count);
    for (const auto& d : detail::event_defs) {
        EventFormat f{std::string{d.name}, std::string{d.format}, {}};
        for (const auto a : d.args)
            if (!a.empty()) f.args.emplace_back(a);
        out.push_back(std::move(f));
    }
    return out;
}

/// Expand a format with its arguments into a chat line ("left\tright" with
/// mIRC codes). %Cnn passes its digits through: they follow the \x03.
[[nodiscard]] inline std::string format_event(std::string_view fmt, const std::vector<std::string>& args) {
    std::string out;
    out.reserve(fmt.size() + 32);
    for (std::size_t i = 0; i < fmt.size(); ++i) {
        const char c = fmt[i];
        if (c == '%' && i + 1 < fmt.size()) {
            switch (fmt[++i]) {
                case 'C': out += '\x03'; break;
                case 'B': out += '\x02'; break;
                case 'O': out += '\x0f'; break;
                case 'U': out += '\x1f'; break;
                case 'I': out += '\x1d'; break;
                case 'H': out += '\x08'; break;
                case 'R': out += '\x16'; break;
                case '%': out += '%'; break;
                default:  out += '%'; out += fmt[i]; break;
            }
        } else if (c == '$' && i + 1 < fmt.size() && fmt[i + 1] == 't') {
            out += '\t';
            ++i;
        } else if (c == '$' && i + 1 < fmt.size() && fmt[i + 1] >= '1' && fmt[i + 1] <= '9') {
            const auto n = static_cast<std::size_t>(fmt[++i] - '1');
            if (n < args.size()) out += args[n];
        } else {
            out += c;
        }
    }
    return out;
}

/// Made-up arguments for previewing a format in the editor.
[[nodiscard]] inline std::vector<std::string> sample_args(const EventFormat& e) {
    std::vector<std::string> a;
    for (std::size_t i = 0; i < e.args.size(); ++i) {
        const std::string_view h = e.args[i];
        if (h.contains("ick") || h == "From" || h == "To" || h == "By" || h == "Kicker" || h == "Receiver" || h == "You")
            a.emplace_back(i == 0 ? "alice" : "bob");
        else if (h == "Channel") a.emplace_back("#nexchat");
        else if (h == "Mode char") a.emplace_back("@");
        else if (h == "Host") a.emplace_back("~alice@user/alice");
        else if (h == "Server") a.emplace_back("irc.example.net");
        else if (h == "When") a.emplace_back("Tue 14 Oct 10:02");
        else a.emplace_back(i == 1 ? "hello there" : std::string{h});
    }
    return a;
}

}  // namespace nx::kit::core
