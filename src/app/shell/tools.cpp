// SPDX-License-Identifier: MIT
// keybindings.conf, replace.conf, and the menu items of /menu.
#include <algorithm>
#include <array>
#include <cstring>
#include <ctime>
#include <utility>

#include "shell.hpp"

namespace nx::app {
namespace {

bool same(std::string_view a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::ascii); }

/// In bridge.h's order; the names are the file's.
constexpr std::array<std::string_view, 15> key_actions{
    "Run Command", "Change Page", "Insert in Buffer", "Scroll Page", "Set Buffer", "Last Command", "Next Command",
    "Complete nick/command", "Change Selected Nick", "Check For Replace", "Move front tab left", "Move front tab right",
    "Move tab family left", "Move tab family right", "Push input line into history"};


/// <Primary><Shift>Page_Up
std::optional<Shell::Key> parse_accel(std::string_view accel) {
    Shell::Key k;
    while (accel.starts_with('<')) {
        const auto end = accel.find('>');
        if (end == accel.npos) return {};
        const auto mod = accel.substr(1, end - 1);
        const auto is = [&](std::initializer_list<std::string_view> names) { return std::ranges::any_of(names, [&](auto n) { return same(mod, n); }); };
        if (is({"Primary", "Control", "Ctrl", "Ctl", "Meta", "Super"})) k.mods |= NX_KMOD_CTRL;
        else if (is({"Alt", "Mod1"})) k.mods |= NX_KMOD_ALT;
        else if (is({"Shift", "Shft"})) k.mods |= NX_KMOD_SHIFT;
        else return {};   // one nothing here sends
        accel.remove_prefix(end + 1);
    }
    if (accel.empty()) return {};
    k.key = accel;
    return k;
}

/// What the keys do for who has no keybindings.conf (docs/keys.md).
struct DefaultKey { std::string_view accel, action, d1{}, d2{}; };
constexpr DefaultKey default_keys[] = {
    {"<Primary>Page_Up", "Change Page", "-1", "Relative"}, {"<Primary>Page_Down", "Change Page", "1", "Relative"},
    {"<Alt>1", "Change Page", "1"}, {"<Alt>2", "Change Page", "2"}, {"<Alt>3", "Change Page", "3"}, {"<Alt>4", "Change Page", "4"},
    {"<Alt>5", "Change Page", "5"}, {"<Alt>6", "Change Page", "6"}, {"<Alt>7", "Change Page", "7"}, {"<Alt>8", "Change Page", "8"},
    {"<Alt>9", "Change Page", "9"}, {"<Alt>grave", "Change Page", "auto"},
    {"<Primary>b", "Insert in Buffer", "\x02"}, {"<Primary>i", "Insert in Buffer", "\x1d"}, {"<Primary>u", "Insert in Buffer", "\x1f"},
    {"<Primary>k", "Insert in Buffer", "\x03"}, {"<Primary>r", "Insert in Buffer", "\x16"}, {"<Primary>o", "Insert in Buffer", "\x0f"},
    {"Page_Up", "Scroll Page", "Up"}, {"Page_Down", "Scroll Page", "Down"}, {"<Shift>Up", "Scroll Page", "-1"},
    {"<Shift>Down", "Scroll Page", "+1"}, {"<Primary>Home", "Scroll Page", "Top"}, {"<Primary>End", "Scroll Page", "Bottom"},
    {"<Shift>Page_Up", "Change Selected Nick", "Up"}, {"<Shift>Page_Down", "Change Selected Nick"},
    {"Up", "Last Command"}, {"Down", "Next Command"},
    {"Tab", "Complete nick/command"}, {"<Shift>ISO_Left_Tab", "Complete nick/command", "Previous"}, {"<Primary>Tab", "Complete nick/command", "Up"},
    {"space", "Check For Replace"}, {"Return", "Check For Replace"}, {"KP_Enter", "Check For Replace"},
    {"<Alt>Left", "Move front tab left"}, {"<Alt>Right", "Move front tab right"},
    {"<Primary><Shift>Page_Up", "Move tab family left"}, {"<Primary><Shift>Page_Down", "Move tab family right"},
    {"F9", "Run Command", "/GUI MENU TOGGLE"},
};

}  // namespace

// ACCEL=<Primary>Page_Up, the action's name, then D1 and D2: ":value", or "!" for none
void load_keys(std::string_view text) {
    auto& keys = shell().keys;
    keys.clear();
    std::vector<std::string_view> four;
    const auto take = [&] {
        const auto lines = std::exchange(four, {});
        if (lines.size() < 2) return;
        auto k = parse_accel(lines[0].substr(6));
        const auto action = std::ranges::find(key_actions, lines[1]);
        if (!k || action == key_actions.end()) return;
        k->action = static_cast<int>(action - key_actions.begin());
        for (const auto line : lines) {
            if (line.starts_with("D1:")) k->d1 = line.substr(3), k->has1 = true;
            if (line.starts_with("D2:")) k->d2 = line.substr(3), k->has2 = true;
        }
        keys.push_back(std::move(*k));
    };
    while (!text.empty()) {
        auto line = client::next_item(text, '\n');
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (line.starts_with("ACCEL=")) take();
        if (line.starts_with("ACCEL=") || (!four.empty() && !line.empty())) four.push_back(line);
    }
    take();
}

}  // namespace nx::app

using nx::app::shell;

extern "C" {

int  nx_core_keybind_count(void) { return static_cast<int>(shell().keys.size()); }
void nx_core_keybind_get(int i, nx_keybind* out) {
    const auto& k = shell().keys[static_cast<std::size_t>(i)];
    *out = {k.key.c_str(), k.mods, k.action, k.has1 ? k.d1.c_str() : nullptr, k.has2 ? k.d2.c_str() : nullptr};
}

// the window's: it has no keys of its own to fall back on
void nx_core_keybinds_default(void) {
    using namespace nx::app;
    auto& s = shell();
    if (!s.keys.empty()) return;
    for (const auto& d : default_keys) {
        auto k = *parse_accel(d.accel);
        k.action = static_cast<int>(std::ranges::find(key_actions, d.action) - key_actions.begin());
        k.d1 = d.d1, k.has1 = !d.d1.empty();
        k.d2 = d.d2, k.has2 = !d.d2.empty();
        s.keys.push_back(std::move(k));
    }
}
const char* nx_core_key_action_name(int i) {
    return i >= 0 && static_cast<std::size_t>(i) < nx::app::key_actions.size() ? nx::app::key_actions[static_cast<std::size_t>(i)].data() : nullptr;
}
int nx_core_keybind_valid(const char* accel, const char* action) {
    return nx::app::parse_accel(accel ? accel : "") && std::ranges::contains(nx::app::key_actions, std::string_view{action ? action : ""});
}

char* nx_core_replace(const char* text) {
    const std::string_view line = text ? text : "";
    const auto from = line.rfind(' ') + 1;       // npos + 1 is the start
    for (const auto& [name, with] : shell().lists[NX_LIST_REPLACE])
        if (!name.empty() && line.substr(from) == name) return ::strdup((std::string{line.substr(0, from)} + with).c_str());
    return nullptr;
}

int nx_core_plugin_menu_get(int i, const char** path, const char** cmd, int* state, int* enabled) {
    const auto& items = shell().menu;
    if (i < 0 || static_cast<std::size_t>(i) >= items.size()) return 0;
    const auto& item = items[static_cast<std::size_t>(i)];
    *path = item.path.c_str(), *cmd = item.command.c_str(), *state = item.state, *enabled = item.enabled;
    return 1;
}
void nx_core_plugin_menu_run(nx_key buf, int i) {
    auto& items = shell().menu;
    if (i < 0 || static_cast<std::size_t>(i) >= items.size()) return;
    auto& item = items[static_cast<std::size_t>(i)];
    if (item.state >= 0) item.state = !item.state;
    const auto& command = item.state == 0 ? item.off : item.command;
    if (!command.empty()) shell().input(nx::app::tab_of(buf), "/" + command);
}

}  // extern "C"
