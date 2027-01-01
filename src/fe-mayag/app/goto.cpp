// SPDX-License-Identifier: MIT
// goto.cpp: Go To (Ctrl+P): a tab, a menu item or a command, by a few letters
// of its name. The terminal's palette, in the window.

#include "app.hpp"

#include "../../fe-core/match.hpp"

namespace nx::gui {

namespace {

/// What a row of the list is; the first of these that's set.
struct Target {
    nx_key tab = 0;
    std::string command;        // "/join"
    MenuEntry entry{};
    int top = -1;               // the menu it's in
};
std::vector<Target> targets;    // of the rows, index for index

struct Found { int score; GotoRow row; Target target; };

/// A bouncer's networks are called "bouncer/network": the network, and whose it
/// is. All of it is the network when another one ends the same.
std::pair<std::string, std::string> net_name(const std::string& full) {
    const auto slash = full.rfind('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 == full.size()) return {full, {}};
    const std::string_view tail = std::string_view{full}.substr(slash);
    int same = 0;
    for (const auto& [_, net] : state().nets) same += net.name.ends_with(tail) || net.name == tail.substr(1);
    if (same > 1) return {full, {}};
    return {full.substr(slash + 1), full.substr(0, slash)};
}

void add_tabs(std::string_view query, std::vector<Found>& out) {
    State& s = state();
    s.sync();
    for (std::size_t i = 0; i < s.rows.size(); ++i) {
        const nx_key k = s.rows[i];
        const Buffer& b = *s.bufs.at(k);
        const ChanItem& c = s.win.chans[i];
        const Network* net = s.net_of(b);
        const bool server = b.kind == ChanKind::server;
        const auto [name, whose] = server ? net_name(b.name) : std::pair{b.name, std::string{}};
        const std::string on = server || net == nullptr ? whose : net_name(net->name).first;
        // by its own name; several words may be its network's too ("libera nex")
        const int score = std::max(match_score(name, query), query.contains(' ') ? match_score(on + ' ' + name, query) : 0);
        if (score == 0) continue;
        // under its network, as in the tree, it needn't say which
        const bool under = query.empty() && c.parent >= 0;
        // of two as good, the one with something to read; where we are already last
        out.push_back({score * 4 + (k == s.cur ? -1 : static_cast<int>(b.activity)),
                       {.name = name, .desc = under ? std::string{} : on, .tab = c, .under = under, .here = k == s.cur}, {.tab = k}});
    }
}

/// `path`: the menus it's in, "Window › Search".
void add_menu(const std::string& path, const std::vector<MenuEntry>& items, int top, std::string_view query, std::vector<Found>& out) {
    for (const MenuEntry& e : items) {
        if (e.kind == MenuEntry::separator || !e.sensitive) continue;
        std::string name = mnemonic_strip(e.label);
        if (e.kind == MenuEntry::submenu) { add_menu(path + " › " + name, e.sub, top, query, out); continue; }
        if (name == "Go To...") continue;
        if (name.ends_with("...")) name.resize(name.size() - 3);
        // by its own name; several words may be its menu's too ("window friends")
        const int score = std::max(match_score(name, query), query.contains(' ') ? match_score(path + ' ' + name, query) : 0);
        if (score > 0) out.push_back({score * 4, {.name = std::move(name), .desc = e.accel.empty() ? path : path + " · " + e.accel}, {.entry = e, .top = top}});
    }
}

void add_commands(std::string_view query, std::vector<Found>& out) {
    const char slash[] = {nx_core_cmd_char(), 0};
    nx_cmd_list* l = nx_core_cmd_suggest(state().cur, slash, 1);
    if (l == nullptr) return;
    for (int i = 0; i < l->n; ++i) {
        const std::string name = take(l->items[i].name);
        const int score = std::max(match_score(name, query), match_score(std::string_view{name}.substr(1), query));
        if (score > 0) out.push_back({score * 4, {.name = name, .desc = take(l->items[i].desc)}, {.command = name}});
    }
    nx_cmd_list_free(l);
}

/// Look again, for what's typed. With nothing typed: the tabs, as the tree has
/// them, from the one in front.
void fill() {
    GotoState& g = state().win.go;
    const std::string_view query = g.in.text;
    std::vector<Found> found;
    add_tabs(query, found);
    if (!query.empty()) {
        const std::vector<Menu> menus = main_menu(state().win.menu);
        for (std::size_t i = 0; i < menus.size(); ++i) add_menu(mnemonic_strip(menus[i].title), menus[i].items, static_cast<int>(i), query, found);
        add_commands(query, found);
        std::ranges::stable_sort(found, std::ranges::greater{}, &Found::score);
        if (found.size() > 50) found.resize(50);      // nobody reads further than that: they type
    }
    g.list = {};
    targets.clear();
    for (Found& f : found) {
        if (query.empty() && f.row.here) g.list.selected = static_cast<int>(targets.size()), g.list.center = true;
        g.list.items.push_back(std::move(f.row));
        targets.push_back(std::move(f.target));
    }
}

}  // namespace

void goto_open() {
    MainWindowState& m = state().win;
    m.go.open = true;
    m.sess.search.focused = false;
    m.sess.cmd_open = false;
    edit::clear(m.go.in);
    fill();
}

void uncovered() {
    // the pointer is on what was under it, and nobody says so until it moves to
    // something else. Beside the chat, line_under() finds no line
    if (std::exchange(w().over_cover, false)) w().over_chat = true;
}

void goto_close() {
    state().win.go = {};
    targets.clear();
    uncovered();
}

void goto_type(std::string_view text) {
    edit::insert(state().win.go.in, text);
    fill();
}

Cmd App::goto_pick(int i) {
    if (i < 0 || i >= static_cast<int>(targets.size())) return {};
    const Target t = std::move(targets[static_cast<std::size_t>(i)]);
    goto_close();
    State& s = state();
    if (t.tab != 0) {
        if (s.buf(t.tab) == nullptr) return {};     // closed since
        s.show(t.tab, true);
        w().completion.reset();
        reveal_current();
        return {};
    }
    if (t.command.empty()) return menu_action(t.entry, t.top);
    InputState& in = s.win.sess.input;
    edit::clear(in);
    edit::insert(in, t.command + " ");
    after_edit();
    return {};
}

/// Every key is for it while it's open.
Cmd App::goto_key(const msg::KeyDown& k) {
    GotoState& g = state().win.go;
    const bool cmd = k.mods.ctrl || k.mods.super;
    const int n = static_cast<int>(g.list.items.size());
    if (k.key == Key::escape || (cmd && k.key == Key::p)) { goto_close(); return {}; }
    if (k.key == Key::enter) return goto_pick(g.list.selected);
    if (k.key == Key::up || k.key == Key::down || k.key == Key::tab) {
        const bool back = k.key == Key::up || (k.key == Key::tab && k.mods.shift);
        if (n > 0) g.list.selected = (g.list.selected + (back ? n - 1 : 1)) % n;
        if (n > 0) goto_reveal(g.list, look().ui_size);
        return {};
    }
    if (k.key == Key::page_up || k.key == Key::page_down) {
        const int page = std::max(static_cast<int>(g.list.scroll.viewport.y / nx::kit::ui::detail::cmd_row_h(look().ui_size)) - 1, 1);
        g.list.selected = std::clamp(g.list.selected + (k.key == Key::page_up ? -page : page), 0, std::max(n - 1, 0));
        goto_reveal(g.list, look().ui_size);
        return {};
    }
    if (cmd && k.key == Key::v) return paste_from_clipboard(0);
    if (cmd && k.key == Key::c && g.in.has_selection()) return Cmd{WriteClipboard{edit::selected_text(g.in)}};
    bool changed = false;
    if (edit_key(g.in, k, changed) && changed) fill();
    return {};
}

}  // namespace nx::gui
