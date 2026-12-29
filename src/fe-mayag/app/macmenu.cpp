// SPDX-License-Identifier: MIT
// macmenu.cpp: the window's menus (menu.hpp), in the Mac's own menu bar

#include "app.hpp"

namespace nx::gui {

namespace {

struct Pick { MenuEntry entry; int top; };
std::vector<Pick> items;        // by id
std::vector<Pick> picked;       // since the last update
std::string built;              // what the bar was last made from

void describe(const std::vector<MenuEntry>& list, std::string& out) {
    for (const MenuEntry& e : list) {
        out += static_cast<char>('0' + e.kind);
        out += e.on ? '+' : '-';
        out += e.sensitive ? '+' : '-';
        out += e.label + '\t' + e.accel + '\t' + e.cmd + '\n';
        describe(e.sub, out);
        if (e.kind == MenuEntry::submenu) out += "<\n";
    }
}

void add(const std::vector<MenuEntry>& list, int top) {
    for (const MenuEntry& e : list) {
        const std::string name = mnemonic_strip(e.label);
        std::string shown = name;
        if (shown.ends_with("...")) shown.replace(shown.size() - 3, 3, "\u2026");
        if (e.kind == MenuEntry::separator) nx_mac_menu_separator();
        else if (e.kind == MenuEntry::submenu) {
            nx_mac_menu_open(shown.c_str());
            add(e.sub, top);
            nx_mac_menu_close();
        } else {
            const bool own = e.cmd.empty();     // not from the user's Usermenu
            // mac.m puts these where a Mac app has them
            if (own && (name == "Quit" || name == "About" || name == "Preferences" || name == "Fullscreen")) continue;
            const int id = own && name == "Close" ? static_cast<int>(NX_MAC_CLOSE) : static_cast<int>(items.size());
            nx_mac_menu_item(shown.c_str(), e.accel.c_str(), e.on, e.sensitive, id);
            if (id >= 0) items.push_back({e, top});
        }
    }
}

}  // namespace

void mac_menu_sync() {
    if (nx_mac_menu_busy()) return;
    const std::vector<Menu> menus = main_menu(state().win.menu);
    std::string now;
    for (const Menu& m : menus) { now += m.title + '\n'; describe(m.items, now); }
    if (now == built) return;
    built = std::move(now);
    items = {{{MenuEntry::item, "About"}, -1}, {{MenuEntry::item, "Preferences"}, -1}};     // NX_MAC_ABOUT, NX_MAC_PREFS
    nx_mac_menu_begin();
    for (std::size_t i = 0; i < menus.size(); ++i) {
        nx_mac_menu_open(i == 0 ? "File" : mnemonic_strip(menus[i].title).c_str());
        add(menus[i].items, static_cast<int>(i));
        nx_mac_menu_close();
    }
    nx_mac_menu_end();
}

Cmd App::mac_menu_run() {
    Cmd all;
    for (const Pick& p : std::exchange(picked, {})) {
        dismiss();
        all = Cmd::batch(std::move(all), menu_action(p.entry, p.top));
    }
    return all;
}

extern "C" void nx_mac_menu_picked(int id) {
    if (id < 0 || id >= static_cast<int>(items.size())) return;
    picked.push_back(items[static_cast<std::size_t>(id)]);
    nx_loop_wake();     // msg::MenuPicked comes, and runs it
}

}  // namespace nx::gui
