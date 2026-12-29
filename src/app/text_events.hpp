// SPDX-License-Identifier: MIT
#pragma once
// Text events: how each thing that happens is written in a tab. The names, and
// what $1, $2… are in each, are HexChat's: pevents.conf and scripts have them.
// The lines are ours, until the person writes their own.

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nx::app {

struct TextEvent {
    std::string_view name;
    int              args;                      ///< $1 to this one
    std::string_view line;                      ///< $t: what's before it goes in the left column
};

inline constexpr TextEvent text_events[] = {
    {"Add Notify", 3, "%C23*%O$t%C18$1%O is on your friends list"},
    {"Ban List", 4, "%C24*%O$t%C22$1%O: %C18$2%O, by %C18$3%O on $4"},
    {"Banned", 1, "%C20*%O$tYou can't join %C22$1%O: you're banned there"},
    {"Capability Acknowledgement", 2, "%C29*%O$t%C22$1%O turned on: $2"},
    {"Capability Deleted", 2, "%C29*%O$t%C22$1%O turned off: $2"},
    {"Capability List", 2, "%C29*%O$t%C22$1%O offers: $2"},
    {"Capability Request", 1, "%C29*%O$tAsking for: $1"},
    {"Change Nick", 2, "%C24*%O$t%C18$1%O is now known as %C18$2%O"},
    {"Channel Action", 4, "%C18*%O$t%B$1%B $2"},
    {"Channel Action Hilight", 4, "%C19%B*%B%O$t%C19%B$1%B%O $2"},
    {"Channel Ban", 2, "%C24*%O$t%C18$1%O bans %C20$2%O"},
    {"Channel Creation", 2, "%C22*%O$t%C22$1%O was created on $2"},
    {"Channel DeHalfOp", 2, "%C24*%O$t%C18$1%O removes half-operator status from %C18$2%O"},
    {"Channel DeOp", 2, "%C24*%O$t%C18$1%O removes operator status from %C18$2%O"},
    {"Channel DeVoice", 2, "%C24*%O$t%C18$1%O removes voice from %C18$2%O"},
    {"Channel Exempt", 2, "%C24*%O$t%C18$1%O lets %C18$2%O in despite bans"},
    {"Channel Half-Operator", 2, "%C24*%O$t%C18$1%O gives half-operator status to %C18$2%O"},
    {"Channel INVITE", 2, "%C24*%O$t%C18$1%O lets %C18$2%O in without an invitation"},
    {"Channel List", 0, "%C22Channel$tUsers  Topic"},
    {"Channel Message", 4, "$1$t$2"},
    {"Channel Mode Generic", 4, "%C24*%O$t%C18$1%O sets mode %C22$2$3%O on %C22$4%O"},
    {"Channel Modes", 2, "%C22*%O$t%C22$1%O has modes $2"},
    {"Channel Msg Hilight", 4, "%C19%B$1%B%O$t%C19$2"},
    {"Channel Notice", 3, "%C28-%C18$1%C28/%C22$2%C28-%O$t$3"},
    {"Channel Operator", 2, "%C24*%O$t%C18$1%O gives operator status to %C18$2%O"},
    {"Channel Quiet", 2, "%C24*%O$t%C18$1%O silences %C20$2%O"},
    {"Channel Remove Exempt", 2, "%C24*%O$t%C18$1%O removes the ban exemption of %C18$2%O"},
    {"Channel Remove Invite", 2, "%C24*%O$t%C18$1%O removes the standing invitation of %C18$2%O"},
    {"Channel Remove Keyword", 1, "%C24*%O$t%C18$1%O removes the channel's key"},
    {"Channel Remove Limit", 1, "%C24*%O$t%C18$1%O removes the user limit"},
    {"Channel Set Key", 2, "%C24*%O$t%C18$1%O sets the channel's key to %C22$2%O"},
    {"Channel Set Limit", 2, "%C24*%O$t%C18$1%O sets the user limit to %C22$2%O"},
    {"Channel UnBan", 2, "%C24*%O$t%C18$1%O unbans %C18$2%O"},
    {"Channel UnQuiet", 2, "%C24*%O$t%C18$1%O lets %C18$2%O speak again"},
    {"Channel Url", 2, "%C22*%O$t%C22$1%O is at $2"},
    {"Channel Voice", 2, "%C24*%O$t%C18$1%O gives voice to %C18$2%O"},
    {"Connected", 0, "%C23*%O$tConnected. Logging in\xe2\x80\xa6"},
    {"Connecting", 3, "%C23*%O$tConnecting to %C29$1%O ($2) port $3\xe2\x80\xa6"},
    {"Connection Failed", 1, "%C20*%O$tCouldn't connect: $1"},
    {"CTCP Generic", 2, "%C24*%O$t%C18$2%O sent a CTCP $1"},
    {"CTCP Generic to Channel", 3, "%C24*%O$t%C18$2%O sent a CTCP $1 to %C22$3%O"},
    {"CTCP Send", 2, "%C24>%C18$1%C24<%O$tCTCP $2"},
    {"CTCP Sound", 2, "%C24*%O$t%C18$2%O plays $1"},
    {"CTCP Sound to Channel", 3, "%C24*%O$t%C18$2%O plays $1 in %C22$3%O"},
    {"DCC CHAT Abort", 1, "%C24*%O$tThe direct chat with %C18$1%O was cancelled"},
    {"DCC CHAT Connect", 2, "%C24*%O$tDirect chat with %C18$1%O is open [$2]"},
    {"DCC CHAT Failed", 4, "%C20*%O$tDirect chat with %C18$1%O failed [$2:$3]: $4"},
    {"DCC CHAT Offer", 1, "%C24*%O$t%C18$1%O offers a direct chat"},
    {"DCC CHAT Offering", 1, "%C24*%O$tOffering a direct chat to %C18$1%O"},
    {"DCC CHAT Reoffer", 1, "%C24*%O$tA direct chat is already offered to %C18$1%O"},
    {"DCC Conection Failed", 3, "%C20*%O$tDCC $1 with %C18$2%O failed: $3"},
    {"DCC Generic Offer", 2, "%C24*%O$t%C18$2%O sent \"$1\""},
    {"DCC Header", 0, "%C16Type  To/From  Status  Size  Pos  File"},
    {"DCC Malformed", 2, "%C20*%O$t%C18$1%O sent a DCC request that makes no sense: $2"},
    {"DCC Offer", 3, "%C24*%O$tOffering %C22$1%O to %C18$2%O"},
    {"DCC Offer Not Valid", 0, "%C24*%O$tThat offer isn't there any more"},
    {"DCC RECV Abort", 2, "%C24*%O$tReceiving %C22$2%O from %C18$1%O was cancelled"},
    {"DCC RECV Complete", 4, "%C24*%O$tReceived %C22$1%O from %C18$3%O ($4 bytes a second)"},
    {"DCC RECV Connect", 3, "%C24*%O$tReceiving %C22$3%O from %C18$1%O [$2]"},
    {"DCC RECV Failed", 4, "%C20*%O$tReceiving %C22$1%O from %C18$3%O failed: $4"},
    {"DCC RECV File Open Error", 2, "%C20*%O$tCan't write %C22$1%O: $2"},
    {"DCC Rename", 2, "%C24*%O$t%C22$1%O is there already: saved as %C22$2%O"},
    {"DCC RESUME Request", 3, "%C24*%O$t%C18$1%O asks to go on with %C22$2%O from $3"},
    {"DCC SEND Abort", 2, "%C24*%O$tSending %C22$2%O to %C18$1%O was cancelled"},
    {"DCC SEND Complete", 3, "%C24*%O$tSent %C22$1%O to %C18$2%O ($3 bytes a second)"},
    {"DCC SEND Connect", 3, "%C24*%O$tSending %C22$3%O to %C18$1%O [$2]"},
    {"DCC SEND Failed", 3, "%C20*%O$tSending %C22$1%O to %C18$2%O failed: $3"},
    {"DCC SEND Offer", 4, "%C24*%O$t%C18$1%O offers %C22$2%O ($3 bytes)"},
    {"DCC Stall", 3, "%C20*%O$tDCC $1 %C22$2%O with %C18$3%O stalled: cancelled"},
    {"DCC Timeout", 3, "%C20*%O$tDCC $1 %C22$2%O with %C18$3%O got no answer: cancelled"},
    {"Delete Notify", 1, "%C24*%O$t%C18$1%O is off your friends list"},
    {"Disconnected", 1, "%C20*%O$tDisconnected: $1"},
    {"Fail", 2, "%C20*%O$t$2 ($1)"},
    {"Fail Command", 3, "%C20*%O$t$1: $3 ($2)"},
    {"Found IP", 1, "%C24*%O$tYour address is $1"},
    {"Generic Message", 2, "$1$t$2"},
    {"Ignore Add", 1, "%C24*%O$tIgnoring %C18$1%O"},
    {"Ignore Changed", 1, "%C24*%O$tWhat's ignored from %C18$1%O changed"},
    {"Ignore Footer", 0, ""},
    {"Ignore Header", 0, "%C24*%O$tYour ignore list:"},
    {"Ignore Remove", 1, "%C24*%O$tNo longer ignoring %C18$1%O"},
    {"Ignorelist Empty", 0, "%C24*%O$tYour ignore list is empty"},
    {"Invite", 1, "%C20*%O$tYou can't join %C22$1%O: it's by invitation only"},
    {"Invited", 3, "%C24*%O$t%C18$2%O invites you to %C22$1%O"},
    {"Invited Other", 4, "%C24*%O$t%C18$2%O invites %C18$3%O to %C22$1%O"},
    {"Join", 4, "%C23*%O$t%C18$1%O ($3) has joined"},
    {"Keyword", 1, "%C20*%O$tYou can't join %C22$1%O: it needs a key"},
    {"Kick", 4, "%C21*%O$t%C18$1%O has kicked %C18$2%O from %C22$3%O ($4)"},
    {"Killed", 2, "%C20*%O$t%C18$1%O threw you off the server ($2)"},
    {"Message Send", 2, "%C24>%C18$1%C24<%O$t$2"},
    {"Motd", 3, "%C29*%O$t$1"},
    {"MOTD Skipped", 0, "%C29*%O$tThe message of the day was skipped"},
    {"Nick Clash", 2, "%C24*%O$t%C18$1%O is taken, trying %C18$2%O\xe2\x80\xa6"},
    {"Nick Erroneous", 2, "%C24*%O$t%C18$1%O isn't allowed as a nick, trying %C18$2%O\xe2\x80\xa6"},
    {"Nick Failed", 0, "%C20*%O$tYour nick is taken. Choose another with /nick"},
    {"No DCC", 0, "%C24*%O$tThere's no such transfer"},
    {"No Running Process", 0, "%C24*%O$tNothing is running"},
    {"Note", 2, "%C24*%O$t$2 ($1)"},
    {"Note Command", 3, "%C24*%O$t$1: $3 ($2)"},
    {"Notice", 2, "%C28-%C18$1%C28-%O$t$2"},
    {"Notice Send", 2, "%C28>%C18$1%C28<%O$t$2"},
    {"Notify Away", 2, "%C24*%O$t%C18$1%O is away ($2)"},
    {"Notify Back", 1, "%C24*%O$t%C18$1%O is back"},
    {"Notify Empty", 0, "%C24*%O$tYour friends list is empty"},
    {"Notify Header", 0, "%C24*%O$tYour friends list:"},
    {"Notify Number", 1, "%C24*%O$t$1 on your friends list"},
    {"Notify Offline", 3, "%C24*%O$t%C18$1%O went offline ($3)"},
    {"Notify Online", 3, "%C23*%O$t%C18$1%O is online ($3)"},
    {"Part", 3, "%C24*%O$t%C18$1%O ($2) has left"},
    {"Part with Reason", 4, "%C24*%O$t%C18$1%O ($2) has left ($4)"},
    {"Ping Reply", 2, "%C24*%O$t%C18$1%O answered in $2 seconds"},
    {"Ping Timeout", 1, "%C20*%O$tNothing from the server for $1 seconds: disconnecting"},
    {"Private Action", 3, "%C18*%C18$1%O*$t%B$1%B $2"},
    {"Private Action to Dialog", 3, "%C18*%O$t%B$1%B $2"},
    {"Private Message", 3, "%C28*%C18$1%C28*%O$t$2"},
    {"Private Message to Dialog", 3, "$1$t$2"},
    {"Process Already Running", 0, "%C24*%O$tSomething is running already"},
    {"Quit", 3, "%C24*%O$t%C18$1%O has quit ($2)"},
    {"Raw Modes", 2, "%C24*%O$t%C18$1%O sets mode %C22$2%O"},
    {"Receive Wallops", 2, "%C28-%C18$1%C28/Wallops-%O$t$2"},
    {"Resolving User", 2, "%C24*%O$tLooking up %C18$1%O ($2)\xe2\x80\xa6"},
    {"SASL Authenticating", 2, "%C23*%O$tLogging in as %C18$1%O ($2)"},
    {"SASL Response", 4, "%C29*%O$t$4"},
    {"Server Connected", 0, "%C29*%O$tConnected"},
    {"Server Error", 1, "%C20*%O$t$1"},
    {"Server Lookup", 1, "%C29*%O$tLooking up %C29$1%O\xe2\x80\xa6"},
    {"Server Notice", 2, "%C29*%O$t$1"},
    {"Server Text", 3, "%C29*%O$t$1"},
    {"SSL Message", 2, "%C29*%O$t$1"},
    {"Stop Connection", 1, "%C24*%O$tStopped connecting"},
    {"Topic", 2, "%C29*%O$tTopic for %C22$1%O is: $2"},
    {"Started Typing", 1, "%C24*%O$t%C18$1%O is typing\xe2\x80\xa6"},
    {"Stopped Typing", 1, "%C24*%O$t%C18$1%O stopped typing"},
    {"Topic Change", 3, "%C22*%O$t%C18$1%O has changed the topic to: $2"},
    {"Topic Creation", 3, "%C29*%O$tTopic for %C22$1%O set by %C18$2%O ($3)"},
    {"Unknown Host", 0, "%C20*%O$tThere's no such host. Is its name right?"},
    {"User Limit", 1, "%C20*%O$tYou can't join %C22$1%O: it's full"},
    {"Users On Channel", 2, "%C22*%O$tIn %C22$1%O: $2"},
    {"Warn", 2, "%C24*%O$t$2 ($1)"},
    {"Warn Command", 3, "%C24*%O$t$1: $3 ($2)"},
    {"WhoIs Authenticated", 3, "%C23*%O$t[%C18$1%O] $2 %C18$3%O"},
    {"WhoIs Away Line", 2, "%C23*%O$t[%C18$1%O] is away ($2)"},
    {"WhoIs Channel/Oper Line", 2, "%C23*%O$t[%C18$1%O] $2"},
    {"WhoIs End", 1, "%C23*%O$t[%C18$1%O] End of WHOIS"},
    {"WhoIs Identified", 2, "%C23*%O$t[%C18$1%O] $2"},
    {"WhoIs Idle Line", 2, "%C23*%O$t[%C18$1%O] idle for %C23$2%O"},
    {"WhoIs Idle Line with Signon", 3, "%C23*%O$t[%C18$1%O] idle for %C23$2%O, online since %C23$3%O"},
    {"WhoIs Name Line", 4, "%C23*%O$t[%C18$1%O] ($2@$3): $4"},
    {"WhoIs Real Host", 4, "%C23*%O$t[%C18$1%O] really $2 [$3] $4"},
    {"WhoIs Server Line", 2, "%C23*%O$t[%C18$1%O] $2"},
    {"WhoIs Special", 3, "%C23*%O$t[%C18$1%O] $2"},
    {"You Join", 4, "%C19*%O$tYou're now in %C22$2%O"},
    {"You Kicked", 4, "%C20*%O$tYou were kicked from %C22$2%O by %C18$3%O ($4)"},
    {"You Part", 3, "%C24*%O$tYou left %C22$3%O"},
    {"You Part with Reason", 4, "%C24*%O$tYou left %C22$3%O ($4)"},
    {"Your Action", 4, "%C18*%O$t%B$1%B $2"},
    {"Your Invitation", 3, "%C24*%O$tYou invited %C18$1%O to %C22$2%O"},
    {"Your Message", 4, "%C18$1%O$t$2"},
    {"Your Nick Changing", 2, "%C24*%O$tYou're now known as %C18$2%O"},
};

/// Its place in the table, while compiling: a name that isn't there is an error.
consteval int event(std::string_view name) {
    for (int i = 0; i < static_cast<int>(std::size(text_events)); ++i)
        if (text_events[i].name == name) return i;
    throw "there is no text event of that name";
}

class TextEvents {
public:
    TextEvents();
    /// pevents.conf: `event_name=Join`, then `event_text=…`.
    void load(std::string_view conf);

    /// What's shown: colour codes in it, a tab after the left column.
    [[nodiscard]] std::string text(int event, std::span<const std::string> args) const;

    /// To edit them: the line as it's written, with %-letters.
    [[nodiscard]] const std::string& line(int event) const { return written_[static_cast<std::size_t>(event)]; }
    /// False, and nothing changes, if it uses a $n or a %-letter there isn't.
    [[nodiscard]] bool set(int event, std::string_view line);
    [[nodiscard]] std::string conf() const;     ///< pevents.conf, with those that aren't ours

private:
    std::vector<std::string> written_, lines_;  ///< lines_ has codes for the %-letters
};

/// %C04, %B, %O… as the codes they stand for.
[[nodiscard]] std::string with_codes(std::string_view line);

}  // namespace nx::app
