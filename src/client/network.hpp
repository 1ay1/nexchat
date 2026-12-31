// SPDX-License-Identifier: MIT
#pragma once
// nx::client::Network — one network, connected or not: its channels, its
// people, and what's said there.
//
// It has no socket, no clock and no window. The server's lines and what the
// person does go in; lines to send and events to show come out:
//
//   Network net{settings, rules};
//   run(net.opened(connection, now));
//   run(net.line(":alice!a@host PRIVMSG #nexchat :hi", now));
//   run(net.input(buffer, "/me waves", now));
//   run(net.tick(now));                      // every second or so
//   run(net.closed(now));                    // channels stay, to be joined again
//
// The code is in network.cpp (connection, batches, sending), people.cpp (who
// is where), messages.cpp, numerics.cpp and commands.cpp.

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "../irc/isupport.hpp"
#include "../irc/login.hpp"
#include "../net/queue.hpp"
#include "bouncer.hpp"
#include "state.hpp"
#include "text.hpp"

namespace nx::client {

struct Channel {
    std::string name, key;
    bool operator==(const Channel&) const = default;
};

struct Settings {
    irc::LoginConfig         login;          ///< caps, tls, tls_verified and nonce are filled in here
    std::vector<Channel>     channels;       ///< to join
    std::vector<std::string> commands;       ///< to run once connected, before joining
    std::string              identify;       ///< the line that logs us in, where there's no SASL
    std::string              q_account, q_password;   ///< log in to QuakeNet's Q with CHALLENGEAUTH
    static constexpr std::string_view q_service = "Q@CServe.quakenet.org";
    std::chrono::seconds     join_delay{5};  ///< give that this long before joining

    std::string addressee_suffix = ",";      ///< "alice, yes": a reply where the server has none
    std::string part_message, quit_message, away_message;
    std::string version = "nexchat";         ///< the answer to CTCP VERSION; "" for none
    int  history = 100;                      ///< missed lines to ask for; 0: none
    bool history_events = true;              ///< joins and the like in it, too
    bool answers_here = true;                ///< a command's answer goes where it was typed
    bool notices_here = true;                ///< a private notice goes to the tab in front, not the server's
    bool multiline = false;
    bool typing = false;                     ///< tell others when we're typing
    bool rejoin_kicked = false;
    bool stay_online = false;                ///< have the network keep us online, if it can (draft/persistence)
    int  ban_type = 1;                       ///< /ban nick: 0-3, see commands.cpp
    bool metadata = true;                    ///< display names, statuses and the like people set
    std::string display_name, avatar;        ///< ours, where the server keeps them; "" for none
    std::chrono::seconds dead_after{120};    ///< hang up on a server that says nothing for this long
};

/// What the socket knows about a new connection.
struct Connection {
    bool        tls = false, verified = false;
    std::string nonce;                       ///< random, for SCRAM
    bool        local = false;               ///< to this computer: nobody's in between
};

struct Outgoing {
    net::Lane   lane;
    std::string line;
    bool        focused = false;
};

struct HangUp {
    std::string last;                        ///< send this first
    std::string why;                         ///< "" when we were asked to
};

/// Something typed that isn't for a network ("/set gui_theme frost").
struct Unhandled {
    std::string name, args;
};

struct Step {
    std::vector<Outgoing>    send;
    std::vector<Event>       events;
    std::optional<HangUp>    hang_up;
    std::vector<Unhandled>   unhandled;
    bool                     forget_queue = false;   ///< /flushq
};

class Network {
public:
    Network(Settings settings, std::shared_ptr<const Rules> rules);

    // the connection
    [[nodiscard]] Step opened(Connection c, Time now);
    [[nodiscard]] Step line(std::string_view raw, Time now);
    [[nodiscard]] Step closed(Time now);
    [[nodiscard]] Step tick(Time now);
    /// The connection may be dead: ask, and don't wait long for the answer.
    [[nodiscard]] Step probe(Time now);
    /// Not away any more, also when the server can't be told: the next one isn't told we are.
    [[nodiscard]] Step back(Time now);

    // the person
    /// Text, or a /command.
    [[nodiscard]] Step input(BufferId where, std::string_view typed, Time now);
    /// Just the command, without its slash.
    [[nodiscard]] Step command(BufferId where, std::string_view typed, Time now);
    [[nodiscard]] Step reply(BufferId where, std::string_view msgid, std::string_view text, Time now);
    [[nodiscard]] Step react(BufferId where, std::string_view msgid, std::string_view emoji, bool add, Time now);
    /// It's being read; nothing when the window isn't in front.
    [[nodiscard]] Step focus(std::optional<BufferId> where, Time now);
    /// The input box of `where` has text in it now, or none.
    [[nodiscard]] Step typing(BufferId where, bool text, Time now);
    /// Scrolled to the top: what was before `oldest`? Sends nothing if it can't be asked.
    [[nodiscard]] Step older(BufferId where, Time oldest, Time now);
    [[nodiscard]] Step close(BufferId where, Time now);
    /// A CTCP request nobody typed: "DCC SEND …".
    [[nodiscard]] Step request(std::string_view nick, std::string_view words, Time now);
    /// Something said in a DCC chat, in its tab =nick; text "": only open that.
    [[nodiscard]] Step direct(std::string_view nick, std::string_view text, bool own, bool to_front, Time now);

    void rules(std::shared_ptr<const Rules> r) { rules_ = std::move(r); }
    void settings(Settings s) { settings_ = std::move(s); }
    /// Join it, too, when it's time to: "#channel key".
    void want(std::string_view channel);
    /// When we last saw this network, to ask for private messages since.
    void last_seen(Time t) { last_seen_ = t; }
    /// When we last heard from it, and last_seen() when it's offline.
    /// While what was missed is still coming, no later than what we have of it.
    [[nodiscard]] Time last_seen() const noexcept;
    /// What was missed there is on its way: older lines can't be asked for yet,
    /// their answer would look the same.
    [[nodiscard]] bool catching_up(BufferId where) const;
    /// The newest line we have of a channel or a private chat from before, by
    /// what the server calls the network ("" if it doesn't say) and its name:
    /// what came after it is asked for.
    void newest_line(std::function<Time(std::string_view, std::string_view)> f) { newest_line_ = std::move(f); }

    // how things are
    [[nodiscard]] bool online() const noexcept { return login_ && login_->registered(); }
    [[nodiscard]] bool away() const noexcept { return away_; }
    [[nodiscard]] const std::string& away_why() const noexcept { return away_why_; }
    /// As it calls itself: "tungsten.libera.chat".
    [[nodiscard]] const std::string& server_name() const noexcept { return server_name_; }
    [[nodiscard]] const std::string& nick() const noexcept { return nick_; }
    [[nodiscard]] const std::string& account() const noexcept { return account_; }
    [[nodiscard]] const irc::ISupport& support() const noexcept { return support_; }
    [[nodiscard]] const Bouncer& bouncer() const noexcept { return bouncer_; }
    [[nodiscard]] bool has(std::string_view cap) const { return login_ && login_->has(cap); }
    [[nodiscard]] const std::map<BufferId, Buffer>& buffers() const noexcept { return buffers_; }
    [[nodiscard]] const Buffer* buffer(BufferId id) const;
    [[nodiscard]] const Buffer* buffer(std::string_view name) const;
    [[nodiscard]] const Person* person(std::string_view nick) const;
    /// What someone or a channel says about itself under `what`
    /// ("display-name", "avatar", "pronouns", "status", "homepage"), or "".
    [[nodiscard]] std::string_view about(std::string_view name, std::string_view what) const;
    /// '@', '+', or 0: the highest there.
    [[nodiscard]] char prefix(const Buffer& channel, std::string_view nick) const;

private:
    friend struct Commands;
    using Message = irc::Message;

    struct Batch {
        std::string type, parent;
        std::vector<std::string> params;
        std::optional<BufferId>  answer_to;        ///< a command's answer
        std::string              label;
        std::string              opening, first;   ///< multiline: the lines it began with
        std::string              text;
        std::map<BufferId, std::vector<std::string>> nicks;   ///< netsplit, netjoin
        BufferId                 where = BufferId::server;    ///< history: of this buffer
        int                      count = 0;
        int                      lines = 0, said = 0;         ///< history: all that came, and the new messages
        std::string              last_id;
        Time                     last{};
        bool                     end = false;                 ///< the server has no more
        Time                     had{};                       ///< sent unasked: we have it up to here
        std::vector<std::string> edge, skip;                  ///< what happened at `last`, and in the page before at its
    };
    /// What was missed in a buffer, being asked for a page at a time.
    struct CatchUp {
        int  page;                        ///< 0: ZNC sends it all at once
        Time from;                        ///< we have it up to here
        Time asked;
        int  lines = 0, said = 0;
        bool again = false;               ///< the page asked for begins with the end of the last
        std::vector<std::string> edge{};
    };
    /// About the line being handled.
    struct Context {
        Time                    when{};
        std::string             msgid, label;
        std::optional<BufferId> answer_to;
        Batch*                  split = nullptr;
        Batch*                  history = nullptr;
    };

    // network.cpp
    [[nodiscard]] Step done() { return std::exchange(step_, {}); }
    void begin(Time now);
    void emit(BufferId where, What what);
    void tell(BufferId where, std::string text) { emit(where, happened::Told{std::move(text)}); }
    [[nodiscard]] Context context_of(const Message& m);
    void handle(const Message& m, std::string_view raw);
    void dispatch(const Message& m);
    void replay(const Message& m);
    void on_batch(const Message& m, std::string_view raw);
    void end_batch(Batch b);
    void on_login(irc::LoginStep s);
    void run_command(BufferId where, std::string_view typed);   ///< commands.cpp
    void ready();
    void join_wanted();
    void hang_up(std::string last, std::string why);
    void watch_friends();
    [[nodiscard]] bool is_friend(std::string_view nick) const;

    // regain.cpp
    void regain_begin();
    void regain();                       ///< if it's free, and not too soon after the last try
    void regain_signal(bool free);
    void regain_stop();
    [[nodiscard]] bool regain_refused(const Message& m);
    [[nodiscard]] bool is_lost(std::string_view nick) const { return !lost_.nick.empty() && support_.same(nick, lost_.nick); }
    /// Watched for ourselves only: whether it's online is no news.
    [[nodiscard]] bool not_news(std::string_view nick) const { return (is_lost(nick) || is_me(nick)) && !is_friend(nick); }

    using Params = std::initializer_list<std::string_view>;
    /// false if the line can't be sent as it is; the person is told.
    bool send(net::Lane lane, std::string_view command, Params params, std::string_view tags = {},
              std::optional<BufferId> about = {});
    /// As send(), and its answer is shown in `where`.
    bool ask(BufferId where, std::string_view command, Params params);
    void ask_raw(BufferId where, std::string line);
    /// "nxj…" for a JOIN: what comes with one, nobody asked to see.
    [[nodiscard]] std::string new_label(BufferId where, bool join = false);
    /// '@' in "@#chan": for its operators only. 0: it isn't that.
    [[nodiscard]] char only_for(std::string_view target) const;
    [[nodiscard]] bool can_tag(std::string_view client_tag) const;
    [[nodiscard]] bool focused(BufferId where) const noexcept { return focus_ == where; }

    // people.cpp
    [[nodiscard]] std::string key(std::string_view name) const { return irc::fold(name, support_.casemapping()); }
    [[nodiscard]] bool is_me(std::string_view nick) const { return support_.same(nick, nick_); }
    [[nodiscard]] Buffer* find(std::string_view name);
    Buffer& open(std::string_view name, bool to_front);
    void remove(BufferId id);
    void rename(Buffer& b, std::string_view name);
    void forget_name(const Buffer& b);
    void refold(irc::CaseMapping from);
    Person& enter(Buffer& channel, std::string_view nick, std::string_view modes);
    void leave(Buffer& channel, std::string_view nick);
    void leave_all(Buffer& channel);
    [[nodiscard]] Person* find_person(std::string_view nick);
    void update_person(const irc::Source& who);
    [[nodiscard]] std::vector<BufferId> shared_with(std::string_view nick) const;
    void on_join(const Message& m);
    void on_part(const Message& m);
    void on_quit(const Message& m);
    void on_kick(const Message& m);
    void on_nick(const Message& m);
    void on_mode(const Message& m);
    void on_topic(const Message& m);
    void on_invite(const Message& m);
    void on_away(const Message& m);
    void on_account(const Message& m);
    void on_chghost(const Message& m);
    void on_setname(const Message& m);
    void on_rename(const Message& m);
    void on_names(const Message& m);
    void on_who(const Message& m);
    void fetch_history(Buffer& b) { fetch_history(b, b.newest); }
    void fetch_history(Buffer& b, Time since);
    [[nodiscard]] bool next_page(const Batch& b);   ///< asked for, when there may be one
    [[nodiscard]] bool has_history() const { return has("draft/chathistory") || has("chathistory"); }
    /// ZNC's playback module: it sends what we ask for, instead of all it has.
    [[nodiscard]] bool has_playback() const { return has("znc.in/playback") && !has_history(); }
    void ask_playback(std::string_view name, Time since);
    /// Something was asked of it that no PING came after yet.
    [[nodiscard]] bool playback_open() const;
    void playback_ended(Time asked_before);
    [[nodiscard]] Time kept(std::string_view name) const;   ///< the newest line in its scrollback
    /// Not given up on: some servers never answer.
    [[nodiscard]] bool still(Time asked) const noexcept { return last_heard_ - asked < std::chrono::minutes{5}; }

    // messages.cpp
    void on_message(const Message& m) { said(m, std::string{m.param(1)}); }
    void said(const Message& m, std::string text);
    void ctcp(const Message& m, BufferId where, std::string_view text);
    void on_tagmsg(const Message& m);
    void on_redact(const Message& m);
    void on_markread(const Message& m);
    void on_chathistory(const Message& m);
    void on_register(const Message& m);
    void on_standard_reply(const Message& m);
    void on_pong(const Message& m);
    [[nodiscard]] Buffer* place_of(const Message& m, std::string_view target, bool open_query);
    void remember(Buffer& b, Recent r);
    /// Its buffer, if we were waiting for it.
    Buffer* arrived(std::string_view target, std::string_view text);
    /// Where to show what we say to `target` from `where`.
    [[nodiscard]] Buffer& shown_in(BufferId where, std::string_view target);
    void sent(BufferId where, std::string_view target, std::string label, happened::Said what);
    void say(BufferId where, std::string_view target, std::string_view text, happened::Said::Kind kind,
             std::string_view reply_to = {});
    void say_multiline(BufferId where, std::string_view target, std::string_view text,
                       std::string_view reply_to);
    [[nodiscard]] std::size_t room_for(std::string_view command, std::string_view target) const;
    void send_react(BufferId where, std::string_view msgid, std::string_view emoji, bool add);
    void mark_read();

    // metadata.cpp
    void metadata_begin();
    void metadata_tick();
    void metadata_joined(std::string_view nick);
    void metadata_unknown();
    [[nodiscard]] bool metadata_refused(const Message& m);
    [[nodiscard]] std::optional<BufferId> metadata_asker(std::string_view target);
    void ask_metadata(BufferId where, std::string_view target, std::string_view verb, std::string_view what = {},
                      std::string_view value = {});
    void learn(std::string_view target, std::string_view what, std::string_view value);
    void forget_person(ByName<Person>::iterator it) { about_.erase(it->first); people_.erase(it); }
    void on_metadata(const Message& m);
    void on_metadata_numeric(const Message& m);

    // numerics.cpp
    void on_numeric(const Message& m);
    void server_says(const Message& m, bool error, std::optional<BufferId> where = {});

    // bouncer.cpp
    void bouncer_is(Bouncer::Kind kind);
    void bouncer_caps();
    void bouncer_begin();
    void bouncer_refresh();
    void bouncer_listed();
    void on_bouncer(const Message& m);
    void on_persistence(const Message& m);
    [[nodiscard]] bool bouncer_refused(const Message& m);
    [[nodiscard]] bool znc_answered(const Message& m);
    [[nodiscard]] bool playback_listed(const Message& m);
    void found(const Message& m);
    void search_ended();
    void search_batch_ended();
    void tell_bouncer(BufferId where);
    void bouncer_add(BufferId where, std::string_view name, const BouncerAddress& a);
    void bouncer_drop(BufferId where, std::string_view name);
    void bouncer_search(BufferId where, std::string_view args);
    [[nodiscard]] bool bouncer_command(BufferId where, std::string_view args);

    static constexpr std::size_t most_recent = 500;      ///< in Buffer::recent

    Settings                     settings_;
    std::shared_ptr<const Rules> rules_;
    std::optional<irc::Login>    login_;
    irc::ISupport                support_;
    Bouncer                      bouncer_;
    std::string                  nick_, account_, server_name_;
    bool                         away_ = false;
    std::string                  away_why_;

    std::map<BufferId, Buffer> buffers_;
    ByName<BufferId>           by_name_;     ///< folded
    ByName<Person>             people_;      ///< folded
    std::uint32_t              next_id_ = 1;
    std::optional<BufferId>    focus_;
    BufferId                   front_ = BufferId::server;   ///< the last one that had it

    Step                       step_;
    Context                    ctx_;
    Time                       now_{};
    ByName<Batch>              batches_;
    ByName<BufferId>           labels_;      ///< asked, not answered yet
    std::uint64_t              label_count_ = 0;

    ByName<ByName<std::string>> about_;      ///< folded nick or channel -> "display-name" -> it
    std::deque<std::pair<std::string, BufferId>> metadata_asked_;   ///< about whom, and where: answers without a label
    ByName<Time>               metadata_later_;      ///< ask again then
    bool                       metadata_begun_ = false, metadata_off_ = false;

    /// The nick we wanted, while someone else has it.
    struct Lost {
        std::string nick;
        bool        free = false, asked = false, monitored = false;
        int         tries = 0;
        Time        next{};                          ///< not before then
    } lost_;
    int                        isons_ = 0;           ///< lines of the last ISON without an answer yet
    std::set<std::string, std::less<>> here_;        ///< in the answers that came
    std::vector<std::string>   watched_;             ///< the friends the server was last asked about
    bool                       ready_ = false;       ///< the greeting is over
    std::optional<Time>        join_at_;             ///< waiting for NickServ until then
    std::set<std::string, std::less<>> quiet_who_;   ///< WHOs of our own
    std::set<std::string, std::less<>> leaving_;     ///< closed, their PART on its way
    std::set<std::string, std::less<>> joins_typed_; ///< these come to the front
    ByName<std::string>        keys_typed_;          ///< of channels we aren't in yet
    ByName<Time>               newest_then_;         ///< of the private chats, when we came: live lines may be faster than TARGETS
    std::set<std::string, std::less<>> online_;      ///< friends
    std::string                new_password_;        ///< /register's, until it has an answer
    std::map<std::pair<BufferId, std::string>, Time> typists_;   ///< who types where, as last said
    std::deque<Time>           metadata_joins_;
    ByName<CatchUp>            catching_;
    ByName<Time>               latest_;              ///< whose latest lines were asked for, and when
    std::optional<Time>        targets_asked_;       ///< who wrote while we were away: not answered yet
    std::vector<Channel>       linked_;              ///< from links, until we join
    std::set<std::string, std::less<>> older_;       ///< history asked for by scrolling
    std::deque<Time>           ctcp_answers_;
    std::string                last_messaged_;       ///< /msg . text
    Time                       last_seen_{};
    Time                       opened_at_{};         ///< this connection
    std::function<Time(std::string_view, std::string_view)> newest_line_;
    Time                       last_heard_{}, last_ping_{}, last_tick_{}, last_ison_{};
    std::optional<Time>        answer_by_;           ///< probe()'s
    std::optional<BufferId>    typing_in_;
    Time                       typing_sent_{};
};

}  // namespace nx::client
