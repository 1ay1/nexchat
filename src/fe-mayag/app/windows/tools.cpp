// SPDX-License-Identifier: MIT
// tools.cpp: the list windows of the Settings and Window menus (tools.hpp)

#include "tools.hpp"

#include "utility.hpp"
#include "windows.hpp"
#include "pickers.hpp"

#include "lists.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>

namespace nx::gui {

using namespace mayag;

ToolWin& tool(Tool t) {
    static std::array<ToolWin, static_cast<std::size_t>(Tool::count)> all;
    return all[static_cast<std::size_t>(t)];
}
Entry& entry_state() { static Entry e; return e; }
std::optional<Drop>& drop() { static std::optional<Drop> d; return d; }
Vec2& child_pointer() { static Vec2 p; return p; }

EntryOpts entry_opts(std::string_view id, std::size_t i, std::vector<float>* xs, bool password) {
    const Entry& e = entry_state();
    EntryOpts o{.password = password, .xs = xs};
    if (e.is(id, i)) {
        o.focused = true;
        o.caret = e.in.caret;
        if (e.in.has_selection()) { o.sel_from = e.in.sel_anchor; o.sel_to = e.in.caret_at(); }
    }
    return o;
}

namespace {

struct Spec {
    std::string_view title;
    Vec2 size;
    std::vector<Column> cols;
    std::vector<std::string> buttons;
    std::string_view find{};        // the filter's label; empty: no filter
    std::vector<int> right{};       // the buttons on the right, the last what the window is for
    std::string_view empty{}, hint{};       // what a list with nothing in it says
};

const Spec& spec(Tool t) {
    static const auto all = [] {
        std::array<Spec, static_cast<std::size_t>(Tool::count)> s;
        const auto set = [&](Tool k, Spec v) { s[static_cast<std::size_t>(k)] = std::move(v); };
        const std::vector<Column> name_cmd{{"Name", 150}, {"Command", 0, true}};
        const std::vector<std::string> edit{"_Add", "_Delete", "Move _Up", "Move Dow_n", "_Cancel", "_Save"};
        set(Tool::channels, {"Channel List", {640, 480}, {{"Channel", 170}, {"Users", 70, false, true}, {"Topic", 0, true}},
                             {"_Refresh", "_Join Channel", "_Copy Name", "Save _List\u2026"}, "Find a channel or topic", {1},
                             "No channels listed", "Refresh asks the server for its list. On a big network it takes a while."});
        set(Tool::bans, {"Ban List", {700, 300}, {{"Type", 80}, {"Mask", 0, true}, {"From", 130}, {"Date", 170}},
                         {"_Remove", "Cr_op", "_Clear", "Re_fresh"}, {}, {3}, "Nobody is banned", "Bans, exempts, invites and quiets of this channel are listed here."});
        set(Tool::transfers, {"File Transfers", {700, 280}, {{"Status", 90}, {"File", 0, true}, {"Size", 80, false, true},
                              {"Position", 80, false, true}, {"%", 45, false, true}, {"KB/s", 60, false, true}, {"ETA", 70, false, true}, {"Nick", 100}},
                              {"_Abort", "A_ccept", "_Resume", "C_lear"}, {}, {2, 1}, "No file transfers", "To send a file, right-click a nick name and choose Send a File."});
        set(Tool::direct_chat, {"DCC Chat List", {550, 180}, {{"Status", 90}, {"Nick", 0, true}, {"Received", 90, false, true}, {"Sent", 90, false, true}},
                                {"_Abort", "A_ccept"}, {}, {1}, "No direct chats", "/dcc chat nick starts one, without a server between you."});
        set(Tool::friends, {"Friends List", {480, 300}, {{"Name", 0, true}, {"Status", 80}, {"Network", 100}, {"Last Seen", 110}},
                            {"_Add\u2026", "_Remove", "_Open Dialog"}, {}, {2}, "No friends yet", "Add someone and nexchat says when they come and go."});
        set(Tool::ignores, {"Ignore List", {700, 300}, {{"Mask", 0, true}, {"Channel", 70, false, false, true}, {"Private", 70, false, false, true},
                            {"Notice", 70, false, false, true}, {"CTCP", 60, false, false, true}, {"DCC", 60, false, false, true},
                            {"Invite", 60, false, false, true}, {"Unignore", 76, false, false, true}}, {"_Add\u2026", "_Delete", "_Clear"}, {}, {0},
                            "Nobody is ignored", "Add a mask like nick!*@*, then choose what to hide."});
        set(Tool::plugins, {"Plugins and Scripts", {700, 300}, {{"Name", 140}, {"Version", 70}, {"File", 140}, {"Description", 0, true}},
                            {"_Load\u2026", "_Unload", "_Reload"}, {}, {0}, "Nothing loaded", "Load a plugin or a script. Those in the addons folder load by themselves."});
        set(Tool::rawlog, {"Raw Log", {680, 380}, {{"", 0, true}}, {"_Clear", "_Save As\u2026"}, "Find in the log", {1}, "Nothing yet", "What nexchat and the server say to each other, line by line."});
        set(Tool::urls, {"URL Grabber", {560, 340}, {{"URL", 0, true}}, {"_Open", "_Copy", "Cl_ear", "_Save As\u2026"}, "Find a link", {1, 0}, "No links yet", "Links people post are collected here, the newest first."});
        set(Tool::mentions, {"Mentions", {680, 360}, {{"When", 110}, {"Where", 140}, {"Who", 110}, {"Message", 0, true}}, {"_Show", "_Clear"}, "Find a mention", {0},
                             "No mentions", "Messages with your nick name, or a word you highlight, are kept here."});
        constexpr std::string_view none = "Nothing here yet", add = "Add makes a row; double-click a cell to change it.";
        const std::vector<int> ends{4, 5};
        set(Tool::replace, {"Auto Replace", {560, 360}, {{"Text", 150}, {"Replace with", 0, true}}, edit, {}, ends, none, add});
        set(Tool::ctcp, {"CTCP Replies", {560, 360}, name_cmd, edit, {}, ends, none, add});
        set(Tool::dlgbuttons, {"Dialog Buttons", {560, 360}, name_cmd, edit, {}, ends, none, add});
        set(Tool::urlhandlers, {"URL Handlers", {560, 360}, name_cmd, edit, {}, ends, none, add});
        set(Tool::commands, {"User Defined Commands", {560, 360}, name_cmd, edit, {}, ends, none, add});
        set(Tool::buttons, {"User List Buttons", {560, 360}, name_cmd, edit, {}, ends, none, add});
        set(Tool::popup, {"User List Popup Menu", {560, 420}, name_cmd, edit, {}, ends, none, add});
        set(Tool::usermenu, {"Usermenu", {560, 360}, name_cmd, edit, {}, ends, none, add});
        set(Tool::events, {"Edit Events", {720, 520}, {{"Event", 200}, {"Text", 0, true}}, {"_Cancel", "_Save"}, "Find an event", {0, 1}});
        set(Tool::keys, {"Keyboard Shortcuts", {720, 460}, {{"Key", 170}, {"Action", 180}, {"Data 1", 0, true}, {"Data 2", 100}}, edit, {}, ends, none, add});
        set(Tool::chart, {"Character Chart", char_chart_size, {}, {}});
        set(Tool::prefs, {"Preferences", {860, 620}, {}, {}});
        set(Tool::bouncers, {"Bouncer", {480, 400}, {}, {}});
        set(Tool::about, {"About", {420, 470}, {}, {}});
        return s;
    }();
    return all[static_cast<std::size_t>(t)];
}

bool is_list(Tool t) { return t < Tool::chart; }

/// The smallest a window may be: where its columns and its buttons still fit.
Vec2 least_size(Tool t) {
    if (t == Tool::prefs) return {660, 500};
    if (t == Tool::bouncers) return {400, 385};
    const Spec& s = spec(t);
    if (!is_list(t)) return s.size;
    float cols = 44, buttons = 24;      // the window's padding, the frame and a scrollbar
    for (const Column& c : s.cols) cols += (c.expand ? 110.0f : c.width) + 1;
    for (const std::string& b : s.buttons) buttons += std::max(74.0f, 8.0f * static_cast<float>(b.size()) + 28) + 7;
    return {std::min(std::max(cols, buttons), s.size.x), std::min(220.0f, s.size.y)};
}

std::string lower(std::string s);

/// Keys named for the character on them.
constexpr std::pair<std::string_view, std::string_view> key_signs[] = {
    {"grave", "`"}, {"minus", "-"}, {"plus", "+"}, {"equal", "="}, {"comma", ","}, {"period", "."}, {"slash", "/"},
    {"backslash", "\\"}, {"semicolon", ";"}, {"apostrophe", "'"}, {"bracketleft", "["}, {"bracketright", "]"}};

/// A key as people write it, "Ctrl+Page Up", of keybindings.conf's "<Primary>Page_Up"...
std::string key_label(std::string_view accel) {
    std::string out;
    for (std::size_t e; accel.starts_with('<') && (e = accel.find('>')) != std::string_view::npos; accel.remove_prefix(e + 1)) {
        const std::string_view m = accel.substr(1, e - 1);
        out += std::string{m == "Primary" ? "Ctrl" : m} + "+";
    }
    for (const auto& [name, sign] : key_signs) if (accel == name) return out + std::string{sign};
    if (accel.size() == 1 && accel[0] >= 'a' && accel[0] <= 'z') return out + static_cast<char>(accel[0] - 'a' + 'A');
    for (const char c : accel) out += c == '_' ? ' ' : c;
    return out;
}
/// ... and back. The file's own way of writing one is taken too.
std::string key_accel(std::string_view label) {
    if (label.find('<') != std::string_view::npos) return std::string{label};
    std::string out;
    for (std::size_t p; (p = label.find('+')) != std::string_view::npos && p > 0 && p + 1 < label.size(); label.remove_prefix(p + 1)) {
        const std::string m = lower(std::string{label.substr(0, p)});
        out += m == "ctrl" || m == "cmd" ? "<Primary>" : m == "shift" ? "<Shift>" : m == "alt" ? "<Alt>" : "<" + m + ">";
    }
    for (const auto& [name, sign] : key_signs) if (label == sign) return out + std::string{name};
    if (label.size() == 1) return out + lower(std::string{label});
    for (const char c : label) out += c == ' ' ? '_' : c;
    return out;
}
bool is_editor(Tool t) { return t >= Tool::replace && t <= Tool::usermenu; }
int list_of(Tool t) { return static_cast<int>(t) - static_cast<int>(Tool::replace); }

std::string str(const char* s) { return s ? s : ""; }
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string when(std::time_t t, const char* fmt) {
    if (t == 0) return "Never";
    const std::tm tm = nx::local_time(t);
    char b[64];
    return std::strftime(b, sizeof b, fmt, &tm) ? b : "";
}
std::string size_text(unsigned long long n) {
    char b[32];
    if (n >= 1'000'000'000ull) std::snprintf(b, sizeof b, "%.1f GB", static_cast<double>(n) / 1e9);
    else if (n >= 1'000'000) std::snprintf(b, sizeof b, "%.1f MB", static_cast<double>(n) / 1e6);
    else if (n >= 1'000) std::snprintf(b, sizeof b, "%.1f KB", static_cast<double>(n) / 1e3);
    else std::snprintf(b, sizeof b, "%llu B", n);
    return b;
}
/// Control characters in a shortcut's data, typed as \x02.
std::string show_controls(std::string_view s) {
    std::string o;
    char b[8];
    for (const char c : s)
        if (static_cast<unsigned char>(c) < 32) { std::snprintf(b, sizeof b, "\\x%02x", static_cast<unsigned>(c)); o += b; }
        else o += c;
    return o;
}
std::string read_controls(std::string_view s) {
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i)
        if (s.substr(i, 2) == "\\x" && i + 3 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 2])) && std::isxdigit(static_cast<unsigned char>(s[i + 3]))) {
            o += static_cast<char>(std::strtol(std::string{s.substr(i + 2, 2)}.c_str(), nullptr, 16));
            i += 3;
        } else o += s[i];
    return o;
}

// the Channel List keeps every channel; the rows are those the filter shows
struct Chan { std::string name; int users; std::string topic; };
std::vector<Chan>& chans() { static std::vector<Chan> v; return v; }
std::size_t g_chans_shown = 0;
// Edit Events shows what the filter finds; edits are kept for all until Save
std::vector<std::string>& event_texts() { static std::vector<std::string> v; return v; }

constexpr int ignore_bits[] = {NX_IG_CHAN, NX_IG_PRIV, NX_IG_NOTI, NX_IG_CTCP, NX_IG_DCC, NX_IG_INVI, NX_IG_UNIG};

void fill(Tool t) {
    ToolWin& w = tool(t);
    ListState& ls = w.ls;
    std::vector<std::string> kept;     // select the same things again
    if (t != Tool::rawlog && !is_editor(t))
        for (const int i : ls.selected) if (i < static_cast<int>(ls.rows.size()) && !ls.rows[static_cast<std::size_t>(i)].empty()) kept.push_back(ls.rows[static_cast<std::size_t>(i)][0]);
    if (t != Tool::bans) ls.rows.clear();
    ls.row_ink.clear();
    if (t != Tool::bans) w.ids.clear();
    switch (t) {
        case Tool::channels: {
            const std::string f = lower(w.find);
            std::vector<const Chan*> v;
            for (const Chan& c : chans()) if (f.empty() || lower(c.name).find(f) != std::string::npos || lower(strip_irc(c.topic)).find(f) != std::string::npos) v.push_back(&c);
            const int col = ls.sort_column;
            std::ranges::stable_sort(v, [&](const Chan* a, const Chan* b) {
                if (!ls.ascending) std::swap(a, b);
                return col == 0 ? lower(a->name) < lower(b->name) : col == 2 ? a->topic < b->topic : a->users < b->users;
            });
            for (const Chan* c : v) ls.rows.push_back({c->name, std::to_string(c->users), strip_irc(c->topic)});
            g_chans_shown = chans().size();
            break;
        }
        case Tool::transfers: case Tool::direct_chat:
            for (int i = 0; i < nx_core_dcc_count(); ++i) {
                nx_dcc d;
                nx_core_dcc_get(i, &d);
                if ((d.kind == 2) != (t == Tool::direct_chat)) continue;
                static constexpr const char* states[] = {"Waiting", "Active", "Failed", "Done", "Connecting", "Aborted"};
                const std::string st = d.state >= 0 && d.state < 6 ? states[d.state] : "";
                if (t == Tool::direct_chat) ls.rows.push_back({st, str(d.nick), size_text(d.pos), size_text(d.size)});
                else {
                    char eta[32] = "", speed[32];
                    if (d.eta >= 0 && d.state == 1) std::snprintf(eta, sizeof eta, "%02ld:%02ld:%02ld", d.eta / 3600, d.eta / 60 % 60, d.eta % 60);
                    std::snprintf(speed, sizeof speed, "%.1f", d.cps / 1024);
                    ls.rows.push_back({(d.kind == 0 ? "\u2191 " : "\u2193 ") + st, str(d.file), size_text(d.size), size_text(d.pos),
                                       std::to_string(d.size ? d.pos * 100 / d.size : 0), speed, eta, str(d.nick)});
                }
                w.ids.push_back(d.id);
            }
            break;
        case Tool::friends:
            for (int i = 0; i < nx_core_notify_count(); ++i) {
                const char* nets = nullptr;
                int online = 0;
                long seen = 0;
                const std::string n = str(nx_core_notify_get(i, &nets, &online, &seen));
                ls.rows.push_back({n, online ? "Online" : "Offline", nets && *nets ? nets : "All", online ? "Now" : when(seen, "%b %e %H:%M")});
                if (!online) ls.row_ink.emplace_back(i, hex(0x888888));
            }
            break;
        case Tool::ignores:
            for (int i = 0; i < nx_core_ignore_count(); ++i) {
                int f = 0;
                std::vector<std::string> r{str(nx_core_ignore_get(i, &f))};
                for (const int b : ignore_bits) r.push_back(f & b ? "1" : "0");
                ls.rows.push_back(std::move(r));
            }
            break;
        case Tool::plugins:
            for (int i = 0; i < nx_core_plugin_count(); ++i) {
                nx_plugin p;
                nx_core_plugin_get(i, &p);
                ls.rows.push_back({str(p.name), str(p.version), str(p.file), str(p.desc), str(p.path)});
            }
            break;
        case Tool::rawlog:
            for (const RawLine& r : state().raw[w.target]) ls.rows.push_back({(r.out ? "<< " : ">> ") + strip_irc(r.text)});
            w.scroll.offset.y = 1.0e9f;
            break;
        case Tool::urls: {
            char** v = nx_core_urls();
            int n = 0;
            while (v && v[n]) ++n;
            while (n > 0) ls.rows.push_back({v[--n]});
            nx_core_strfreev(v);
            break;
        }
        case Tool::mentions:
            for (int i = 0; i < nx_core_mention_count(); ++i) {
                nx_mention m;
                nx_core_mention_get(i, &m);
                ls.rows.push_back({when(m.stamp, "%b %e %H:%M"), str(m.where), str(m.who), strip_irc(str(m.text))});
                w.ids.push_back(m.buf);
            }
            break;
        case Tool::events: {
            const std::string f = lower(w.find);
            for (int i = 0; i < nx_event_count(); ++i) {
                const char *name = nullptr, *text = nullptr;
                nx_event_get(i, &name, &text);
                const std::string& mine = event_texts()[static_cast<std::size_t>(i)];
                if (!f.empty() && lower(str(name)).find(f) == std::string::npos && lower(mine).find(f) == std::string::npos) continue;
                ls.rows.push_back({str(name), mine});
                w.ids.push_back(static_cast<nx_key>(i));
            }
            break;
        }
        case Tool::keys:
            nx_core_keybinds_default();
            for (int i = 0; i < nx_core_keybind_count(); ++i) {
                nx_keybind k;
                nx_core_keybind_get(i, &k);
                std::string accel;
                if (k.mods & NX_KMOD_CTRL) accel += "<Primary>";
                if (k.mods & NX_KMOD_SHIFT) accel += "<Shift>";
                if (k.mods & NX_KMOD_ALT) accel += "<Alt>";
                ls.rows.push_back({key_label(accel + str(k.key)), str(nx_core_key_action_name(k.action)), show_controls(str(k.d1)), show_controls(str(k.d2))});
            }
            break;
        default:
            if (is_editor(t))
                for (int i = 0; i < nx_list_count(list_of(t)); ++i) {
                    const char *n = nullptr, *c = nullptr;
                    nx_list_get(list_of(t), i, &n, &c);
                    ls.rows.push_back({str(n), str(c)});
                }
            break;
    }
    if (t == Tool::bans) return;
    ls.selected.clear();
    for (std::size_t i = 0; i < ls.rows.size() && !kept.empty(); ++i)
        if (std::ranges::find(kept, ls.rows[i][0]) != kept.end()) ls.selected.push_back(static_cast<int>(i));
}

unsigned rev_of(Tool t) {
    const State& s = state();
    switch (t) {
        case Tool::transfers: case Tool::direct_chat: return s.dcc_rev;
        case Tool::friends: case Tool::ignores: return s.lists_rev;
        case Tool::plugins: return s.plugins_rev;
        case Tool::urls: return s.urls_rev;
        case Tool::mentions: return s.mentions_rev;
        case Tool::rawlog: return s.raw_rev;
        default: return 0;
    }
}
int picked(const ToolWin& w) {
    if (w.ls.selected.empty()) return -1;
    const int i = w.ls.selected.front();
    return i < static_cast<int>(w.ls.rows.size()) ? i : -1;
}
void bans_refresh() {
    ToolWin& w = tool(Tool::bans);
    w.ls.rows.clear();
    w.ids.clear();
    w.ls.selected.clear();
    w.busy = nx_core_ban_refresh(w.target, w.flags) != 0;
}
void bans_remove(bool chosen) {
    ToolWin& w = tool(Tool::bans);
    std::vector<std::string> masks;
    std::vector<int> kinds;
    for (int i = 0; i < static_cast<int>(w.ls.rows.size()); ++i)
        if ((std::ranges::find(w.ls.selected, i) != w.ls.selected.end()) == chosen) {
            masks.push_back(w.ls.rows[static_cast<std::size_t>(i)][1]);
            kinds.push_back(static_cast<int>(w.ids[static_cast<std::size_t>(i)]));
        }
    if (masks.empty()) return;
    std::vector<const char*> p;
    for (const std::string& m : masks) p.push_back(m.c_str());
    nx_core_ban_remove(w.target, p.data(), kinds.data(), static_cast<int>(p.size()));
    bans_refresh();
}

void save_to_file(std::string title, std::string text) {
    ask_file(std::move(title), "", NX_FILE_SAVE, [text = std::move(text)](bool ok, const std::string& path) {
        if (!ok || path.empty()) return;
        std::FILE* f = std::fopen(path.c_str(), "w");
        const bool wrote = f != nullptr && std::fwrite(text.data(), 1, text.size(), f) == text.size();
        const bool closed = f != nullptr && std::fclose(f) == 0;
        if (!wrote || !closed) tell("Can't write " + path);
    });
}
std::string all_rows(const ToolWin& w) {
    std::string s;
    for (const auto& r : w.ls.rows) {
        for (std::size_t c = 0; c < r.size(); ++c) s += (c ? "\t" : "") + r[c];
        s += '\n';
    }
    return s;
}

/// Save in an editor. False: something in it is wrong (said so).
bool save(Tool t) {
    entry_commit();
    ToolWin& w = tool(t);
    if (t == Tool::events) {
        for (int i = 0; i < nx_event_count(); ++i) {
            const char *name = nullptr, *text = nullptr;
            nx_event_get(i, &name, &text);
            const std::string& mine = event_texts()[static_cast<std::size_t>(i)];
            if (mine != str(text) && nx_event_set(i, mine.c_str()) == 0) {
                tell("The text of \"" + str(name) + "\" isn't valid: it uses an argument the event doesn't have, or a code that doesn't exist.");
                return false;
            }
        }
        nx_events_save();
        return true;
    }
    if (t == Tool::keys) {
        std::vector<std::string> cells;
        for (const auto& r : w.ls.rows) {
            const std::string accel = key_accel(r[0]);
            if (!nx_core_keybind_valid(accel.c_str(), r[1].c_str())) { tell("\"" + r[0] + "\" / \"" + r[1] + "\" isn't a key and an action."); return false; }
            cells.insert(cells.end(), {accel, r[1], read_controls(r[2]), read_controls(r[3])});
        }
        std::vector<const char*> p;
        for (const std::string& c : cells) p.push_back(c.c_str());
        if (nx_keys_save(p.data(), static_cast<int>(w.ls.rows.size())) == 0) { tell("Can't write keybindings.conf"); return false; }
        return true;
    }
    std::vector<const char*> names, cmds;
    for (const auto& r : w.ls.rows) { names.push_back(r[0].c_str()); cmds.push_back(r[1].c_str()); }
    if (nx_list_save(list_of(t), names.data(), cmds.data(), static_cast<int>(names.size())) == 0) { tell("Can't write the list's file."); return false; }
    state().menus_stale = true;
    return true;
}

void edit_cell(Tool t, int row, int col) {
    ToolWin& w = tool(t);
    entry_commit();
    if (row < 0 || row >= static_cast<int>(w.ls.rows.size())) return;
    if (t == Tool::events) col = 1;
    if (t == Tool::keys && col == 1) {
        std::vector<std::string> names;
        for (int i = 0; const char* n = nx_core_key_action_name(i); ++i) names.emplace_back(n);
        open_drop(window_of(t), child_pointer() - Vec2{20, 26}, 230, names, w.ls.rows[static_cast<std::size_t>(row)][1], [names, row](int i) {
            ToolWin& k = tool(Tool::keys);
            if (row < static_cast<int>(k.ls.rows.size())) k.ls.rows[static_cast<std::size_t>(row)][1] = names[static_cast<std::size_t>(i)];
        });
        return;
    }
    w.ls.selected = {row};
    w.ls.edit_row = row;
    w.ls.edit_col = col;
    w.ls.edit_text = w.ls.rows[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)];
    entry_focus(tool_id(t, "list-edit"), 0, true);
}

void editor_button(Tool t, int b) {
    ToolWin& w = tool(t);
    auto& rows = w.ls.rows;
    const int at = picked(w);
    if (b != 4) entry_commit();
    if (b == 0) {
        rows.push_back(t == Tool::keys ? std::vector<std::string>{"F1", "Run Command", "", ""} : std::vector<std::string>{"*NEW*", "EDIT ME"});
        w.scroll.offset.y = 1.0e9f;
        edit_cell(t, static_cast<int>(rows.size()) - 1, 0);
    } else if (b == 1 && at >= 0) {
        rows.erase(rows.begin() + at);
        w.ls.selected.clear();
        if (!rows.empty()) w.ls.selected = {std::min(at, static_cast<int>(rows.size()) - 1)};
    } else if ((b == 2 && at > 0) || (b == 3 && at >= 0 && at + 1 < static_cast<int>(rows.size()))) {
        const int to = b == 2 ? at - 1 : at + 1;
        std::swap(rows[static_cast<std::size_t>(at)], rows[static_cast<std::size_t>(to)]);
        w.ls.selected = {to};
    } else if (b == 4 || (b == 5 && save(t))) tool_close(t);
}

void press_button(Tool t, int b, std::string& copy) {
    ToolWin& w = tool(t);
    const int at = picked(w);
    const auto row = [&]() -> const std::vector<std::string>& { return w.ls.rows[static_cast<std::size_t>(at)]; };
    if (is_editor(t) || t == Tool::keys) { editor_button(t, b); return; }
    switch (t) {
        case Tool::channels:
            if (b == 0) { chans().clear(); w.stale = w.busy = true; nx_core_chanlist_refresh(w.target, ""); }
            else if (b == 1 && at >= 0) nx_core_join(w.target, row()[0].c_str());
            else if (b == 2 && at >= 0) copy = row()[0];
            else if (b == 3) save_to_file("Save the channel list to:", all_rows(w));
            break;
        case Tool::bans:
            if (b == 0) bans_remove(true);
            else if (b == 1 && at >= 0) confirm("Remove every entry you haven't selected?", [] { bans_remove(false); });
            else if (b == 2 && !w.ls.rows.empty()) confirm("Remove every entry in the list?", [] { tool(Tool::bans).ls.selected.clear(); bans_remove(false); });
            else if (b == 3) bans_refresh();
            break;
        case Tool::transfers: case Tool::direct_chat:
            if (b == 3) { nx_core_dcc_clear(); w.stale = true; }
            else if (at >= 0) {
                const nx_key id = w.ids[static_cast<std::size_t>(at)];
                if (b == 0) nx_core_dcc_abort(id);
                else if (b == 1) nx_core_dcc_accept(id);
                else nx_core_dcc_resume(id);
                w.stale = true;
            }
            break;
        case Tool::friends:
            if (b == 0) ask("Nick of your friend:", "", [](bool ok, const std::string& n) {
                if (!ok || n.empty()) return;
                ask("Notify on these networks (comma separated, empty for all):", "", [n](bool ok2, const std::string& nets) {
                    if (ok2) { nx_core_notify_add(n.c_str(), nets.c_str()); tool(Tool::friends).stale = true; }
                });
            });
            else if (at >= 0 && b == 1) { nx_core_notify_remove(std::string{row()[0]}.c_str()); w.stale = true; }
            else if (at >= 0 && b == 2) nx_core_command(state().cur, ("query " + row()[0]).c_str());
            break;
        case Tool::ignores:
            if (b == 0) ask("Who to ignore (nick!user@host, * for anything):", "nick!userid@host.com", [](bool ok, const std::string& m) {
                if (ok && !m.empty()) { nx_core_ignore_set(m.c_str(), NX_IG_CHAN | NX_IG_PRIV | NX_IG_NOTI | NX_IG_CTCP | NX_IG_DCC | NX_IG_INVI); tool(Tool::ignores).stale = true; }
            });
            else if (b == 1 && at >= 0) { nx_core_ignore_remove(std::string{row()[0]}.c_str()); w.stale = true; }
            else if (b == 2 && !w.ls.rows.empty()) confirm("Remove everyone from the ignore list?", [] {
                for (const auto& r : std::vector{tool(Tool::ignores).ls.rows}) nx_core_ignore_remove(r[0].c_str());
                tool(Tool::ignores).stale = true;
            });
            break;
        case Tool::plugins:
            if (b == 0) {
                char* dir = nx_core_addons_dir();
                ask_file("Plugin or script to load:", str(dir) + "/", 0, [](bool ok, const std::string& p) { if (ok && !p.empty()) nx_core_plugin_load(p.c_str(), 0); });
                nx_core_gfree(dir);
            } else if (at >= 0) {
                const std::string name = row()[0], path = row()[4];
                if (b == 1) { if (nx_core_plugin_unload(name.c_str(), path.c_str()) == 1) tell("That plugin is refusing to unload."); }
                else nx_core_plugin_load(path.c_str(), 1);
                w.stale = true;
            }
            break;
        case Tool::rawlog:
            if (b == 0) { state().raw[w.target].clear(); w.stale = true; }
            else save_to_file("Save the raw log to:", all_rows(w));
            break;
        case Tool::urls:
            if (b == 0 && at >= 0) nx_core_open_url(row()[0].c_str());
            else if (b == 1 && at >= 0) copy = row()[0];
            else if (b == 2) { nx_core_urls_clear(); w.stale = true; }
            else if (b == 3) ask_file("Save the URLs to:", "urls.txt", NX_FILE_SAVE, [](bool ok, const std::string& p) { if (ok && !p.empty() && nx_core_urls_save(p.c_str()) == 0) tell("Can't write " + p); });
            break;
        case Tool::mentions:
            if (b == 0 && at >= 0) { if (const nx_key k = w.ids[static_cast<std::size_t>(at)]) state().show(k, true); }
            else if (b == 1) { nx_core_mentions_clear(); w.stale = true; }
            break;
        case Tool::events: if (b == 0 || save(t)) tool_close(t); break;
        default: break;
    }
}

/// What a second click on a row does: the window's obvious button.
void open_row(Tool t, int r, std::string& copy) {
    if (is_editor(t) || t == Tool::keys || t == Tool::events) {
        // the column under the pointer: they're laid out left to right
        int col = 0;
        float x = child_pointer().x - 12;
        const auto& cols = spec(t).cols;
        for (std::size_t c = 0; c + 1 < cols.size(); ++c) {
            float wide = cols[c].width;
            if (cols[c].expand) wide = (tool(t).scroll.viewport.x > 0 ? tool(t).scroll.viewport.x : spec(t).size.x - 24) - (cols.back().expand ? 0 : cols.back().width) - (cols[0].width + (t == Tool::keys ? cols[1].width : 0));
            if (x < wide) break;
            x -= wide;
            ++col;
        }
        edit_cell(t, r, col);
    } else if (t == Tool::channels) press_button(t, 1, copy);
    else if (t == Tool::friends) press_button(t, 2, copy);
    else if (t == Tool::urls || t == Tool::mentions) press_button(t, 0, copy);
}

/// What a shortcut's action does, and with its two pieces of data.
std::string_view action_help(std::string_view action) {
    static constexpr std::pair<std::string_view, std::string_view> all[] = {
        {"Run Command", "Runs Data 1 as if you had typed it. \\n in it starts another command."},
        {"Change Page", "Goes to channel number Data 1, or \"auto\" for the busiest. With Data 2 set, it counts from this one."},
        {"Insert in Buffer", "Puts Data 1 where the cursor is."},
        {"Scroll Page", "Scrolls the chat. Data 1 is Top, Bottom, Up, Down, +1 or -1."},
        {"Set Buffer", "Replaces what you're typing with Data 1."},
        {"Last Command", "Brings back the line you sent before this one."},
        {"Next Command", "Goes on to the line you sent after this one."},
        {"Complete nick/command", "Finishes a nick name or command. With Data 1 set, pressing it twice goes back a nick."},
        {"Change Selected Nick", "Goes down the user list, or up it with Data 1 set."},
        {"Check For Replace", "Looks up the last word in Auto Replace."},
        {"Move front tab left", "Moves this channel up the list."},
        {"Move front tab right", "Moves this channel down the list."},
        {"Move tab family left", "Moves this network up the list."},
        {"Move tab family right", "Moves this network down the list."},
        {"Push input line into history", "Keeps the line for later without sending it."}};
    for (const auto& [name, says] : all) if (name == action) return says;
    return {};
}

std::string footer(Tool t) {
    const ToolWin& w = tool(t);
    if (t == Tool::channels) {
        const std::string n = std::to_string(w.ls.rows.size());
        if (chans().empty() && !w.busy) return {};
        return w.busy ? "Downloading the list: " + std::to_string(chans().size()) + " channels so far" : "Displaying " + n + " of " + std::to_string(chans().size()) + " channels";
    }
    if (t == Tool::bans) return nx_core_ban_is_op(w.target) ? std::to_string(w.ls.rows.size()) + " entries" : std::to_string(w.ls.rows.size()) + " entries. You must be an op to change them.";
    if (t == Tool::urls && !nx_core_url_enabled()) return "The URL grabber is off (Preferences > Logging).";
    if (t == Tool::keys) {
        const int at = picked(w);
        const std::string_view says = at < 0 ? std::string_view{} : action_help(w.ls.rows[static_cast<std::size_t>(at)][1]);
        return says.empty() ? "Double-click to change. In the Key column, press the keys you want." : std::string{says};
    }
    if (t == Tool::events) {
        const int at = picked(w);
        if (at < 0) return "Double-click an event to change its text.";
        std::string s;
        for (int k = 0; const char* a = nx_event_arg(static_cast<int>(w.ids[static_cast<std::size_t>(at)]), k); ++k) s += "$" + std::to_string(k + 1) + " " + a + "   ";
        return s.empty() ? "This event has no arguments." : s;
    }
    switch (t) {
        case Tool::popup: case Tool::buttons: return "%s nick   %a all selected nicks   %h host   %c channel   %n your nick";
        case Tool::commands: return "%1 %2 ... words   &2 word 2 to the end   %c channel   %n your nick";
        case Tool::urlhandlers: return "%s is the address";
        case Tool::ctcp: return "%d data   %s nick   %t time";
        default: return {};
    }
}

/// Whether button b has anything to act on.
bool can_press(Tool t, int b) {
    const ToolWin& w = tool(t);
    const int at = picked(w), n = static_cast<int>(w.ls.rows.size());
    const bool sel = at >= 0, any = n > 0;
    if (is_editor(t) || t == Tool::keys) return b == 1 ? sel : b == 2 ? at > 0 : b == 3 ? sel && at + 1 < n : true;
    switch (t) {
        case Tool::channels: return b == 0 ? !w.busy : b == 3 ? any : sel;
        case Tool::bans: return b == 3 || (nx_core_ban_is_op(w.target) && (b == 2 ? any : sel));
        case Tool::transfers: return b == 3 ? any : sel;
        case Tool::direct_chat: return sel;
        case Tool::friends: case Tool::plugins: return b == 0 || sel;
        case Tool::ignores: return b == 0 || (b == 1 ? sel : any);
        case Tool::rawlog: return any;
        case Tool::urls: return b < 2 ? sel : any;
        case Tool::mentions: return b == 0 ? sel : any;
        default: return true;
    }
}

/// These have a filter of their own over what fill() lists.
bool filtered_here(Tool t) { return t == Tool::rawlog || t == Tool::urls || t == Tool::mentions; }
void filter(Tool t) {
    ToolWin& w = tool(t);
    if (!filtered_here(t) || w.find.empty()) return;
    const std::string f = lower(w.find);
    std::vector<std::vector<std::string>> rows;
    std::vector<nx_key> ids;
    std::vector<int> selected;
    for (std::size_t i = 0; i < w.ls.rows.size(); ++i) {
        if (std::ranges::none_of(w.ls.rows[i], [&](const std::string& c) { return lower(c).find(f) != std::string::npos; })) continue;
        if (std::ranges::contains(w.ls.selected, static_cast<int>(i))) selected.push_back(static_cast<int>(rows.size()));
        rows.push_back(std::move(w.ls.rows[i]));
        if (i < w.ids.size()) ids.push_back(w.ids[i]);
    }
    w.ls.rows = std::move(rows);
    w.ids = std::move(ids);
    w.ls.selected = std::move(selected);
}

Node list_window(const Ui& u, Tool t) {
    const Chrome& k = u.L.ui;
    ToolWin& w = tool(t);
    const Spec& sp = spec(t);
    std::vector<Node> col;
    const std::string note_ = footer(t);
    if (!sp.find.empty()) {
        EntryOpts o = entry_opts(tool_id(t, "find"), 0, &w.find_xs);
        o.placeholder = sp.find;
        col.push_back(search_field(u, tool_id(t, "find"), w.find, std::move(o)));
    }
    if (t == Tool::bans) {
        std::vector<Node> kinds;
        const int can = nx_core_ban_capable(w.target), may = nx_core_ban_checkable(w.target);
        for (int i = 0; i < NX_BAN_KINDS; ++i)
            if (can >> i & 1) kinds.push_back(check(u, tool_id(t, "kind"), w.flags >> i & 1, nx_core_ban_kind_name(i), (may >> i & 1) != 0, static_cast<std::size_t>(i)));
        col.push_back((h_list(std::move(kinds)) | gap(16) | align(Align::center)).build());
    }
    Node list = (node(list_view(u, tool_id(t, "list"), tool_id(t, "head"), sp.cols, w.ls)) | grow(1, 1) | min_size(0, 0) | align(Align::stretch)).build();
    if (w.ls.rows.empty() && !sp.empty.empty()) {
        Node says = w.busy ? empty_state(u, "Asking the server\u2026", t == Tool::channels ? "Channels appear as they come in." : "It lists them one kind at a time.")
                  : !w.find.empty() ? empty_state(u, "Nothing found", "Nothing here has \"" + w.find + "\" in it.") : empty_state(u, sp.empty, sp.hint);
        list = (z(node(std::move(list)) | fill_both(), node(std::move(says)) | fill_both()) | grow(1, 1) | min_size(0, 0)).build();
    }
    col.push_back(std::move(list));
    if (!note_.empty()) col.push_back((node(Node(small_text(u, note_))) | pad(0, 2) | fill_width()).build());
    std::vector<Node> btns;
    const auto add = [&](int i, bool main) {
        const auto at = static_cast<std::size_t>(i);
        btns.push_back(button(u, tool_id(t, "btn"), sp.buttons[at], {.is_default = main, .sensitive = can_press(t, i), .min_width = 74}, at));
    };
    for (int i = 0; i < static_cast<int>(sp.buttons.size()); ++i) if (std::ranges::find(sp.right, i) == sp.right.end()) add(i, false);
    btns.push_back(Node(spacer()));
    for (const int i : sp.right) add(i, i == sp.right.back());
    col.push_back((h_list(std::move(btns)) | gap(7) | align(Align::center) | fill_width()).build());
    return (v_list(std::move(col)) | gap(10) | pad(12) | fill_both() | bg(k.bg)).build();
}

// ── About ───────────────────────────────────────────────────────────────

constexpr const char* links[] = {"https://1ay1.github.io/nexchat/", "https://github.com/1ay1/nexchat", "https://github.com/1ay1/nexchat/issues"};

/// What a bug report needs: name, value.
const std::vector<std::pair<std::string, std::string>>& details() {
    static const auto all = [] {
        std::vector<std::pair<std::string, std::string>> v{{"Version", NX_VERSION}};
        std::string line;
        for (const char* p = nx_about(); ; ++p) {
            if (*p != '\n' && *p != 0) { line += *p; continue; }
            if (const auto tab = line.find('\t'); tab != std::string::npos) v.emplace_back(line.substr(0, tab), line.substr(tab + 1));
            line.clear();
            if (*p == 0) break;
        }
        return v;
    }();
    return all;
}
std::string details_text() {
    std::string s = "nexchat\n";
    for (const auto& [n, x] : details()) s += n + ": " + x + "\n";
    return s;
}
Node about_view(const Ui& u) {
    const Chrome& k = u.L.ui;
    const std::string btn = tool_id(Tool::about, "btn");
    std::vector<Node> rows;
    for (const auto& [n, x] : details())
        rows.push_back((h(text_owned(n) | font(u.L.ui_size) | fg(quiet(u, 0.62f)), spacer(), text_owned(x) | font(u.L.ui_size) | fg(k.fg)) | align(Align::center) | pad(6, 12) | fill_width()).build());
    const auto link = [&](std::string_view l, std::size_t i) { return button(u, btn, l, {}, i); };
    return (v(h(node(logo(92))) | center | fill_width(),
              h(text_owned("nexchat") | font(u.L.ui_size + 13) | bold | fg(k.fg)) | center | fill_width() | margin(4, 0, 0, 0),
              h(text_owned("The HexChat you know, carried on") | font(u.L.ui_size) | fg(quiet(u, 0.75f))) | center | fill_width(),
              node(card(u, std::move(rows))) | margin(12, 0, 0, 0) | fill_width(),
              h(node(link("Website", 2)), node(link("Source", 3)), node(link("Report a bug", 4))) | gap(7) | center | fill_width() | margin(8, 0, 0, 0),
              spacer(),
              h(small_text(u, "\u00A9 2026 Ayush Bhat. MIT license.") | text_center) | center | fill_width(),
              h(node(button(u, btn, "Copy details", {}, 1)), spacer(), node(button(u, btn, "_Close", {.is_default = true, .min_width = 85}, 0))) | fill_width() | margin(6, 0, 0, 0))
            | gap(4) | pad(24, 22, 16, 22) | fill_both() | bg(k.bg)).build();
}

}  // namespace

std::string tool_id(Tool t, std::string_view part) { return "t" + std::to_string(static_cast<int>(t)) + "-" + std::string{part}; }

std::vector<MenuEntry> conf_menu(int list) {
    using E = MenuEntry;
    std::vector<E> top;
    std::vector<E*> open;       // the submenus being filled, outermost first
    for (int i = 0; i < nx_list_count(list); ++i) {
        const char *n = nullptr, *c = nullptr;
        nx_list_get(list, i, &n, &c);
        std::string name = str(n);
        const std::string cmd = str(c);
        std::vector<E>& into = open.empty() ? top : open.back()->sub;
        if (const auto t = name.find('~'); t != std::string::npos) name.erase(t);      // "~icon~"
        if (name == "SUB") { E e{E::submenu, cmd}; into.push_back(std::move(e)); open.push_back(&into.back()); }
        else if (name == "ENDSUB") { if (!open.empty()) open.pop_back(); }
        else if (name == "SEP") into.push_back(E::sep());
        else if (name.starts_with("TOGGLE ")) {
            const int on = pref(cmd.c_str());
            E e{E::check, name.substr(7), {}, on > 0};
            e.cmd = "set -quiet " + cmd + (on > 0 ? " 0" : " 1");
            into.push_back(std::move(e));
        } else { E e{E::item, name}; e.cmd = cmd; into.push_back(std::move(e)); }
    }
    return top;
}

std::optional<Tool> tool_of(std::uint64_t window) {
    if (window < tool_window_base || window >= tool_window_base + static_cast<std::uint64_t>(Tool::count)) return std::nullopt;
    return static_cast<Tool>(window - tool_window_base);
}

void tool_open(Tool t) {
    State& s = state();
    ToolWin& w = tool(t);
    const bool was = w.open;
    w.open = true;
    w.ls.scroll = &w.scroll;
    w.ls.edit_xs = &w.xs;
    w.stale = true;
    const Buffer* b = s.front();
    const nx_key net = b ? b->net : 0;
    if (t == Tool::rawlog) { w.target = net; w.ls.headers = false; }
    if (t == Tool::channels && !was) {
        if (w.target != net) { chans().clear(); w.target = net; }
        if (w.ls.sort_column < 0) { w.ls.sort_column = 1; w.ls.ascending = false; }
    }
    if (t == Tool::bans && b) {
        w.target = s.cur;
        w.flags = nx_core_ban_checkable(s.cur) & 1;
        if (w.flags == 0) w.flags = 1;
        bans_refresh();
    }
    if (t == Tool::events && !was) {
        event_texts().clear();
        for (int i = 0; i < nx_event_count(); ++i) {
            const char *n = nullptr, *x = nullptr;
            nx_event_get(i, &n, &x);
            event_texts().push_back(str(x));
        }
    }
    if (t == Tool::prefs) prefs_open();
    tools_sync();
}
void tool_close(Tool t) {
    ToolWin& w = tool(t);
    if (!w.open) return;
    w.open = false;
    w.ls.edit_row = -1;
    w.ls.selected.clear();
    if (entry_state().id.starts_with(tool_id(t, ""))) entry_state() = {};
    if (t == Tool::channels) nx_core_chanlist_closed(w.target);
    if (t == Tool::bans) nx_core_ban_closed(w.target);
    pickers_close(window_of(t));
}
void tools_sync() {
    for (int i = 0; i < static_cast<int>(Tool::count); ++i) {
        const Tool t = static_cast<Tool>(i);
        ToolWin& w = tool(t);
        if (!w.open || !is_list(t)) continue;
        bool due = w.stale || w.seen != rev_of(t);
        // a big network's list arrives in thousands of pieces: show it as it
        // grows by a quarter, not at every one
        if (t == Tool::channels) due = w.stale || (chans().size() > g_chans_shown + g_chans_shown / 4 + 50) || (!w.busy && chans().size() != g_chans_shown);
        if (!due) continue;
        w.stale = false;
        w.seen = rev_of(t);
        fill(t);
        filter(t);
    }
    if (tool(Tool::bouncers).open) bouncers_sync();
}

void tool_windows(std::vector<WindowSpec>& out) {
    for (int i = 0; i < static_cast<int>(Tool::count); ++i) {
        const Tool t = static_cast<Tool>(i);
        if (!tool(t).open) continue;
        std::string title{spec(t).title};
        if (t == Tool::bans) if (const Buffer* b = state().buf(tool(t).target)) title += " (" + b->name + ")";
        if (t == Tool::rawlog || t == Tool::channels) if (const auto n = state().nets.find(tool(t).target); n != state().nets.end()) title += " (" + n->second.name + ")";
        out.push_back({.id = window_of(t), .title = title + " - nexchat", .size = spec(t).size, .min_size = least_size(t)});
    }
}

Node tool_view(const Ui& u, Tool t) {
    Node body = t == Tool::chart ? char_chart(u) : t == Tool::prefs ? prefs_view(u) : t == Tool::bouncers ? bouncers_view(u)
              : t == Tool::about ? about_view(u) : list_window(u, t);
    return with_pickers(u, window_of(t), std::move(body));
}

bool tool_click(const ToolClick& c, std::string& copy) {
    if (pickers_click(c)) return true;
    if (tool(Tool::prefs).open && prefs_click(c)) return true;
    if (tool(Tool::bouncers).open && bouncers_click(c, copy)) return true;
    if (tool(Tool::about).open)
        if (const int b = which(c.node, tool_id(Tool::about, "btn"), 2 + std::size(links)); b >= 0) {
            if (b == 0) tool_close(Tool::about);
            else if (b == 1) copy = details_text();
            else nx_core_open_url(links[b - 2]);
            return true;
        }
    if (tool(Tool::chart).open) {
        const auto& chart = char_chart_rows();
        for (std::size_t r = 0; r < chart.size(); ++r) {
            std::size_t col = 0;
            for (const auto& [ch, cp] : nx::kit::ui::detail::code_points(chart[r]))
                if (c.node == node_id("chart", r * 32 + col++)) { edit::insert(state().win.sess.input, ch); return true; }
        }
    }
    for (int n = 0; n < static_cast<int>(Tool::chart); ++n) {
        const Tool t = static_cast<Tool>(n);
        ToolWin& w = tool(t);
        if (!w.open) continue;
        if (const int b = which(c.node, tool_id(t, "btn"), spec(t).buttons.size()); b >= 0) { press_button(t, b, copy); return true; }
        if (const int h = which(c.node, tool_id(t, "head"), spec(t).cols.size()); h >= 0) {
            if (t == Tool::channels) {
                w.ls.ascending = w.ls.sort_column == h ? !w.ls.ascending : h != 1;
                w.ls.sort_column = h;
                w.stale = true;
            }
            return true;
        }
        if (t == Tool::bans)
            if (const int i = which(c.node, tool_id(t, "kind"), NX_BAN_KINDS); i >= 0) { w.flags ^= 1 << i; bans_refresh(); return true; }
        if (t == Tool::ignores)
            for (std::size_t r = 0; r < w.ls.rows.size(); ++r)
                for (std::size_t f = 1; f <= std::size(ignore_bits); ++f)
                    if (c.node == node_id(tool_id(t, "list") + "-tog", r * 16 + f)) {
                        int bits = 0;
                        for (std::size_t g = 1; g <= std::size(ignore_bits); ++g) if ((w.ls.rows[r][g] == "1") != (g == f)) bits |= ignore_bits[g - 1];
                        nx_core_ignore_set(std::string{w.ls.rows[r][0]}.c_str(), bits);
                        w.stale = true;
                        return true;
                    }
        if (const int r = which(c.node, tool_id(t, "list"), w.ls.rows.size()); r >= 0) {
            auto& sel = w.ls.selected;
            if (w.ls.edit_row >= 0 && w.ls.edit_row != r) entry_commit();
            if (c.toggle && !is_editor(t)) { if (std::erase(sel, r) == 0) sel.push_back(r); }
            else if (c.extend && !sel.empty() && !is_editor(t)) {
                const int from = sel.front();
                sel = {from};
                for (int i = std::min(from, r); i <= std::max(from, r); ++i) if (i != from) sel.push_back(i);
            } else sel = {r};
            if (c.count >= 2) open_row(t, r, copy);
            return true;
        }
    }
    return false;
}

bool tool_key(Tool t, Key k, Mods m) {
    if (t == Tool::bouncers) return bouncers_key(k, m);
    ToolWin& w = tool(t);
    // Ctrl+F: the window's search; Escape empties it before it closes the window
    const std::string find = t == Tool::prefs ? prefs_find_id() : is_list(t) && !spec(t).find.empty() ? tool_id(t, "find") : "";
    if (!find.empty() && k == Key::f && (m.ctrl || m.super)) { entry_commit(); entry_focus(find, 0, true); return true; }
    if (!find.empty() && k == Key::escape && entry_state().id == find && !entry_state().in.text.empty()) {
        if (std::string* text = tool_entry_text(find, 0)) text->clear();
        entry_focus(find, 0);
        tool_entry_changed(find, 0);
        return true;
    }
    if (t == Tool::prefs) return prefs_key(k, m);
    if (t == Tool::keys && w.ls.edit_row >= 0 && w.ls.edit_col == 0) {
        // pressing the shortcut writes its name
        const char* name = nullptr;
        static char one[2];
        if (k >= Key::a && k <= Key::z) { one[0] = static_cast<char>('a' + (static_cast<int>(k) - static_cast<int>(Key::a))); name = one; }
        else if (k >= Key::f1 && k <= Key::f12) { static char fn[4]; std::snprintf(fn, sizeof fn, "F%d", 1 + static_cast<int>(k) - static_cast<int>(Key::f1)); name = fn; }
        else if (k == Key::page_up) name = "Page_Up"; else if (k == Key::page_down) name = "Page_Down";
        else if (k == Key::home) name = "Home"; else if (k == Key::end) name = "End";
        else if (k == Key::up) name = "Up"; else if (k == Key::down) name = "Down";
        else if (k == Key::left) name = "Left"; else if (k == Key::right) name = "Right";
        const bool cmd = m.ctrl || m.super;
        if (name != nullptr && (cmd || m.alt || (k >= Key::f1 && k <= Key::f12))) {
            entry_state().in.text = key_label(std::string{cmd ? "<Primary>" : ""} + (m.shift ? "<Shift>" : "") + (m.alt ? "<Alt>" : "") + name);
            w.ls.edit_text = entry_state().in.text;
            entry_commit();
            entry_state() = {};
            return true;
        }
    }
    if (entry_state().id == tool_id(t, "list-edit")) return false;
    if (!is_list(t)) return false;
    const int n = static_cast<int>(w.ls.rows.size());
    if ((k == Key::up || k == Key::down) && n > 0) {
        const int at = std::clamp(picked(w) + (k == Key::down ? 1 : -1), 0, n - 1);
        w.ls.selected = {at};
        keep_in_view(w.scroll, at, n);
        return true;
    }
    if (k == Key::enter && picked(w) >= 0) { std::string copy; open_row(t, picked(w), copy); return true; }
    return false;
}

ScrollState* tool_scroll(std::uint64_t node) {
    if (ScrollState* s = pickers_scroll(node)) return s;
    if (picker_open(window_of(Tool::prefs))) return nullptr;        // what's under it stays
    if (tool(Tool::prefs).open) if (ScrollState* s = prefs_scroll(node)) return s;
    if (tool(Tool::bouncers).open) if (ScrollState* s = bouncers_scroll(node)) return s;
    for (int n = 0; n < static_cast<int>(Tool::chart); ++n) {
        const Tool t = static_cast<Tool>(n);
        ToolWin& w = tool(t);
        if (w.open && (node == node_id(tool_id(t, "list-area")) || which(node, tool_id(t, "list"), w.ls.rows.size()) >= 0)) return &w.scroll;
    }
    return nullptr;
}
bool tool_slide(std::uint64_t node, Vec2 local) { return pickers_slide(node, local) || (tool(Tool::prefs).open && prefs_slide(node, local)); }
ScrollState* tool_bar(std::uint64_t node, ScrollPart& part) {
    if (tool(Tool::prefs).open) if (ScrollState* s = prefs_bar(node, part)) return s;
    if (tool(Tool::bouncers).open) if (ScrollState* s = bouncers_bar(node, part)) return s;
    for (int n = 0; n < static_cast<int>(Tool::chart); ++n) {
        const Tool t = static_cast<Tool>(n);
        if (!tool(t).open) continue;
        if (const auto p = scroll_part(node, tool_id(t, "list-sb"))) { part = *p; return &tool(t).scroll; }
    }
    return nullptr;
}

// ── entries ─────────────────────────────────────────────────────────────

namespace {
template <class F> bool each_entry(F&& f) {
    for (int n = 0; n < static_cast<int>(Tool::chart); ++n) {
        const Tool t = static_cast<Tool>(n);
        if (tool(t).open && (f(t, tool_id(t, "find"), true) || f(t, tool_id(t, "list-edit"), false))) return true;
    }
    return false;
}
}  // namespace

bool tool_entry_at(std::uint64_t node, std::string& id, std::size_t& i) {
    i = 0;
    for (const char* n : {"drop-find", "col-hex"}) if (node == node_id(n)) { id = n; return true; }
    if (drop()) return false;       // a press beside the list only closes it
    if (each_entry([&](Tool, const std::string& name, bool) { if (node != node_id(name)) return false; id = name; return true; })) return true;
    return (tool(Tool::prefs).open && prefs_entry_at(node, id, i)) || (tool(Tool::bouncers).open && bouncers_entry_at(node, id, i));
}
std::string* tool_entry_text(std::string_view id, std::size_t i) {
    std::string* out = pickers_entry_text(id);
    each_entry([&](Tool t, const std::string& name, bool find) { if (id != name) return false; out = find ? &tool(t).find : &tool(t).ls.edit_text; return true; });
    if (out == nullptr) out = prefs_entry_text(id, i);
    return out != nullptr ? out : bouncers_entry_text(id, i);
}
std::vector<float>* tool_entry_xs(std::string_view id, std::size_t i) {
    std::vector<float>* out = pickers_entry_xs(id);
    each_entry([&](Tool t, const std::string& name, bool find) { if (id != name) return false; out = find ? &tool(t).find_xs : &tool(t).xs; return true; });
    if (out == nullptr) out = prefs_entry_xs(id, i);
    return out != nullptr ? out : bouncers_entry_xs(id, i);
}
void tool_entry_changed(std::string_view id, std::size_t i) {
    pickers_entry_changed(id);
    if (id == "pref" || id == "pref-find") prefs_entry_changed(id, i);
    else if (id == "bnc") bouncers_entry_changed(i);
    each_entry([&](Tool t, const std::string& name, bool find) { if (id != name || !find) return false; tool(t).stale = true; return true; });
}
void tool_entry_show() {
    const Entry& e = entry_state();
    each_entry([&](Tool t, const std::string& name, bool find) {
        if (e.id != name || find) return false;
        tool(t).ls.edit_caret = e.in.caret;
        tool(t).ls.edit_anchor = e.in.sel_anchor;
        return true;
    });
}
void tool_entry_commit() {
    for (int n = 0; n < static_cast<int>(Tool::chart); ++n) {
        const Tool t = static_cast<Tool>(n);
        ListState& ls = tool(t).ls;
        if (ls.edit_row < 0) continue;
        if (ls.edit_row < static_cast<int>(ls.rows.size())) {
            ls.rows[static_cast<std::size_t>(ls.edit_row)][static_cast<std::size_t>(ls.edit_col)] = ls.edit_text;
            if (t == Tool::events) event_texts()[static_cast<std::size_t>(tool(t).ids[static_cast<std::size_t>(ls.edit_row)])] = ls.edit_text;
        }
        ls.edit_row = -1;
    }
}

// ── bridge.h ────────────────────────────────────────────────────────────

extern "C" {

void nx_ui_chanlist_begin(nx_key net) {
    ToolWin& w = tool(Tool::channels);
    chans().clear();
    w.target = net;
    w.busy = true;
    tool_open(Tool::channels);
}
void nx_ui_chanlist_add(nx_key net, const char* chan, int users, const char* topic) {
    if (tool(Tool::channels).open && tool(Tool::channels).target == net) chans().push_back({str(chan), users, str(topic)});
}
void nx_ui_chanlist_end(nx_key net) {
    if (tool(Tool::channels).target == net) { tool(Tool::channels).busy = false; tool(Tool::channels).stale = true; }
}
int nx_ui_open_transfers(int) {
    const bool was = tool(Tool::transfers).open;
    tool_open(Tool::transfers);
    return was;
}
void nx_ui_ban_add(nx_key buf, int kind, const char* mask, const char* who, const char* at) {
    ToolWin& w = tool(Tool::bans);
    if (!w.open || w.target != buf) return;
    w.ls.rows.push_back({str(nx_core_ban_kind_type(kind)), str(mask), str(who), str(at)});
    w.ids.push_back(static_cast<nx_key>(kind));
}
void nx_ui_ban_end(nx_key buf) { if (tool(Tool::bans).target == buf) tool(Tool::bans).busy = false; }

}  // extern "C"

}  // namespace nx::gui
