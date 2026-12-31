// SPDX-License-Identifier: MIT
#pragma once
// Between Core and a UI that's written against fe-core/bridge.h. The UI's
// program is Core's parent (jaal::child); this only translates:
//
//   show()         what Core reports, told to the UI (nx_ui_*)
//   nx_core_*      what the UI asks: read from Core's model, never changed
//   asks           what it wants done, as Core's messages: the program sends
//                  them on when its update ends
//
// Goes when both UIs read Core's model themselves.

#include <array>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "../core.hpp"
#include "../narrate.hpp"
#include "../text_events.hpp"
#include "bridge.h"
#include "lists.h"

namespace nx::app {

struct Shell {
    const Core::Model*     core = nullptr;      ///< the program's; set before every use
    std::vector<Core::Msg> asks;
    std::deque<Core::SetPref> on_their_way;     ///< asked for, and Core hasn't come to them yet
    std::vector<Shown>     kept;                ///< printed since: for the logs
    bool                   done = false;        ///< Core has finished: the program may end
    std::set<std::string>  quietly;             ///< networks that connect by themselves: their tab stays behind
    bool                   started = false;     ///< Core has just read its files
    bool                   news = false;        ///< something was shown since the program last looked

    struct User {
        std::string nick, display;
        char        prefix = 0;
        int         state = 0;
        bool        me = false;
        bool        operator==(const User&) const = default;
    };
    struct ShownTab {
        std::string       name, topic, modes, typing;
        bool              joined = false;
        std::vector<User> users;
        int               ops = 0;
        Line::Weight      weight = Line::Weight::none;
        std::map<std::string, std::string> typists;                                  ///< folded nick -> nick
        std::map<std::string, std::vector<std::pair<std::string, std::string>>> reactions;   ///< msgid -> emoji, who
        std::map<std::string, client::Time> spoke;         ///< folded nick: for irc_smart_filter
        bool              catching_up = false;      ///< "While you were away" is above what comes
        /// Of a page of older lines, until it's all here.
        struct Page {
            std::vector<std::string> joined, left;      ///< one after another: they'll be one line
            int                      people = 0;
            std::string              alone;             ///< the line, when it's only one
            int                      kind = 0;
            client::Time             at{};
            std::vector<std::pair<client::happened::Reacted, client::Time>> reactions;   ///< to lines that aren't up yet
        } page;
        /// What people said since the tab was last looked at, oldest first: for /catchup.
        struct Unread { client::Time at; std::string msgid, who, text; bool to_you = false, action = false, bot = false; };
        std::deque<Unread> unread;
        std::size_t        looked = 0;          ///< so many of them were on the screen since
        void forget(const std::function<bool(const Unread&)>& which);
    };
    struct ShownNet { std::string name, nick; bool connected = false, connecting = false, away = false; };
    struct Mention  { client::Time at; std::string where, who, text; client::Tab tab; };

    std::map<client::NetId, ShownNet>         nets;
    std::map<client::Tab, ShownTab>           tabs;
    std::set<client::NetId>                   hidden;       ///< its server tab was closed
    std::set<client::NetId>                   listing;      ///< the Channel List window is on it
    std::optional<client::Tab>                front;
    std::optional<client::Tab>                reading;      ///< the last one that was, without /lastlog's and /catchup's
    std::set<client::Tab>                     opened;       ///< since the program's last update
    std::set<client::Tab>                     older;        ///< scrolled to the top: waiting for what was before
    struct { client::Tab tab; int waiting = 0; } bans;      ///< the Ban List window
    std::set<std::pair<client::NetId, std::string>> online; ///< friends
    std::deque<Mention>                       mentions;     ///< newest first
    std::deque<std::string>                   urls;         ///< oldest first
    TextEvents                                events;
    unsigned                                  prefs_version = 1;
    using Pairs = std::vector<std::pair<std::string, std::string>>;   ///< name, command
    std::array<Pairs, NX_LISTS>               lists;        ///< the nick menu, replace.conf…
    std::map<int, std::string>                sounds;       ///< text event -> file
    std::array<int, NX_COLORS>                colors = [] { std::array<int, NX_COLORS> c; c.fill(-1); return c; }();
    std::string                               other_colors; ///< colors.conf's other lines
    struct Key { std::string key, d1, d2; bool has1 = false, has2 = false; int mods = 0, action = 0; };
    std::vector<Key>                          keys;         ///< keybindings.conf
    struct MenuItem { std::string path, command, off; int state = -1; bool enabled = true; };
    std::vector<MenuItem>                     menu;         ///< /menu's
    client::Tab                               searched;     ///< what (lastlog) has lines of
    std::vector<std::pair<std::string, std::string>> terminal;   ///< tui.conf
    std::optional<std::vector<Core::Row>>     rows;         ///< the Network List while it's being changed
    std::set<std::string>                     not_shown;    ///< NetEntry::secret of those whose password we couldn't show

    void ask(Core::Msg m) { asks.push_back(std::move(m)); }
    void input(client::Tab tab, std::string text) { ask(Core::Input{tab, std::move(text)}); }

    [[nodiscard]] const client::Network* network(client::NetId id) const { return core ? core->hub.network(id) : nullptr; }
    [[nodiscard]] const client::Buffer*  buffer(client::Tab t) const {
        const auto* n = network(t.net);
        return n ? n->buffer(t.buffer) : nullptr;
    }
};
Shell& shell();

/// Before each of the program's updates: what `m` tells is shown at once, and
/// the plugins are asked first.
void attach(Core::Model& m);

void show(Core::Out& out);
/// "* text", now.
void star(client::Tab tab, std::string text);
/// As it is, without a text event: /echo, a script's print.
void echo(client::Tab tab, const std::string& text);
/// A text event as if it had happened: a plugin's.
void emit(client::Tab tab, int event, std::vector<std::string> args, client::Time at);
/// One that's neither the network's nor Core's: commands.cpp.
void command(const Core::Command& c);
/// Those in lookup.cpp. False: it's none of them.
bool look_up_command(const Core::Command& c);
/// Bouncers: bouncer.cpp.
void bouncer_start();
void bouncer_happened(client::NetId net, const client::Event& e);
void bouncer_command(const Core::Command& c);
/// What Transfers wants from the person, or shown: transfers.cpp.
void transfer_offer(const dcc::Ask& a);
void transfer_choose(const dcc::Choose& c);
void transfer_listed(const dcc::Listed& l);
/// When the program's update ends: what the UI asked for since, to send to
/// Core. `front` is the tab that's being looked at, if one is.
[[nodiscard]] std::vector<Core::Msg> take_asks(std::optional<client::Tab> front);
/// The lists, the sounds and the colours, from their files.
void load_settings();
void play_event(int event);
/// Run the first of these programs that's there, and leave it to itself.
bool run_program(std::vector<std::vector<std::string>> any_of);
/// "NAME x", "CMD y": popup.conf, replace.conf, commands.conf…
[[nodiscard]] std::vector<std::pair<std::string, std::string>> parse_pairs(std::string_view text);
void load_keys(std::string_view keybindings_conf);
/// Print the lines of a tab that match in one of their own.
void lastlog(client::Tab tab, std::string_view args);
/// The tab lastlog() prints in: the hub has none of that number.
inline constexpr client::BufferId lastlog_buffer{0x3fffe};
/// The short of what was said in every tab since it was looked at, in one of its own.
void catch_up(client::Tab tab);
inline constexpr client::BufferId catchup_buffer{0x3fffd};
/// When the program's update ends: `now` is in front, or none is. Not known any
/// sooner: one burst can open tabs and fill them.
void looked_at(std::optional<client::Tab> now);
[[nodiscard]] constexpr bool is_results(client::Tab t) { return t.buffer == lastlog_buffer || t.buffer == catchup_buffer; }
/// Opens one of these, or empties it, and goes there.
void results_tab(client::Tab to, const char* name);
/// The terminal's settings, before there's a Core to ask.
void load_terminal(std::string_view text);

[[nodiscard]] nx_key      key_of(client::NetId net);
[[nodiscard]] nx_key      key_of(client::Tab tab);
[[nodiscard]] client::Tab tab_of(nx_key key);
[[nodiscard]] std::string network_name(client::NetId id);
/// 0 none, 1 url, 2 channel, 3 host, 5 email, 6 nick.
[[nodiscard]] int         word_type(client::Tab tab, std::string_view word);

}  // namespace nx::app
