// SPDX-License-Identifier: MIT
#pragma once
// state.hpp: everything the GUI shows
//
// One State, on the main thread. The core changes it through the nx_ui_*
// hooks (hooks.cpp), the user through App::update (app.cpp), and the views
// read it. The front buffer's chat, users and input live in `win.sess`, the
// kit's view of the main window; a Buffer keeps its own while it's behind.

#include "main_window.hpp"
#include "input_edit.hpp"
#include "menu_nav.hpp"

#include "bridge.h"
#include "bridge-bnc.h"

#include <ctime>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace nx::gui {

using namespace nx::kit::ui;

struct Network {
    std::string name, nick;
    bool connected = false, connecting = false, away = false;
    double lag = -1;
};

struct Buffer {
    nx_key key = 0, net = 0;
    ChanKind kind = ChanKind::channel;
    std::string name, topic, modes, typing;
    ChatState chat;                 // while it isn't the front one
    std::vector<std::time_t> stamps;    // of chat.lines, index for index
    std::vector<User> users;
    std::uint64_t users_rev = 0;    // no two lists of any tab have the same
    int total = 0, ops = 0;
    Activity activity = Activity::none;
    int unread = 0, mentions = 0;
    bool joined = true, collapsed = false;
    int missed = 0, missed_mentions = 0;    // in front, but said while the window hadn't the focus
    bool marked = false;            // the marker line was put where the window lost the focus
    int last_day = -1;              // the day the last line was printed
    std::string draft;              // typed here, not sent
    int draft_caret = -1;
    std::string reply_to;           // the msgid the next line answers
    ScrollState user_scroll{};
    /// A line of history kept until the page it came in ends.
    struct Older { std::string text; std::time_t stamp = 0; int kind = 0; };
    // history from before the top line, until its batch ends
    std::vector<Older> older;
    std::size_t older_kept = 0;     // lines of it in the chat: more than text_max_lines, they were asked for
    bool older_asked = false, older_none = false;
    // the run of joins and parts being folded into one line
    struct JoinPart {
        bool open = false, pending = false;
        std::vector<std::string> joined, left;
    } joinpart;
};

/// Something the core or the program asks: a message, a yes/no, a line.
struct Question {
    enum Kind { message, yes_no, line } kind = message;
    std::string text, value;
    nx_str_done on_line = nullptr;
    nx_yes_done on_yes = nullptr;
    void* ud = nullptr;
    std::function<void(bool ok, const std::string& value)> then;   // ours, instead of the core's
};

struct RawLine { std::string text; bool out = false; };

struct State {
    std::map<nx_key, Network> nets;
    std::map<nx_key, std::unique_ptr<Buffer>> bufs;
    std::vector<nx_key> order;          // as they were made
    nx_key cur = 0;

    MainWindowState win;
    std::vector<nx_key> rows;           // win.chans, index for index
    std::chrono::steady_clock::time_point sending_since{};      // of what the tab in front is sending; {}: nothing
    std::uint64_t lines_rev = 0;        // a line of some chat was added, changed or dropped
    std::uint64_t users_rev = 0, users_shown = 0;   // the last given out; win.sess.users'
    Prefs prefs;                        // the kit's, from hexchat.conf
    unsigned prefs_seen = 0;
    std::string theme{default_skin};    // the skin (skin.hpp)
    bool dark = false;
    bool system_dark = false;

    std::deque<Question> questions;     // the first is on screen
    std::map<nx_key, std::deque<RawLine>> raw;
    std::vector<std::string> notes;     // what nx_ui_message had to say, for tests

    bool focused = true;                // the window has the keyboard
    std::uint32_t look_rev = 0;         // the theme or a setting changed
    bool quiet = false;                 // no notifications until it's switched back (the tray's menu)
    bool stale = true;                  // sync() has work
    bool menus_stale = true;
    bool open_netlist = false;          // the core asked for the Network List
    bool open_bouncer = false;
    int bouncer_from = 0;
    unsigned lists_rev = 0, dcc_rev = 0, urls_rev = 0, mentions_rev = 0, plugins_rev = 0, raw_rev = 0;

    [[nodiscard]] Buffer* buf(nx_key k) { auto i = bufs.find(k); return i == bufs.end() ? nullptr : i->second.get(); }
    [[nodiscard]] Buffer* front() { return buf(cur); }
    [[nodiscard]] ChatState& chat(Buffer& b) { return b.key == cur ? win.sess.chat : b.chat; }
    [[nodiscard]] Network* net_of(const Buffer& b) { auto i = nets.find(b.net); return i == nets.end() ? nullptr : &i->second; }

    /// Bring buffer k to the front. tell: the user did it, so the core must know.
    void show(nx_key k, bool tell);
    /// Each network's server tab, then its channels and queries.
    [[nodiscard]] std::vector<nx_key> sorted() const;
    /// Copy what changed into win.
    void sync();
    /// hexchat.conf into the kit's Prefs.
    void read_prefs();
    void print(Buffer& b, std::string text, std::time_t stamp, int kind);
    void show_sending();            // what was said and hasn't arrived, after the last line of the tab in front
    void hide_sending(ChatState& c);        // before anything else is done to its lines
    void trim(Buffer& b, std::size_t max);
    [[nodiscard]] std::string stamp_text(std::time_t t) const;
};

/// The one State there is.
[[nodiscard]] State& state();

[[nodiscard]] inline int pref(const char* name) { return nx_core_pref_int(name); }
[[nodiscard]] inline std::string pref_str(const char* name) {
    const char* s = nx_core_pref_str(name);
    return s ? s : "";
}

}  // namespace nx::gui
