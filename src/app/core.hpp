// SPDX-License-Identifier: MIT
#pragma once
// nx::app::Core — nexchat without a UI, as a jaal program: every network, the
// preferences, the files. A UI is a jaal program too (mayag's in a window,
// maya's in a terminal) and has this one as its child:
//
//   struct ToCore   { app::Core::Msg msg; };
//   struct FromCore { app::Core::Out out; };
//   using C = jaal::child<app::Core, Ui, ToCore, FromCore>;
//
//   static Cmd init(Model& m)               { return Cmd::send(ToCore{app::Core::Open{dir}}); }
//   static Cmd update(Model& m, ToCore c)   { return C::update(m.core, std::move(c)); }
//   static Cmd update(Model& m, FromCore c) { …show it…; }
//   static Sub subscribe(const Model& m)    { return C::subscribe(m.core); }
//
// What the person does is a Msg, what there is to show a report, and the state
// is in the Model to read. Everything that takes time is jaal's: a connection
// is a stream, the clock is `every`, a file is read or written in a task.

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stop_token>
#include <string>
#include <variant>
#include <vector>

#include <jaal/jaal.hpp>

#include "../client/hub.hpp"
#include "../dcc/transfers.hpp"
#include "../keyring/keyring.hpp"
#include "../store/store.hpp"
#include "exec.hpp"
#include "logs.hpp"
#include "prefs.hpp"
#include "tab_options.hpp"

namespace nx::app {

struct Hooks;

struct Core {
    /// The last ones are only kept as text here: whoever they're for reads it.
    enum class File : std::uint8_t { prefs, networks, ignores, friends, sts, seen, commands, terminal, events, popups, keys, replaces,
                                     ctcp_replies, tab_buttons, url_handlers, buttons, user_menu, sounds, colors, tab_options };
    static constexpr std::size_t file_count = 20;

    // ── what to do ──────────────────────────────────────────────────────
    /// First of all: read the files in `dir`, and connect to what's marked for
    /// it, or to `urls` if there are any.
    struct Open       { std::string dir; bool auto_connect = true; std::vector<std::string> urls = {}; };
    struct Input      { client::Tab tab; std::string text; };
    struct Focus      { std::optional<client::Tab> tab; };
    struct Typing     { client::Tab tab; bool text; };
    struct Older      { client::Tab tab; client::Time oldest; };
    struct CloseTab   { client::Tab tab; };
    struct Reply      { client::Tab tab; std::string msgid, text; };
    struct React      { client::Tab tab; std::string msgid, emoji; bool add; };
    struct Keep       { std::vector<Shown> lines; };    ///< what tabs showed, for the logs and the scrollback
    struct Connect    { client::NetId net; };
    struct ConnectRow { std::size_t row; };             ///< of the Network List
    /// An irc:// or ircs:// link: joins the channel if we're on that server already.
    struct OpenUrl    { std::string url; };
    struct Disconnect { client::NetId net; std::string why; };
    struct SetPref    { std::string name, value; };
    /// The Network List, edited. `id` is what ids had for it, or 0 for a new one.
    struct Row         { client::NetId id{}; store::NetEntry entry; };
    struct SetNetworks { std::vector<Row> rows; };
    struct SetFile     { File file; std::string text; };   ///< commands, or one after it
    /// A file transfer or a direct chat, by its id in the model.
    struct Transfer   { int id = 0; enum class Do : std::uint8_t { accept, resume, abort, clear } what; };
    /// The machine woke up, or is on another network: what was connected may be dead.
    struct NetworkBack {};
    /// The screen: away while it's locked, if that's wanted (away_on_lock).
    struct Locked     { bool on; };
    /// Say goodbye everywhere and finish writing; Gone comes when it's done.
    struct Quit       { std::string why; };

    // ── what comes of it, for Core itself ───────────────────────────────
    struct Loaded {
        std::array<std::string, file_count> text;
        std::array<std::string, file_count> error;      ///< why one couldn't be read
        std::string user, home;
        client::ByName<client::Time> last_lines;        ///< of the scrollback
    };
    struct FromLink { std::uint32_t number; net::LinkEvent event; };
    struct FromWire { int id; dcc::WireEvent event; };
    struct Tick     {};
    struct Written  {
        File file;
        std::string error;
        std::vector<keyring::Secret> kept = {};         ///< in the keyring now
        std::vector<std::string> forgotten = {};        ///< and no longer in there
        std::string not_kept = {};                      ///< why the passwords are in the file after all
    };
    struct Unlocked { std::map<std::string, std::string> found; std::string error; };   ///< the keyring's answer
    struct Replay   { client::Tab tab; std::vector<Old> lines; };
    struct Kept     { std::vector<Replay> read; std::string error; };
    struct TimerDue { int number; };
    struct ProgramSaid { client::Tab tab; int number; Program::Output output; };   ///< /exec's
    struct IdentdOver  { std::string error; };
    struct Settle   {};                                 ///< what run() left to do
    struct HooksDue {};
    /// Something slow, for whoever is on top of Core: `run` in a task, away from
    /// the program's thread, and what it returns on it.
    struct Work     { std::function<std::function<void()>()> run; };
    struct Done     { std::function<void()> then; };
    struct GiveUp   {};                                 ///< a server didn't answer our goodbye

    using Msg = std::variant<Open, Input, Focus, Typing, Older, CloseTab, Reply, React, Connect, Disconnect,
                             SetPref, Quit, Loaded, FromLink, Tick, Written, GiveUp, ConnectRow, OpenUrl,
                             SetNetworks, SetFile, TimerDue, Keep, Kept, Settle, HooksDue, Work, Done,
                             Transfer, FromWire, ProgramSaid, IdentdOver, NetworkBack, Locked, Unlocked>;

    // ── what it tells ───────────────────────────────────────────────────
    struct Ready    {};                                 ///< the files are read
    struct Happened { std::vector<client::Hub::NetEvent> events; };
    struct Command  { client::Tab tab; std::string name, args; };   ///< for the UI, or a plugin
    struct Changed  { std::string pref; };
    struct ListsChanged {};                             ///< the ignores or the friends
    struct Trouble  { std::string text; };
    struct Gone     {};
    /// As they came from the server, or went to it. The passwords we log in with are left out.
    struct Raw      { client::NetId net; bool sent; std::vector<std::string> lines; };
    struct Output   { client::Tab tab; std::vector<std::string> lines; };   ///< of a program
    struct TransfersChanged {};
    using Out = std::variant<Ready, Happened, Command, Changed, ListsChanged, Trouble, Gone, Replay, Raw,
                             TransfersChanged, dcc::Ask, dcc::Choose, dcc::Listed, Output>;

    using Cmd = jaal::Cmd<Msg, jaal::fx::report<Out>>;
    using Sub = jaal::Sub<Msg>;

    struct Model {
        /// Plugins need what they do to have been done when they look: with these
        /// two set, what there is to show is told at once and not with a report.
        Hooks*                             hooks = nullptr;
        std::function<void(Out)>           tell;
        std::shared_ptr<std::vector<Cmd>>  late = std::make_shared<std::vector<Cmd>>();   ///< what run() has for the next update to start

        client::Hub                        hub;
        dcc::Transfers                     transfers;
        Programs                           programs;    ///< started with /exec
        bool                               identd_failed = false;
        std::vector<std::string>           urls;        ///< Open's, until the files are read
        Prefs                              prefs;
        std::vector<store::NetEntry>       networks;    ///< the Network List
        std::vector<client::NetId>         ids;         ///< each one's in the hub
        client::NetId                      blank{};     ///< no network: where /server is typed before there's any
        std::vector<client::Rules::Ignore> ignores;
        std::vector<store::Friend>         friends;
        TabOptions                         tab_options;
        std::vector<std::string>           unsaved;     ///< masks ignored until we quit
        std::vector<std::pair<std::string, std::string>> commands;   ///< the user's: "J" is "join &2"
        std::array<std::string, file_count> text;       ///< of the files after sts

        struct Timer { client::Tab tab; std::string command; std::chrono::milliseconds wait; int left; };   ///< left 0: for ever
        std::map<int, Timer>               timers;

        /// The passwords the keyring has for us (net_keyring), by the id that's in
        /// `file` in their place. No text: it hasn't told us yet.
        struct InKeyring { File file; std::optional<std::string> text; };
        std::map<std::string, InKeyring>   in_keyring;
        std::string                        proxy_secret;    ///< the id of net_proxy_pass
        std::set<client::NetId>            waiting;     ///< to connect once it has
        bool                               unlocking = false, keyring_fails = false;
        std::stop_source                   no_more_questions;   ///< to the keyring's tasks, once we're leaving

        struct Saving { bool now = false, again = false, never = false; };
        std::string                        dir;
        std::array<Saving, file_count>     saving{};
        std::string                        sts;         ///< as the file has it
        client::ByName<client::Time>       seen;
        std::shared_ptr<client::ByName<client::Time>> last_lines = std::make_shared<client::ByName<client::Time>>();   ///< of the scrollback; the networks look there
        std::set<client::NetId>            typed_in;    ///< networks that aren't in the list, and know where they were left
        client::Time                       seen_saved{};
        bool                               shown_since = false;   ///< something was, since they were saved
        std::vector<LogJob>                to_keep;     ///< for the task that's next
        bool                               keeping = false, keep_failed = false;
        std::set<std::string>              logs;        ///< begun since we started
        std::set<client::Tab>              recalled;
        std::set<client::NetId>            locked_away; ///< the screen's lock did it: back when it's unlocked
        bool                               auto_connect = true, ready = false, leaving = false, gone = false;
    };

    /// What it's called: in the Network List, or by itself.
    [[nodiscard]] static std::string name_of(const Model& m, client::NetId id);
    /// Set for this tab, or else `pref`.
    [[nodiscard]] static bool tab_on(const Model& m, client::Tab tab, TabOptions::Option o, std::string_view pref);

    static Cmd init(Model&) { return {}; }
    static Sub subscribe(const Model& m);

    /// As Input, now: for a plugin, in the middle of whatever is going on. Send
    /// Settle after it, unless this is in an update of Core's.
    static void run(Model& m, client::Tab tab, const std::string& text);

    static Cmd update(Model& m, Open o);
    static Cmd update(Model& m, Input i);
    static Cmd update(Model& m, Focus f);
    static Cmd update(Model& m, Typing t);
    static Cmd update(Model& m, Older o);
    static Cmd update(Model& m, CloseTab c);
    static Cmd update(Model& m, Reply r);
    static Cmd update(Model& m, React r);
    static Cmd update(Model& m, Connect c);
    static Cmd update(Model& m, ConnectRow c);
    static Cmd update(Model& m, OpenUrl o);
    static Cmd update(Model& m, Disconnect d);
    static Cmd update(Model& m, SetPref s);
    static Cmd update(Model& m, SetNetworks s);
    static Cmd update(Model& m, SetFile s);
    static Cmd update(Model& m, NetworkBack);
    static Cmd update(Model& m, Locked l);
    static Cmd update(Model& m, Quit q);
    static Cmd update(Model& m, Loaded l);
    static Cmd update(Model& m, FromLink l);
    static Cmd update(Model& m, Tick);
    static Cmd update(Model& m, Written w);
    static Cmd update(Model& m, Unlocked u);
    static Cmd update(Model& m, TimerDue t);
    static Cmd update(Model& m, Keep k);
    static Cmd update(Model& m, Kept k);
    static Cmd update(Model& m, GiveUp);
    static Cmd update(Model& m, Settle);
    static Cmd update(Model& m, HooksDue);
    static Cmd update(Model& m, Transfer t);
    static Cmd update(Model& m, ProgramSaid p);
    static Cmd update(Model& m, IdentdOver i);
    static Cmd update(Model& m, FromWire w);
    static Cmd update(Model& m, Work w);
    static Cmd update(Model& m, Done d);
};

}  // namespace nx::app

/// Whoever makes one sees to it that it's alone with what it holds.
template <> inline constexpr bool jaal::sendable_opt_in<nx::app::Core::Work> = true;
template <> inline constexpr bool jaal::sendable_opt_in<nx::app::Core::Done> = true;
