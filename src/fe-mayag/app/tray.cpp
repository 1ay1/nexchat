// SPDX-License-Identifier: MIT
// tray.cpp: the icon in the panel, the menu bar or the notification area. What
// it says, its menu, and hiding the window behind it.

#include "app.hpp"

#include "tray.h"
#include "tray_icons.hpp"

namespace nx::gui {

namespace {

enum { SHOW = 1, AWAY, BACK, ON_CHANNEL, ON_PRIVATE, ON_MENTION, QUIET, NETWORKS, SETTINGS, QUIT, TAB = 100 };

struct Tray {
    bool on = false;
    int state = NX_TRAY_QUIET, count = 0;
    bool lit = true;                    // blinking: this half shows it
    std::string tip;
    std::vector<nx_tray_item> items;
    std::list<std::string> labels;
    std::vector<nx_key> tabs;           // what TAB + i goes to
    std::vector<int> picked;            // for the program's next turn: not from inside the menu
} tray;

struct News { nx_key key; int unread, mentions; };

/// Where something waits to be read, mentions first.
std::vector<News> news() {
    std::vector<News> out;
    for (const nx_key k : state().sorted()) {
        const Buffer& b = *state().bufs.at(k);
        const int unread = b.unread + b.missed, mentions = b.mentions + b.missed_mentions;
        if (unread > 0 || mentions > 0) out.push_back({k, unread, mentions});
    }
    std::ranges::stable_sort(out, [](const News& a, const News& b) { return (a.mentions > 0) > (b.mentions > 0); });
    return out;
}
std::string counted(int n, const char* one, const char* many) { return std::to_string(n) + ' ' + (n == 1 ? one : many); }

void all_servers(const char* command) {
    nx_core_command(state().cur, (std::string{"ALLSERV "} + command).c_str());
}
void toggle(const char* name) { set_pref(name, pref(name) == 0); }

}  // namespace

int mentions_waiting() {
    int n = 0;
    for (const auto& [k, b] : state().bufs)
        n += b->kind == ChanKind::dialog ? std::max(b->unread + b->missed, b->mentions + b->missed_mentions) : b->mentions + b->missed_mentions;
    return n;
}

void window_show(bool show) {
#if !defined(__APPLE__) && !defined(_WIN32)
    // nothing hides here, but shown means in front: the window asks (app.hpp)
    if (show && w().native) w().raise = true;
#endif
    if (!w().native || (!show && nx_window_can_hide() == 0)) return;
    const bool was = nx_window_hidden() == 0;
    nx_window_show(show);
    if (was != show && pref("gui_tray_away") != 0) all_servers(show ? "back" : "away");
}

bool tray_blinks() {
#ifdef __APPLE__
    return false;       // nothing in the menu bar does
#else
    return tray.on && tray.state != NX_TRAY_QUIET && pref("gui_tray_blink") != 0;
#endif
}
void tray_blink() {
    tray.lit = !tray.lit;
    nx_tray_set(tray.lit ? tray.state : NX_TRAY_QUIET, tray.count, tray.tip.c_str());
}

/// After every message: the icon for what's waiting now.
void tray_sync() {
    if (!w().native) return;
    if (const bool want = pref("gui_tray") != 0; want != tray.on) {
        if (want) tray.on = nx_tray_new() != 0;
        else { nx_tray_free(); tray = {}; }
        if (want && !tray.on) return;
        tray.tip.clear();
    }
    for (const int id : std::exchange(tray.picked, {})) {
        State& s = state();
        switch (id) {
            case SHOW: window_show(nx_window_hidden() != 0); break;
            case AWAY: all_servers("away"); break;
            case BACK: all_servers("back"); break;
            case ON_CHANNEL: toggle("input_tray_chans"); break;
            case ON_PRIVATE: toggle("input_tray_priv"); break;
            case ON_MENTION: toggle("input_tray_hilight"); break;
            case QUIET: s.quiet = !s.quiet; break;
            case NETWORKS: window_show(true); s.open_netlist = true; break;
            case SETTINGS: window_show(true); tool_open(Tool::prefs); break;
            case QUIT: nx_core_quit(); break;
            default:
                if (const auto i = static_cast<std::size_t>(id - TAB); i < tray.tabs.size() && s.buf(tray.tabs[i]) != nullptr) {
                    s.show(tray.tabs[i], true);
                    window_show(true);
                }
        }
        s.stale = true;
        nx_loop_wake();
    }
    if (!tray.on) return;
    int to = NX_TRAY_QUIET, count = 0, total = 0;
    const auto waiting = news();
    for (const News& n : waiting) {
        const bool query = state().bufs.at(n.key)->kind == ChanKind::dialog;
        if (n.mentions > 0 && pref("input_tray_hilight") != 0) to = NX_TRAY_HILIGHT;
        else if (query && pref("input_tray_priv") != 0) to = NX_TRAY_HILIGHT;
        else if (!query && n.unread > 0 && pref("input_tray_chans") != 0) to = std::max(to, static_cast<int>(NX_TRAY_MESSAGE));
        total += n.unread;
    }
    count = mentions_waiting();
    std::string tip;
    if (total > 0) {
        tip = counted(total, "new message", "new messages") + " in " + state().bufs.at(waiting.front().key)->name;
        if (waiting.size() > 1) tip += " and " + counted(static_cast<int>(waiting.size()) - 1, "other", "others");
    } else {
        int nets = 0, chans = 0;
        for (const auto& [k, n] : state().nets) nets += n.connected;
        for (const auto& [k, b] : state().bufs) chans += b->kind == ChanKind::channel && b->joined;
        tip = nets == 0 ? "Not connected" : "Connected to " + counted(nets, "network", "networks") + " and " + counted(chans, "channel", "channels");
    }
    tip += " - nexchat";
    if (to == tray.state && count == tray.count && tip == tray.tip) return;
    tray.state = to;
    tray.count = count;
    tray.tip = std::move(tip);
    tray.lit = true;
    nx_tray_set(to, count, tray.tip.c_str());
}

extern "C" {

const nx_tray_item* nx_tray_items(int* n) {
    State& s = state();
    tray.items.clear();
    tray.labels.clear();
    tray.tabs.clear();
    const auto add = [&](std::string label, int id, int depth = 0, int on = -1, bool off = false) {
        tray.labels.push_back(std::move(label));
        tray.items.push_back({tray.labels.back().c_str(), id, depth, on, off});
    };
    const auto line = [&] { tray.items.push_back({nullptr, 0, 0, -1, 0}); };

    if (nx_window_can_hide() != 0) add(nx_window_hidden() != 0 ? "Show Window" : "Hide Window", SHOW);
    else add("nexchat", 0, 0, -1, true);
    line();
    const auto waiting = news();
    if (waiting.empty()) add("No new messages", 0, 0, -1, true);
    for (std::size_t i = 0; i < waiting.size() && i < 9; ++i) {
        const News& x = waiting[i];
        const Buffer& b = *s.bufs.at(x.key);
        tray.tabs.push_back(x.key);
        add(b.name + "  \u2013  " + (x.mentions > 0 ? counted(x.mentions, "mention", "mentions") : std::to_string(x.unread) + " new"), TAB + static_cast<int>(i));
    }
    if (waiting.size() > 9) add("and " + std::to_string(waiting.size() - 9) + " more", SHOW);
    line();
    int away = 0, here = 0;
    for (const auto& [k, x] : s.nets) if (x.connected) ++(x.away ? away : here);
    add("Change Status", 0, 0, -1, away + here == 0);
    add("Away", AWAY, 1, away > 0 && here == 0);
    add("Back", BACK, 1, here > 0 && away == 0);
    add("Pause Notifications", QUIET, 0, s.quiet);
#ifdef __APPLE__
    add("Light Up For", 0);
#else
    add("Blink On", 0);
#endif
    add("Channel Messages", ON_CHANNEL, 1, pref("input_tray_chans") != 0);
    add("Private Messages", ON_PRIVATE, 1, pref("input_tray_priv") != 0);
    add("Mentions", ON_MENTION, 1, pref("input_tray_hilight") != 0);
    line();
    add("Network List\u2026", NETWORKS);
    add("Preferences\u2026", SETTINGS);
    line();
    add("Quit nexchat", QUIT);
    *n = static_cast<int>(tray.items.size());
    return tray.items.data();
}
void nx_tray_picked(int id) {
    if (id == 0) return;
    tray.picked.push_back(id);
    nx_loop_wake();
}
int nx_tray_quiet(void) { return state().quiet; }
void nx_tray_clicked(void) { nx_tray_picked(SHOW); }

/// nexchat's icon; an envelope on it for messages, a ! for you.
const unsigned char* nx_tray_pixels(int which, int* size) {
    static constexpr int px = 48;
    static const imageio::DecodedImage icons[] = {
        nx::kit::ui::tray_icon({}, px),
        nx::kit::ui::tray_icon(nx::kit::ui::tray_envelope, px),
        nx::kit::ui::tray_icon(nx::kit::ui::tray_exclamation, px),
    };
    *size = px;
    return icons[which].rgba.data();
}

void nx_ui_window(int show) { window_show(show != 0); }
int nx_ui_hidden(void) { return w().native && nx_window_hidden() != 0; }

}  // extern "C"

}  // namespace nx::gui
