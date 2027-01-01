// SPDX-License-Identifier: MIT
#pragma once
// app.hpp: nexchat's windows, as a mayag program
//
// State (state.hpp) holds what's on screen; the core fills it through
// hooks.cpp. App is the jaal program over it:
//
//   app.cpp        start, update, what each window shows
//   mouse.cpp      clicks, drags, the wheel
//   keys.cpp       keys, keybindings.conf
//   menus.cpp      what each menu item does
//   macmenu.cpp    the same menus in the Mac's menu bar
//   input.cpp      the input box, the other lines of text, questions
//   navigate.cpp   tabs, scrolling, searching
//   goto.cpp       Go To: a tab, a menu item or a command by its name
//   testing.cpp    screenshots and the self test
//   windows/       the Network List, Preferences, the tools, the bouncer

#include "state.hpp"

#include "tools.hpp"

#include "fonts.hpp"
#include "logo.hpp"
#include "network.hpp"
#include "pickers.hpp"
#include "popups.hpp"
#include "windows.hpp"

#include "lists.h"
#include "tray.h"
#ifdef __APPLE__
#include "mac.h"
#endif

#include <kit/spell/spell.hpp>

#include <mayag/backend/tiled.hpp>
#include <mayag/mayag.hpp>

#include <algorithm>
#include <charconv>
#include <list>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <strings.h>
#include <vector>

namespace nx::gui {

using namespace mayag;
using namespace std::chrono_literals;

constexpr std::uint64_t question_window = 1, netlist_window = 2, netedit_window = 3;

/// What the program keeps that the core never sees.
struct Windows {
    bool netlist = false, netedit = false;
    NetworkListState nl;
    std::vector<int> nl_index;          // nl.networks row -> servlist index
    NetworkEditState ne;
    int ne_net = -1;
    Entry& entry = entry_state();
    edit::History history;
    // the input box's undo: what it was, and the caret in it
    std::vector<std::pair<std::string, int>> undo, redo;
    std::pair<std::string, int> undo_now;
    nx_key undo_tab = 0;
    bool undo_typing = false;           // the last change was a letter or two: more of them join it
    std::chrono::steady_clock::time_point undo_at{};
    std::optional<std::pair<bool, std::uint32_t>> mac_look;
    edit::Completion completion;
    std::vector<std::string> cmd_inserts;
    int cmd_word = 0;
    bool cmd_picked = false;            // the arrows chose one of the "/" list
    Vec2 pointer{};
    Vec2 size{};                        // of the window, as it was last drawn: ctx() is only for drawing
    float scale = 1;                    // the screen's pixels in one of its
    enum { none, tab, nick, chat, input, link } popup_for = none;
    nx_key popup_buf = 0;
    std::string popup_text;             // the nick, the link, or the line of chat
    std::string popup_reply;            // the msgid Reply answers
    bool over_chat = false;             // the pointer is on the chat
    bool over_cover = false;            // the pointer is on what covers the chat: Go To, a picture
    bool selecting = false;             // a press on the chat is held
    std::optional<Vec2> drag_past;      // it was dragged over the edge: the chat scrolls until it's back
    float pane_from = 0;
    std::string title;
    int badge = 0;                      // the Dock icon's count
    bool native = false;                // a real window, not a test's
    bool raise = false;                 // asked to the front (the tray, a notification): Wayland's window asks for itself
    float zoom_by = 0;
    bool zoom = false;                  // Ctrl is held on the wheel
    int blinks = 16;                    // left before the caret rests
    // spelling: the platform's checker, and the word a right click was on
    std::unique_ptr<nx::kit::spell::Checker> spell = nx::kit::spell::make_native();
    std::vector<std::string> spell_ignored;
    nx::kit::spell::Range bad_word{-1, -1};
    std::vector<std::string> suggestions;
    bool eat_text = false;              // the key was a shortcut: not what it types too
};
Windows& w();
std::string take(const char* s);
std::vector<std::string> split_lines(const char* s);
std::string join_lines(const std::vector<std::string>& v);

// ── messages ────────────────────────────────────────────────────────────

namespace msg {
struct Blink {};
struct Click { std::uint64_t node; int count; bool right; Vec2 local; Mods mods{}; };
struct Press { std::uint64_t node; int count; bool shift; Vec2 local; };
struct Drag { std::uint64_t node; Vec2 local, travel; };
struct Over { std::uint64_t node; bool in; };
struct Scroll {};                        // the pointer is held past the edge of the chat
struct TrayBlink {};
struct Compose { std::string text; int caret = 0; };      // an input method at work; empty: done
struct Sending {};                       // something said is still on its way
struct Line {};                          // the pointer is on another line of the chat
struct Film {};                          // the viewer's next frame is due
struct MenuPicked {};                    // from the Mac's menu bar
struct Wheel { std::uint64_t node; Vec2 delta; bool zoom = false; };
struct KeyDown { std::uint64_t window; Key key; Mods mods; };
struct Typed { std::uint64_t window; std::string text; };
struct Pasted { std::uint64_t window; std::string text; };
struct Focus { bool on; };
struct Released {};                      // the button came up after a press in the chat
struct CloseTab { std::uint64_t node; };  // a middle click
struct Close { std::uint64_t window; };
}  // namespace msg
using Msg = std::variant<msg::Blink, msg::Click, msg::Press, msg::Drag, msg::Over, msg::Wheel,
                         msg::KeyDown, msg::Typed, msg::Pasted, msg::Focus, msg::Close, msg::Released, msg::CloseTab, msg::Scroll, msg::Sending, msg::TrayBlink, msg::Compose, msg::Line, msg::Film
#ifdef __APPLE__
                         , msg::MenuPicked
#endif
                         >;
using Cmd = mayag::Cmd<Msg, set_title, write_clipboard, read_clipboard, write_primary, read_primary, window_action, set_fullscreen, upload_image, mayag::focus>;

Look look();

// ── the Network List ────────────────────────────────────────────────────
void netlist_fill();
void netlist_open();
int netlist_picked();
void netlist_connect();

#ifdef __APPLE__
void mac_menu_sync();       // make the menu bar again if the menus changed
#endif

void netedit_open(int i);
void netedit_store();
int netedit_rows();
std::string& netedit_cell(int row, int col);

// ── entries ─────────────────────────────────────────────────────────────
std::string* entry_text(std::string_view id, std::size_t i);
const std::vector<float>* entry_xs(std::string_view id, std::size_t i);
void entry_show();
void entry_commit();
void entry_focus(std::string_view id, std::size_t i, bool all);
void entry_changed();
void netedit_edit_cell(int row, int col);

// ── questions ───────────────────────────────────────────────────────────
void answer(bool ok);

// ── the input box ───────────────────────────────────────────────────────
void check_spelling();
void after_edit();
void undo_note();                       // after every message: remember what changed
void undo_step(bool back);
void cmd_insert(int i);
/// Someone named in the chat was clicked: they're chosen in the user list, and their menu opens at the pointer.
void chat_nick_menu(const std::string& nick);
/// Enter, with the "/" list open, takes the row that is lit (else the line is sent).
bool cmd_enter_takes();
void send_line(const std::string& line);
void submit();
void complete();
void paste(std::string_view text);

// ── tabs, scrolling, searching ──────────────────────────────────────────
void reveal_current();
void show_row(int i);
void cycle(int dir);
void scroll_chat(float dy);
void show_chat_line(int i);
void find(int dir);
void ask_find();
void find_close();
void find_sync();                       // look again, when the lines or the question changed
std::string line_msgid(int line);       // the id a reply to that line of the chat needs ("": it can't have one)
void goto_open();
void goto_close();
void goto_type(std::string_view text);

// ── the picture viewer ──────────────────────────────────────────────────
/// A link the viewer is for, if gui_url_preview lets it.
[[nodiscard]] bool is_picture(const std::string& url);
void viewer_open(const std::string& url, bool clicked = false);         // clicked: on its link, so what isn't a picture is the browser's
void uncovered();       // what covered the chat is closed
void viewer_close();
[[nodiscard]] std::optional<std::chrono::milliseconds> viewer_wait();   // until its next frame; nothing: it doesn't move
[[nodiscard]] std::optional<UploadImage> viewer_frame();                // what it shows now
[[nodiscard]] std::optional<UploadImage> viewer_upload();               // the same, if the renderer doesn't have it yet

void set_pref(const char* name, int v);

// ── the tray ────────────────────────────────────────────────────────────
void tray_sync();
[[nodiscard]] bool tray_blinks();
void tray_blink();
void window_show(bool show);
[[nodiscard]] int mentions_waiting();   // what's for you and unread

struct App {
    struct Model { std::uint64_t rev = 0; };    // State is the model; it's the core's too, so it stays put
    using Msg = gui::Msg;
    using Cmd = gui::Cmd;
    using Sub = mayag::Sub<Msg>;
    static Cmd init(Model&);

    template <class M>
    static Cmd update(Model& m, M x) {
        ++m.rev;
        Cmd c = handle(std::move(x));
        State& s = state();
        if (nx_core_done()) return Cmd::quit();
        if (std::exchange(s.open_netlist, false)) netlist_open();
        if (std::exchange(s.open_bouncer, false)) bouncers_open(s.bouncer_from);
        tools_sync();
        if (std::exchange(s.menus_stale, false)) load_menus();
        if (!s.questions.empty() && s.questions.front().kind == Question::line && w().entry.id != "q") entry_focus("q", 0, true);
        s.sync();
        find_sync();
        undo_note();
        if (const int l = chat_line_under(); l != s.win.sess.chat.hover_line) {
            s.win.sess.chat.hover_line = l;
            s.win.sess.chat.can_reply = l >= 0 && !line_msgid(l).empty();
        }
#ifdef __APPLE__
        // what's for you and unread, on the Dock icon: mentions and private messages
        const int waiting = mentions_waiting();
        if (waiting != w().badge && w().native) { w().badge = waiting; nx_mac_badge(waiting); }
        if (w().native) {
            mac_menu_sync();
            if (const std::pair now{s.dark, s.look_rev}; !w().mac_look || w().mac_look->first != now.first || w().mac_look->second != now.second) {
                w().mac_look = now;
                const Rgb c = look().ui.bg.with_alpha(1.0f);
                const auto part = [](float v) { return static_cast<unsigned>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
                nx_mac_look(s.dark, part(c.c0) << 16 | part(c.c1) << 8 | part(c.c2));
            }
        }
#endif
        tray_sync();
        if (auto picture = viewer_upload()) c = Cmd::batch(std::move(c), Cmd{std::move(*picture)});
#if !defined(__APPLE__) && !defined(_WIN32)
        // to the front, with what the click that asked gave us to show for it
        if (std::exchange(w().raise, false)) c = Cmd::batch(std::move(c), Cmd{WindowAction{WindowAction::Kind::activate, nx_window_token_take()}});
#endif
        // a click takes the focus where it lands, but typing is still for the input box: an input method needs to know
        if constexpr (std::is_same_v<M, msg::Press> || std::is_same_v<M, msg::Click> || std::is_same_v<M, msg::Focus>)
            c = Cmd::batch(std::move(c), Cmd{FocusNode{s.win.sess.search_open && s.win.sess.search.focused ? node_id("search", 1) : node_id("input")}});
        if (std::string t = title(); t != w().title) { w().title = t; return Cmd::batch(std::move(c), Cmd{SetTitle{std::move(t)}}); }
        return c;
    }
    static std::string title();
    static void load_menus();

    static Theme theme(const Model&) { return look().theme(); }
    static Node view(const Model&);
    static std::vector<WindowSpec> windows(const Model&);
    static Node window_view(const Model&, std::uint64_t id);
    static Sub subscribe(const Model&);
    static std::vector<Sub> timers();       // what subscribe() has besides the core

    // ── events → messages ───────────────────────────────────────────────
    static std::optional<Msg> on(const Model&, const MouseMove& e) {
        w().pointer = e.position;
        return chat_line_under() != state().win.sess.chat.hover_line ? std::optional<Msg>{msg::Line{}} : std::nullopt;
    }
    /// The line of chat the pointer is on (-1: none).
    static int chat_line_under() { return w().over_chat ? state().win.sess.chat.line_under(w().pointer) : -1; }
    static std::optional<Msg> on(const Model&, const Clicked& c) {
        if (c.button == MouseButton::middle) return msg::CloseTab{c.node};
        if (c.button != MouseButton::left && c.button != MouseButton::right) return std::nullopt;
        return msg::Click{c.node, static_cast<int>(c.count), c.button == MouseButton::right, c.local, c.mods};
    }
    static std::optional<Msg> on(const Model&, const Pressed& p) {
        if (p.button != MouseButton::left) return std::nullopt;
        return msg::Press{p.node, static_cast<int>(p.count), p.mods.shift, p.local};
    }
    static std::optional<Msg> on(const Model&, const Released& e) { (void)e; return w().selecting ? std::optional<Msg>{msg::Released{}} : std::nullopt; }
    static std::optional<Msg> on(const Model&, const Dragged& d) { return msg::Drag{d.node, d.local, {d.travel.x(), d.travel.y()}}; }
    static std::optional<Msg> on(const Model&, const Entered& e) { return msg::Over{e.node, true}; }
    static std::optional<Msg> on(const Model&, const Left& e) { return msg::Over{e.node, false}; }
    static std::optional<Msg> on(const Model&, const ScrollEvent& e) { w().zoom = e.mods.ctrl || e.mods.super; w().pointer = e.position; return std::nullopt; }   // comes first
    static std::optional<Msg> on(const Model&, const Scrolled& s) {
        if (s.momentum && state().win.viewer.open) return std::nullopt;     // it stops zooming when the fingers do
        return msg::Wheel{s.node, s.delta, w().zoom};
    }
    static std::optional<Msg> on(const Model&, const KeyEvent& k) { return msg::KeyDown{0, k.key, k.mods}; }
    static std::optional<Msg> on(const Model&, const TextEvent& t) {
        if (t.text.empty() || t.mods.ctrl || t.mods.super) return std::nullopt;
        return msg::Typed{0, t.text};
    }
    static std::optional<Msg> on(const Model&, const ComposeEvent& c) { return msg::Compose{c.text, static_cast<int>(c.caret)}; }
    static std::optional<Msg> on(const Model&, const ComposeEndEvent&) { return msg::Compose{}; }
    static std::optional<Msg> on(const Model&, const FocusEvent& f) { return msg::Focus{f.focused}; }
    static std::optional<Msg> on(const Model&, const CloseRequest&) { return msg::Close{0}; }
    static std::optional<Msg> on(const Model&, const WindowEvent& e) {
        if (std::holds_alternative<CloseRequest>(e.event)) return msg::Close{e.window};
        if (const auto* v = std::get_if<MouseMove>(&e.event)) child_pointer() = v->position;
        if (const auto* k = std::get_if<KeyEvent>(&e.event)) return msg::KeyDown{e.window, k->key, k->mods};
        if (const auto* t = std::get_if<TextEvent>(&e.event); t && !t->text.empty() && !t->mods.ctrl && !t->mods.super) return msg::Typed{e.window, t->text};
        return std::nullopt;
    }

#ifdef __APPLE__
    static Cmd handle(msg::MenuPicked) { return mac_menu_run(); }
#endif
    static Cmd handle(msg::Blink);
    static Cmd handle(msg::Focus f);
    static Cmd handle(msg::Close c);
    static void dismiss() { nav::close_popup(state().win); nav::close_menus(state().win); }

    // ── the pointer ─────────────────────────────────────────────────────
    static ScrollState* bar(std::uint64_t node, ScrollPart& part);
    static bool entry_at(std::uint64_t node, std::string& id, std::size_t& i);
    static Cmd handle(msg::Press p);
    static Cmd handle(msg::Drag d);
    static Cmd handle(msg::Released);
    static Cmd handle(msg::Scroll);
    static Cmd handle(msg::Sending);
    static Cmd handle(msg::TrayBlink);
    static Cmd handle(msg::Compose);
    static bool find_key(const msg::KeyDown& k, Cmd& out);
    static Cmd handle(msg::CloseTab c);
    static void zoom(int dir);
    static Cmd handle(msg::Wheel e);
    static std::optional<std::pair<nav::Area, int>> menu_area(std::uint64_t node);
    static Cmd handle(msg::Over o);
    static Cmd handle(msg::Line) { return {}; }     // update() finds it
    static Cmd handle(msg::Film);
    static Cmd viewer_click(const msg::Click& c);
    static void viewer_press();
    static void viewer_drag(const msg::Drag& d);
    static void viewer_wheel(const msg::Wheel& e);
    static void viewer_type(std::string_view t);
    static Cmd viewer_key(const msg::KeyDown& k);
    static Cmd right_click(const msg::Click& c);
    static std::vector<MenuEntry> nick_popup();
    static Cmd handle(msg::Click c);
    static void netlist_click(const msg::Click& c);

    // ── menus ───────────────────────────────────────────────────────────
    static Cmd copy_chat();
    static Cmd paste_from_clipboard(std::uint64_t window);
    static void run(const char* cmd) { nx_core_command(state().cur, cmd); }
    static std::optional<Tool> menu_tool(std::string_view l);
    static Cmd action(const std::string& l, int top = -1);
    static Cmd menu_action(const MenuEntry& e, int top);
    static Cmd popup_action(const MenuEntry& e);
#ifdef __APPLE__
    static Cmd mac_menu_run();      // what was picked in the menu bar
#endif

    // ── the keyboard ────────────────────────────────────────────────────
    static Cmd handle(msg::Typed t);
    static Cmd handle(msg::Pasted p);
    static bool edit_key(InputState& in, const msg::KeyDown& k, bool& changed);
    static Cmd window_key(const msg::KeyDown& k);
    static Cmd goto_key(const msg::KeyDown& k);
    static Cmd goto_pick(int i);
    static std::string key_name(Key k);
    static bool binding(const msg::KeyDown& k, Cmd& out);
    static void move_tab(int dir);
    static void move_family(int dir);
    static Cmd handle(msg::KeyDown k);
};

std::shared_ptr<typo::FontStack> fonts();

}  // namespace nx::gui
