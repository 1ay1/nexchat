// SPDX-License-Identifier: MIT
#pragma once
// tools.hpp: the windows of HexChat's Settings and Window menus
//
// Most are a list and a row of buttons, so they share one ToolWin and are
// told apart by their Tool. Preferences, the Character Chart, About and the
// Bouncers window draw themselves.

#include "state.hpp"

#include "listview.hpp"

#include <mayag/mayag.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nx::gui {

enum class Tool : int {
    channels, bans, transfers, direct_chat, friends, ignores, plugins, rawlog, urls, mentions,
    replace, ctcp, dlgbuttons, urlhandlers, commands, buttons, popup, usermenu,   // lists.h's NX_LIST_* order
    events, keys, chart, prefs, bouncers, about,
    count
};

struct ToolWin {
    bool open = false;
    ListState ls;
    ScrollState scroll{};
    std::vector<nx_key> ids;            // of the rows, where they have one
    std::vector<float> xs, find_xs;     // caret positions, written by the view
    std::string find;                   // the filter
    nx_key target = 0;                  // the network or tab it's about
    int flags = 0;                      // the Ban List's kinds
    unsigned seen = ~0u;
    bool stale = true, busy = false;
};
[[nodiscard]] ToolWin& tool(Tool t);

/// The one-line entry with the caret, whichever window it's in.
struct Entry {
    std::string id;
    std::size_t i = 0;
    InputState in;
    [[nodiscard]] bool is(std::string_view n, std::size_t k = 0) const { return id == n && i == k; }
};
[[nodiscard]] Entry& entry_state();
/// EntryOpts for entry (id, i): with the caret and selection if it has them.
[[nodiscard]] EntryOpts entry_opts(std::string_view id, std::size_t i, std::vector<float>* xs, bool password = false);
void entry_focus(std::string_view id, std::size_t i = 0, bool all = false);     // app.cpp
void entry_commit();                                                            // app.cpp

struct ToolClick { std::uint64_t node; int count; bool extend, toggle; Vec2 local{}; };

// ── pickers.cpp: a dropdown or the colour picker, open over a window ────

struct Drop {
    std::uint64_t window = 0;
    std::vector<std::string> choices;
    std::string chosen;
    Vec2 at{};                          // the top left of what opened it
    float width = 200;
    std::function<void(int)> pick;
    int hover = -1;                     // where the keys are, among those shown
    ScrollState scroll{};
    bool search = false;
    std::string query;
    std::vector<float> xs;
    std::vector<mayag::FontFamily> fonts;       // the font picker's: each name in its own
};
[[nodiscard]] std::optional<Drop>& drop();
/// the pointer, in the child window it's over
[[nodiscard]] Vec2& child_pointer();
/// The top left corner of what was clicked, in its window.
[[nodiscard]] Vec2 anchor_of(const ToolClick& c);
/// What choosing `choice` in the Preferences menu for `conf` sets it to (-1: no such choice).
[[nodiscard]] int prefs_menu_value(std::string_view conf, std::string_view choice);
void open_drop(std::uint64_t window, Vec2 at, float width, std::vector<std::string> choices, std::string chosen, std::function<void(int)> pick);
void open_font_picker(std::uint64_t window, Vec2 at, float width, std::vector<std::string> families, std::string chosen, std::function<void(int)> pick);
void open_color_picker(std::uint64_t window, Vec2 at, int slot, std::string title, Rgb now);
void pickers_close(std::uint64_t window);
[[nodiscard]] bool picker_open(std::uint64_t window);
/// The colour being chosen, shown everywhere before it's kept: slot, rgb (-1: the theme's).
[[nodiscard]] std::optional<std::pair<int, int>>& color_preview();
[[nodiscard]] Palette look_palette();       // app.cpp: the colours as they are now
[[nodiscard]] mayag::Node with_pickers(const Ui& u, std::uint64_t window, mayag::Node body);
bool pickers_click(const ToolClick& c);
bool pickers_slide(std::uint64_t node, Vec2 local);
bool pickers_key(std::uint64_t window, mayag::Key k);
bool pickers_type(std::uint64_t window, std::string_view text);
[[nodiscard]] ScrollState* pickers_scroll(std::uint64_t node);
[[nodiscard]] std::string* pickers_entry_text(std::string_view id);
[[nodiscard]] std::vector<float>* pickers_entry_xs(std::string_view id);
void pickers_entry_changed(std::string_view id);

inline void ask(std::string title, std::string value, std::function<void(bool, const std::string&)> then) {
    state().questions.push_back({.kind = Question::line, .text = std::move(title), .value = std::move(value), .then = std::move(then)});
}
/// Ask for a file (flags: NX_FILE_*), with the system's chooser where there is
/// one. value: a path to start from, or just a name to save as.
void ask_file(std::string title, std::string value, int flags, std::function<void(bool, const std::string&)> then);    // input.cpp
inline void confirm(std::string text, std::function<void()> yes) {
    state().questions.push_back({.kind = Question::yes_no, .text = std::move(text),
                                 .then = [yes = std::move(yes)](bool ok, const std::string&) { if (ok) yes(); }});
}
inline void tell(std::string text) { state().questions.push_back({.kind = Question::message, .text = std::move(text)}); }

[[nodiscard]] inline int which(std::uint64_t node, std::string_view id, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (node == node_id(id, i)) return static_cast<int>(i);
    return -1;
}

inline constexpr std::uint64_t tool_window_base = 100;
[[nodiscard]] inline std::uint64_t window_of(Tool t) { return tool_window_base + static_cast<std::uint64_t>(t); }
[[nodiscard]] std::optional<Tool> tool_of(std::uint64_t window);
[[nodiscard]] std::string tool_id(Tool t, std::string_view part);    // "t4-list"

/// popup.conf or usermenu.conf (NX_LIST_*) as a menu: SUB, ENDSUB, SEP and
/// TOGGLE lines, HexChat's way. Each entry's cmd is what it runs.
[[nodiscard]] std::vector<MenuEntry> conf_menu(int list);

void tool_open(Tool t);
void tool_close(Tool t);
void tools_sync();                      // refill the open ones whose data moved
void tool_windows(std::vector<mayag::WindowSpec>& out);
[[nodiscard]] mayag::Node tool_view(const Ui& u, Tool t);

/// false: not a node of a tool window. copy: text for the clipboard.
bool tool_click(const ToolClick& c, std::string& copy);
/// A press on, or a drag of, something that slides.
bool tool_slide(std::uint64_t node, Vec2 local);
/// Return or a shortcut in a tool window; false: not handled.
bool tool_key(Tool t, mayag::Key k, mayag::Mods m);
[[nodiscard]] ScrollState* tool_scroll(std::uint64_t node);           // the wheel
[[nodiscard]] ScrollState* tool_bar(std::uint64_t node, ScrollPart& part);

// the entries in tool windows
[[nodiscard]] bool tool_entry_at(std::uint64_t node, std::string& id, std::size_t& i);
[[nodiscard]] std::string* tool_entry_text(std::string_view id, std::size_t i);
[[nodiscard]] std::vector<float>* tool_entry_xs(std::string_view id, std::size_t i);
void tool_entry_changed(std::string_view id, std::size_t i);
void tool_entry_show();                 // the caret, into the cells being edited
void tool_entry_commit();

// prefs.cpp
[[nodiscard]] mayag::Node prefs_view(const Ui& u);
bool prefs_click(const ToolClick& c);
bool prefs_slide(std::uint64_t node, Vec2 local);
bool prefs_key(mayag::Key k, mayag::Mods m);
[[nodiscard]] std::string prefs_find_id();  // the search Ctrl+F is for
[[nodiscard]] ScrollState* prefs_scroll(std::uint64_t node);
[[nodiscard]] ScrollState* prefs_bar(std::uint64_t node, ScrollPart& part);
[[nodiscard]] bool prefs_entry_at(std::uint64_t node, std::string& id, std::size_t& i);
[[nodiscard]] std::string* prefs_entry_text(std::string_view id, std::size_t i);
[[nodiscard]] std::vector<float>* prefs_entry_xs(std::string_view id, std::size_t i);
void prefs_entry_changed(std::string_view id, std::size_t i);
void prefs_open();
void prefs_page(std::string_view name);     // for screenshots and tests
void prefs_find(std::string_view text);     // the same
[[nodiscard]] int pref_index(std::string_view conf);    // node "pref" i of a hexchat.conf name; -1: none

// bouncers.cpp
[[nodiscard]] mayag::Node bouncers_view(const Ui& u);
bool bouncers_click(const ToolClick& c, std::string& copy);
bool bouncers_key(mayag::Key k, mayag::Mods m);
[[nodiscard]] ScrollState* bouncers_scroll(std::uint64_t node);
[[nodiscard]] ScrollState* bouncers_bar(std::uint64_t node, ScrollPart& part);
[[nodiscard]] bool bouncers_entry_at(std::uint64_t node, std::string& id, std::size_t& i);
[[nodiscard]] std::string* bouncers_entry_text(std::string_view id, std::size_t i);
[[nodiscard]] std::vector<float>* bouncers_entry_xs(std::string_view id, std::size_t i);
void bouncers_entry_changed(std::size_t i);
[[nodiscard]] bool bouncers_password(const Entry& e);     // is it one of its passwords?
void bouncers_open(int from);
void bouncers_sync();

}  // namespace nx::gui
