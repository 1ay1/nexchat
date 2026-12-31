// SPDX-License-Identifier: MIT
#pragma once
// ui.hpp: everything the terminal UI shows and does
//
// Ui is the model. The core fills it through bridge.h's nx_ui_* (hooks.cpp)
// and it asks the core with nx_core_*; no core header comes in here. See
// docs/tui-design.md.
//
//   program.cpp    the jaal program over it, run by maya
//   ui.cpp         buffers, preferences, dialogs
//   view.cpp       the frame
//   picture.cpp    a picture linked to, over it
//   keys.cpp       keys, keybindings.conf, sending a line
//   mouse.cpp      clicks, drags, hover
//   menus.cpp      the menu bar, the right-click menus, what an item does
//   palette.cpp    go to, every command, themes, picking a message to answer
//   cmdpop.cpp     the popup of commands over the input
//   find.cpp       the find bar
//   hooks.cpp      what the core tells the UI

#include <signal.h>
#include <strings.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <maya/maya.hpp>
#include <maya/host/run.hpp>
#include <maya/style/schemes.hpp>

#include "bridge.h"
#include "bridge-bnc.h"
#include "image/decode.hpp"
#include "bars.hpp"
#include "chantree.hpp"
#include "cmdpopup.hpp"
#include "chat.hpp"
#include "dialog.hpp"
#include "inputline.hpp"
#include "ircfmt.hpp"
#include "layout.hpp"
#include "menu.hpp"
#include "switcher.hpp"
#include "theme.hpp"
#include "userlist.hpp"
#include "windows.hpp"

#ifndef NX_VERSION
#define NX_VERSION ""
#endif

namespace nx::tui {

using maya::MouseButton;
using maya::MouseEventKind;
using maya::SpecialKey;

// ── the model ───────────────────────────────────────────────────────────

struct Network {
    std::string name, nick;
    bool connected = false, connecting = false, away = false;
    double lag = -1;
};

struct Buffer {
    nx_key key = 0, net = 0;
    ChanKind kind = ChanKind::Channel;
    std::string name;
    ChatBuffer chat{5000};
    ChatView view;
    std::string topic, modes, typing;
    std::vector<UserEntry> users;
    int total = 0, ops = 0;
    Activity activity = Activity::None;
    int unread = 0;
    bool joined = true;
    std::string draft;            // what was typed here when we switched away
    std::size_t draft_cursor = 0;
    std::string reply_to;         // the msgid the next line answers ("" = none)
    // history from before the top line, collected until its batch ends
    struct Older { std::string text; std::time_t stamp = 0; int kind = 0; };
    std::vector<Older> older;
    bool older_asked = false;     // a fetch is out (the "loading" line shows)
    bool older_none = false;      // the server has nothing older
    // the join/part line being folded (nx_ui_joinpart)
    struct JoinPart {
        LineId line = 0;
        bool first = false, pending = false;
        std::vector<std::string> joined, left;
    } joinpart;
};

// Menu action ids.
enum Action : int {
    A_None, A_Quit, A_NetList, A_Prefs, A_IgnoreList, A_FriendsList, A_Transfers, A_RawLog, A_Bouncer, A_Disconnect, A_Reconnect, A_Close, A_Away, A_ChanList, A_Nick,
    A_ToggleTree, A_ToggleUsers, A_ToggleTopic, A_ToggleMenu, A_ToggleStamps,
    A_ClearText, A_Search, A_ResetMarker, A_Copy, A_Paste, A_SelectAll,
    A_Prev, A_Next, A_NextActive, A_GoTo, A_Palette,
    A_BanList, A_Mentions, A_Plugins, A_UrlGrabber,
    A_Theme, A_ThemeNative, A_Keys, A_About,
    A_Join, A_Part, A_Topic, A_Reply, A_React, A_JumpUnread,
    // context menus
    A_NickPopupBase = 1000,      // + popup_list index
    A_UrlHandlerBase = 50000,    // + urlhandlers.conf index
    A_PluginMenuBase = 100000,   // + /MENU item index
    A_NickQuery = 900, A_NickWhois, A_NickCopy, A_NickInsert, A_NickUnignore, A_NickReply, A_NickAvatar,
    A_UrlOpen = 950, A_UrlCopy, A_UrlPreview,
    A_ChanJoin = 960, A_ChanCopy,
    A_TreeClose = 970, A_TreeFocus, A_TreeCollapse, A_TreeDisconnect, A_TreeReconnect,
    A_InputCut = 980, A_InputCopy, A_InputPaste, A_InputSelectAll, A_InputClear,
    A_NickReactBase = 990,       // + kReactions index
    A_ViewPrefBase = 800,        // + kViewPrefs index
    A_NarrowStacked = 850, A_NarrowGaps,
    A_OneColBase = 860,          // + kOneColWidths index
};

// What React offers (the ones people use; any other with /react).
struct Reaction { const char* emoji; const char* name; };
constexpr Reaction kReactions[] = {
    {"\U0001F44D", "Thumbs up"}, {"\u2764\uFE0F", "Heart"}, {"\U0001F602", "Laugh"}, {"\U0001F389", "Hooray"},
    {"\U0001F440", "Looking"}, {"\u2705", "Done"}, {"\U0001F64F", "Thanks"}, {"\U0001F525", "Fire"}, {"\U0001F44E", "Thumbs down"}};

// The chat's look, as View menu toggles: conf = a hexchat.conf int pref,
// else tui.conf; def is what an unset tui.conf key means.
struct ViewPref { const char* label; const char* key; bool conf; bool def; };
constexpr ViewPref kViewPrefs[] = {
    {"Colored Nick Names", "text_color_nicks", true, true},
    {"Indent Nick Names", "text_indent", true, true},
    {"Marker Line", "text_show_marker", true, true},
    {"Day Separators", "text_day_sep", true, true},
    {"Repeat the Time on Every Line", "stamp_repeat", false, false},
    {"Nicks in <Brackets>", "brackets", false, false},
    {"Quieter Joins and Server Text", "quiet_status", false, true},
    {"Quieter Own Nick", "quiet_own", false, true},
    {"*Bold* _Italic_ `Code` as Typed", "markup", false, true},
    {"My Nick in Colour Where Mentioned", "my_nick", false, true},
    {"Blank Line Where the Talk Paused", "pause_gap", false, true},
};
constexpr int kOneColWidths[] = {0, 40, 60, 80, 100, 120};

/// Text a stranger chose, without what a terminal would obey: for what goes to
/// it outside the grid (its title, notifications).
[[nodiscard]] inline std::string harmless(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        const auto next = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0u;
        if (c < 0x20 || c == 0x7f) continue;
        if (c == 0xc2 && next >= 0x80 && next < 0xa0) { ++i; continue; }   // ESC [ and the like as one character
        out += s[i];
    }
    return out;
}

inline bool tui_flag(const char* key, bool def) {
    const char* v = nx_core_tui_get(key);
    if (!v || !*v) return def;
    return v[0] == '1' || v[0] == 't' || v[0] == 'y';
}

// Where something was drawn this frame, for the mouse.
enum class Area { None, MenuBar, Topic, Tree, TreeDivider, Strip, Chat, UsersDivider, Users, Status, Input };
struct Rect { int x = 0, y = 0, w = 0, h = 0; bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; } };

// ── messages ────────────────────────────────────────────────────────────

namespace msg {
struct Input { std::variant<maya::KeyEvent, maya::MouseEvent, maya::PasteEvent, maya::FocusEvent, maya::ResizeEvent> event; };
struct Animate {};      // the next frame of a spinner or the typing dots
struct Refresh {};      // the status line's message is over
struct Second {};       // the Bouncer window looks again
struct Film {};         // a moving picture's next frame
}  // namespace msg
using Msg = std::variant<msg::Input, msg::Animate, msg::Refresh, msg::Second, msg::Film>;
using Cmd = jaal::Cmd<Msg, maya::set_title, maya::write_clipboard, maya::emit_host_sequence>;

class Ui;
Ui& ui();
std::size_t max_lines();    // text_max_lines, 0: no limit

class Ui {
public:
    bool dirty = true;              // something on screen changed
    std::vector<Cmd> effects;       // for the terminal; the next update sends them

    // ── state ───────────────────────────────────────────────────────────
    std::map<nx_key, Network> nets;
    std::vector<nx_key> net_order;
    std::map<nx_key, std::unique_ptr<Buffer>> bufs;
    std::vector<nx_key> buf_order;      // creation order (kept per network)
    nx_key cur = 0;

    ChanTree tree;
    UserList users;
    InputLine input;
    Switcher switcher;
    MenuBar menubar;
    Menu ctx;                           // the open context menu
    int ctx_kind = 0;                   // what it's about (see open_*_menu)
    std::string ctx_word;               // the nick / url / channel it's about
    nx_key ctx_buf = 0;
    Dialog dialog;
    NetworkList netlist;
    Preferences prefs;
    ChannelList chanlist;
    PeopleList people;
    Transfers transfers;
    Bouncer bouncer;
    Tools tools;
    // a Raw Log buffer per network, made the first time it's opened
    std::map<nx_key, nx_key> rawlog_of;          // net → our own buffer key
    nx_key next_own_key = 1;                      // keys for UI-only buffers (odd: never a pointer)
    struct PendingDialog { int kind; std::string title, text, initial; nx_str_done sd = nullptr; nx_yes_done yd = nullptr; void* ud = nullptr; bool error = false; std::function<void()> on_yes = nullptr; };
    std::deque<PendingDialog> dialogs;  // queued behind the open one
    PendingDialog dialog_now;
    WordCompleter completer{[this](std::string_view w, bool at_start) { return complete(w, at_start); }};

    ChatStyle chat_style;
    MainLayout layout;
    bool show_menu = true, show_topic = true;
    Pane focus = Pane::Input;
    std::chrono::steady_clock::time_point sending_since{};      // what was said is still on its way; {}: nothing is
    std::string clipboard;              // our own copy, for middle-click paste
    std::string toast;                  // a message in the status bar
    std::chrono::steady_clock::time_point toast_until{};
    std::string theme_name = "native";

    // geometry of the last frame
    int W = 80, H = 24;
    // the terminal window has focus (?1004 reports; assumed until told)
    bool focused = true;
    // a script changed /MENU items while the menu bar was open
    bool menus_stale = false;
    Rect r_menu, r_topic, r_tree, r_tree_div, r_strip, r_chat, r_users_div, r_users, r_status, r_input;
    // mouse state
    enum class Drag { None, Select, TreeDiv, UsersDiv, Input } drag = Drag::None;
    std::chrono::steady_clock::time_point last_click{};
    int last_click_x = -1, last_click_y = -1, clicks = 0;
    Ui();
    void apply_switcher_prefs();

    // ── buffers ─────────────────────────────────────────────────────────
    Buffer* buf(nx_key k) { auto it = bufs.find(k); return it == bufs.end() ? nullptr : it->second.get(); }
    Buffer* current() { return buf(cur); }
    std::vector<nx_key> ordered() const;
    std::vector<ChanEntry> entries() const;
    void sync_tree();
    void sync_users();
    bool users_stale = false;
    void switch_to(nx_key k, bool tell_core = true);
    void step_buffer(int d);
    void next_active();

    // ── completion: the core decides what's a nick, channel, command ───
    std::vector<std::string> complete(std::string_view w, bool at_start);

    // ── the Raw Log: a buffer of our own under the network ────────────────────
    // Its key is odd, so it can't be a session* the core would know.
    bool is_own(nx_key k) const { return (k & 1) != 0; }
    void close_buffer(nx_key k);
    nx_key core_key(nx_key k) const;
    void open_rawlog(nx_key net);
    void rawlog(nx_key net, const char* line, bool out);

    // ── theme ───────────────────────────────────────────────────────────────────
    int cur_net_index();
    void after_prefs();

    // ...or anywhere else (/set, a script): the fingerprint moved.
    unsigned int prefs_seen = 0;
    void check_prefs();
    void apply_prefs();
    void set_theme(std::string_view name, bool save = true);

    // ── menus ───────────────────────────────────────────────────────────
    void build_menubar();
    void add_plugin_menus(std::vector<MenuBar::Entry>& bar);
    bool view_pref_on(const ViewPref& p) const;
    std::vector<MenuItem> chat_view_items();
    std::vector<MenuItem> narrow_items();
    std::vector<MenuItem> theme_items();
    Network* cur_net();
    static std::string popup_label(std::string_view s);
    void open_nick_menu(nx_key b, const std::string& nick, int x, int y);
    static void tidy(std::vector<MenuItem>& v);
    void open_url_menu(const std::string& url, int x, int y);
    void open_chan_menu(const std::string& chan, int x, int y);
    void open_tree_menu(nx_key k, int x, int y);
    void open_text_menu(int x, int y);
    void open_input_menu(int x, int y);
    void copy(const std::string& s);
    void flash(std::string s);

    void command(const std::string& c) { nx_core_command(core_key(cur), c.c_str()); }
    void act(int a);

    // ── dialogs ─────────────────────────────────────────────────────────
    void queue_dialog(PendingDialog d);
    void next_dialog();
    void dialog_done(Dialog::Outcome o);

    // A prompt whose answer is a command: "/<prefix><answer>".
    std::map<std::string, std::string> internal_prompts;

    // ── find (Ctrl-F; the window's search bar) ───────────────────
    // Over the status row while open: typing finds the newest match, Enter
    // or Up an older one, Down a newer one, Esc closes. The options are
    // the GUI's prefs (text_search_*); Alt-C / Alt-R / Alt-A toggle them.
    bool find_open = false;
    InputLine find_line;
    std::string find_note;
    bool find_bad = false;
    nx_key find_buf = 0;
    ChatView::FindOpts find_opts() const;
    void open_find();
    void close_find();
    void find_run(int dir);
    void toggle_find_pref(const char* name);
    bool find_key(const maya::KeyEvent& k);
    Rich find_bar(int w) const;

    // what a key or click in the Window menu's tools wants of the UI
    struct ToolAsk { Tools::Ask a; };
    void after_tools();
    void ask_command(const std::string& title, const std::string& text, const std::string& initial, std::string prefix);
    void on_internal_prompt(const std::string& title, const std::string& value);
    void open_theme_picker();
    bool picking_theme = false;
    std::string theme_before;

    // ── link preview (gui_url_preview): an image link, in a card over the
    // chat (picture.cpp). Fetched when asked (a click, the menu), never on its own.
    struct Place {                         // of a picture the terminal draws, in cells
        int x = 0, y = 0, cols = 0, rows = 0, screen_w = 0, screen_h = 0;
        bool scaled = false;               // the terminal makes it smaller
        bool operator==(const Place&) const = default;
    };
    struct Preview {
        bool open = false, loading = false, paused = false;
        std::string url, error;
        std::vector<std::string> links;    // the tab's pictures, and which this is
        std::size_t at = 0;
        // in half blocks: w pixels wide, h tall (2 per row)
        int w = 0, h = 0;
        std::vector<unsigned char> rgb;
        // or drawn by the terminal
        nx::media::Picture film;
        std::size_t frame = 0, sent = 0;   // the one it's at; how many the terminal has
        std::optional<std::size_t> shown;  // the one on screen
        std::optional<Place> want;
        std::chrono::steady_clock::time_point due{};
        unsigned gen = 0;                  // a late answer for an old preview is dropped
        bool straight = false;             // a click on its link: what isn't a picture goes to the browser
        std::chrono::steady_clock::time_point opened{};
    } preview;
    void open_preview(const std::string& url, bool clicked = false);
    void preview_trouble(std::string why);
    void preview_mouse(const maya::MouseEvent& m);
    void load_preview();
    void step_preview(int by);
    void close_preview();
    bool preview_key(const maya::KeyEvent& k);
    std::optional<Place> picture_place() const;
    void settle_picture();
    [[nodiscard]] std::optional<std::chrono::milliseconds> film_wait() const;   // until its next frame; nothing: it doesn't move
    void film_step();
    maya::Element preview_element(int sw, int sh) const;
    void switcher_done(Switcher::Outcome o);

    // ── replies (+draft/reply) ─────────────────────────────────────────────────
    // /reply (or Alt-R): choose a recent message in a list, newest first; a
    // bar over the input says who you answer, Esc drops it, Enter sends
    bool picking_reply = false;
    std::string reply_text;   // the bar, for this frame
    std::vector<std::string> reply_ids;
    // react: the same list (Alt-E), then one of kReactions for the message picked
    bool picking_react = false, picking_emoji = false;
    std::string react_to;
    void open_reply_picker(nx_key k, bool react = false);
    void open_emoji_picker(std::string msgid);
    void reply_pick_done(std::uintptr_t i);
    void set_reply(nx_key k, std::string msgid);
    std::string reply_bar();
    std::string theme_of(std::uintptr_t k) const;
    void open_switcher();

    // ── Ctrl-P: the command palette ─────────────────────────────────────────
    // Everything in one fuzzy list: each menu action ("Window › Mentions",
    // its key on the right), each tab, each /command. The key says which:
    //   kPalAction + action id, kPalCmd + index into palette_cmds, or a
    //   buffer key (even: a pointer, or ours, odd).
    static constexpr std::uintptr_t kPalAction = std::uintptr_t{1} << 60;
    static constexpr std::uintptr_t kPalCmd = std::uintptr_t{1} << 61;
    bool palette_open = false;
    std::vector<std::string> palette_cmds;
    void open_palette();
    void palette_pick(std::uintptr_t k);
    void show_keys();

    // ── keys ────────────────────────────────────────────────────────────
    // the leader key is waiting for its key
    bool leader_armed = false;
    char32_t leader_char() const;
    void key(const maya::KeyEvent& k_in);

    // ── the command popup ("/…") ─────────────────────────
    CmdPopup cmdpop;
    bool moved_in_popup = false;   // Up/Down picked a value (Enter fills it in)
    int cmdpop_x = 0, cmdpop_y = 0, cmdpop_w = 0, cmdpop_h = 0;   // where it was drawn
    std::string cmdpop_cmd() const;
    void refresh_cmdpopup();
    void cmdpop_details();
    void cmdpop_fill();
    bool cmdpop_key(const maya::KeyEvent& k);

    // ── keybindings.conf ────────────────────────────────
    static std::string keyval_name(const maya::KeyEvent& k);
    void check_replace();
    bool user_bound(const maya::KeyEvent& k) const;
    bool keybinding(const maya::KeyEvent& k);
    int run_binding(const nx_keybind& kb);
    void submit(bool sure = false);         // sure: many lines were asked about
    void paste(const std::string& s);

    // ── mouse ───────────────────────────────────────────────────────────
    Area area_at(int x, int y) const;

    // ── hover ────────────────────────────────────────────────────────────────
    // The pointer moved: what's under it, if a click would do something with
    // it, is underlined (a link, nick or channel in the chat, a tab, a
    // nick in the list), and a divider brightens. Only redraws on change.
    Area hover_area = Area::None;
    void hover(int x, int y);
    std::string pointer_now = "default";
    // animation (spinner, typing dots): a frame every ~120 ms while something
    // moves, nothing otherwise
    int anim_frame = 0;
    [[nodiscard]] bool animating();
    void set_pointer(const char* shape);
    StatusBar::Hot status_hot = StatusBar::Hot::None;
    // the status row drawn last (its spans): a copy, as view() makes a new one
    std::vector<std::pair<std::pair<int, int>, StatusBar::Hot>> status_spans;
    StatusBar::Hot status_at(int x) const;
    void mouse(const maya::MouseEvent& m);
    std::string input_prompt_text();

    // ── the frame ───────────────────────────────────────────────────────
    maya::Element view();

    void input_event(const maya::KeyEvent& k) { key(k); }
    void input_event(maya::MouseEvent m);
    void input_event(const maya::PasteEvent& p) { paste(p.content); }
    void input_event(const maya::FocusEvent& f) { focused = f.focused; if (focused) nx_core_window_focused(); }
    void input_event(const maya::ResizeEvent& r) { W = r.width.value; H = r.height.value; }
    void settle();
};

}  // namespace nx::tui
