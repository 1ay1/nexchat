// SPDX-License-Identifier: MIT
// The icon in the panel: a StatusNotifierItem, its menu com.canonical.dbusmenu.
// The panel asks for the menu when it's about to show it, and gets it as it is
// then. What's in both is app/tray.cpp's.
#include <algorithm>
#include <filesystem>

#include <unistd.h>

#include "desktop.hpp"
#include "tray.h"

namespace nx::next::desktop {
namespace {

using namespace dbus;
using session::bus;

constexpr const char* item_path = "/StatusNotifierItem";
constexpr const char* menu_path = "/MenuBar";
constexpr const char* item_interface = "org.kde.StatusNotifierItem";
constexpr const char* menu_interface = "com.canonical.dbusmenu";
constexpr const char* watcher = "org.kde.StatusNotifierWatcher";

struct Item { std::string label; int id = 0, depth = 0, on = -1; bool off = false, line = false; };

struct {
    bool              on = false;
    std::string       name, tip;
    int               state = NX_TRAY_QUIET;
    std::vector<Item> menu;             ///< dbusmenu's id is the place in it + 1
    std::uint32_t     revision = 0;
    std::string       token;            ///< for the window to come to the front with
} tray;

/// ARGB, the alpha first whatever the machine.
Value pixmap() {
    int n = 0;
    const unsigned char* p = nx_tray_pixels(tray.state, &n);
    std::string argb;
    for (int i = 0; i < n * n; ++i, p += 4)
        for (const int k : {3, 0, 1, 2}) argb += static_cast<char>(p[k]);
    return array("(iiay)", {structure({i32(n), i32(n), bytes(std::move(argb))})});
}
const char* status() { return tray.state == NX_TRAY_HILIGHT ? "NeedsAttention" : "Active"; }

Interface item() {
    return {item_interface,
            "  <method name=\"Activate\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/></method>\n"
            "  <method name=\"SecondaryActivate\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/></method>\n"
            "  <method name=\"ContextMenu\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/></method>\n"
            "  <method name=\"Scroll\"><arg type=\"i\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/></method>\n"
            "  <method name=\"ProvideXdgActivationToken\"><arg type=\"s\" direction=\"in\"/></method>\n"
            "  <signal name=\"NewIcon\"/>\n  <signal name=\"NewAttentionIcon\"/>\n  <signal name=\"NewToolTip\"/>\n"
            "  <signal name=\"NewStatus\"><arg type=\"s\"/></signal>\n",
            {{"Category", str("Communications")}, {"Id", str("nexchat")}, {"Title", str("nexchat")}, {"Status", str(status())},
             {"IconName", str("")}, {"IconPixmap", pixmap()}, {"AttentionIconName", str("")}, {"AttentionIconPixmap", pixmap()},
             {"ToolTip", structure({str(""), array("(iiay)"), str(tray.tip), str("")})},
             {"ItemIsMenu", boolean(false)}, {"Menu", path(menu_path)}}};
}

Interface menu() {
    return {menu_interface,
            "  <method name=\"GetLayout\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/><arg type=\"as\" direction=\"in\"/>"
            "<arg type=\"u\" direction=\"out\"/><arg type=\"(ia{sv}av)\" direction=\"out\"/></method>\n"
            "  <method name=\"GetGroupProperties\"><arg type=\"ai\" direction=\"in\"/><arg type=\"as\" direction=\"in\"/>"
            "<arg type=\"a(ia{sv})\" direction=\"out\"/></method>\n"
            "  <method name=\"GetProperty\"><arg type=\"i\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"out\"/></method>\n"
            "  <method name=\"Event\"><arg type=\"i\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"in\"/>"
            "<arg type=\"u\" direction=\"in\"/></method>\n"
            "  <method name=\"EventGroup\"><arg type=\"a(isvu)\" direction=\"in\"/><arg type=\"ai\" direction=\"out\"/></method>\n"
            "  <method name=\"AboutToShow\"><arg type=\"i\" direction=\"in\"/><arg type=\"b\" direction=\"out\"/></method>\n"
            "  <method name=\"AboutToShowGroup\"><arg type=\"ai\" direction=\"in\"/><arg type=\"ai\" direction=\"out\"/><arg type=\"ai\" direction=\"out\"/></method>\n"
            "  <signal name=\"LayoutUpdated\"><arg type=\"u\"/><arg type=\"i\"/></signal>\n",
            {{"Version", u32(3)}, {"TextDirection", str("ltr")}, {"Status", str("normal")}}};
}

void read_menu() {
    int n = 0;
    const nx_tray_item* all = nx_tray_items(&n);
    tray.menu.clear();
    for (int i = 0; i < n; ++i)
        tray.menu.push_back({all[i].label ? all[i].label : "", all[i].id, all[i].depth, all[i].on, all[i].off != 0, all[i].label == nullptr});
    ++tray.revision;
}

bool known(std::int64_t id) { return id >= 0 && static_cast<std::size_t>(id) <= tray.menu.size(); }
int  depth(std::size_t id) { return id == 0 ? -1 : tray.menu[id - 1].depth; }
bool has_more(std::size_t id) { return id < tray.menu.size() && tray.menu[id].depth > depth(id); }

Value properties(std::size_t id) {
    std::vector<Pair> p;
    if (id > 0) {
        const auto& it = tray.menu[id - 1];
        if (it.line) return dict({{"type", str("separator")}});
        std::string label;                          // "_" underlines there: a channel's own is doubled
        for (const char c : it.label) label.append(c == '_' ? 2 : 1, c);
        p.push_back({"label", str(label)});
        if (it.off) p.push_back({"enabled", boolean(false)});
        if (it.on >= 0) {
            p.push_back({"toggle-type", str("checkmark")});
            p.push_back({"toggle-state", i32(it.on)});
        }
    }
    if (id == 0 || has_more(id)) p.push_back({"children-display", str("submenu")});
    return dict(std::move(p));
}

/// `levels` of what's under it; -1 is all.
Value layout(std::size_t id, std::int64_t levels) {
    auto under = array("v");
    if (levels != 0)
        for (auto i = id + 1; i <= tray.menu.size() && depth(i) > depth(id); ++i)
            if (depth(i) == depth(id) + 1) under.items.push_back(variant(layout(i, levels - 1)));
    return structure({i32(static_cast<std::int32_t>(id)), properties(id), std::move(under)});
}

void event(std::int64_t id, std::string_view what) {
    if (what == "clicked" && id > 0 && known(id) && !tray.menu[static_cast<std::size_t>(id) - 1].off)
        nx_tray_picked(tray.menu[static_cast<std::size_t>(id) - 1].id);
}

Message menu_call(const Message& m) {
    if (m.member == "GetLayout" && m.signature() == "iias") {
        if (tray.menu.empty()) read_menu();
        const auto id = m.body[0].number;
        if (!known(id)) return failure(m, "org.freedesktop.DBus.Error.InvalidArgs", "There's no such item");
        return reply(m, {u32(tray.revision), layout(static_cast<std::size_t>(id), m.body[1].number)});
    }
    if (m.member == "AboutToShow" && m.signature() == "i") {
        const bool all = m.body[0].number == 0;
        if (all) read_menu();
        return reply(m, {boolean(all)});
    }
    if (m.member == "AboutToShowGroup" && m.signature() == "ai") {
        read_menu();
        return reply(m, {array("i", {i32(0)}), array("i")});
    }
    if (m.member == "Event" && m.signature() == "isvu") {
        event(m.body[0].number, m.text(1));
        return reply(m);
    }
    if (m.member == "EventGroup" && m.signature() == "a(isvu)") {
        for (const auto& e : m.body[0].items) event(e.items[0].number, e.items[1].text);
        return reply(m, {array("i")});
    }
    if (m.member == "GetGroupProperties" && m.signature() == "aias") {
        auto out = array("(ia{sv})");
        const auto add = [&](std::int64_t id) {
            out.items.push_back(structure({i32(static_cast<std::int32_t>(id)), properties(static_cast<std::size_t>(id))}));
        };
        for (const auto& id : m.body[0].items) if (known(id.number)) add(id.number);
        if (m.body[0].items.empty()) for (std::size_t id = 0; id <= tray.menu.size(); ++id) add(static_cast<std::int64_t>(id));
        return reply(m, {std::move(out)});
    }
    if (m.member == "GetProperty" && m.signature() == "is" && known(m.body[0].number)) {
        const auto all = properties(static_cast<std::size_t>(m.body[0].number));
        if (const auto* v = all.find(m.text(1))) return reply(m, {variant(*v)});
        return failure(m, "org.freedesktop.DBus.Error.InvalidArgs", "It has no such property");
    }
    return unknown(m);
}

Message item_call(const Message& m) {
    if (m.member == "Activate") nx_tray_clicked();
    // a panel on Wayland, just before Activate: what lets the window come up
    else if (m.member == "ProvideXdgActivationToken") nx_window_token(std::string{m.text(0)}.c_str());
    else if (m.member != "SecondaryActivate" && m.member != "ContextMenu" && m.member != "Scroll") return unknown(m);
    return reply(m);
}

void enter() {
    // a Flatpak can't have such a name: the path then, and the panel sees whose it is
    std::error_code none;
    const bool flatpak = std::filesystem::exists("/.flatpak-info", none);
    auto m = call(watcher, "/StatusNotifierWatcher", watcher, "RegisterStatusNotifierItem", {str(flatpak ? item_path : tray.name)});
    m.flags = Message::no_reply | Message::no_autostart;
    session::tell(std::move(m));
}
void changed(const char* what, std::vector<Value> args = {}) { session::tell(signal(item_path, item_interface, what, std::move(args))); }

}  // namespace

bool tray_heard(const Message& m) {
    if (session::owner_changed(m, watcher)) {
        if (tray.on && !m.text(2).empty()) enter();         // a panel that came later, or again
        return true;
    }
    if (m.type != Message::Type::call || !tray.on || (m.path != item_path && m.path != menu_path)) return false;
    const bool icon = m.path == item_path;
    const Interface object[] = {icon ? item() : menu()};
    if (const auto did = answer(m, object)) session::tell(*did);
    else session::tell(!m.interface.empty() && m.interface != object[0].name ? unknown(m) : icon ? item_call(m) : menu_call(m));
    return true;
}

}  // namespace nx::next::desktop

using namespace nx::next;
using namespace nx::next::desktop;

extern "C" {

int nx_tray_new(void) {
    static int count = 0;
    if (tray.on) return 1;
    if (session::address().empty()) return 0;
    if (count == 0 && !bus().send(nx::dbus::add_match(session::owner_rule(watcher)))) return 0;
    tray.name = "org.kde.StatusNotifierItem-" + std::to_string(::getpid()) + "-" + std::to_string(++count);
    if (!bus().send(nx::dbus::request_name(tray.name))) return 0;
    tray.on = true;
    enter();
    return 1;
}
void nx_tray_free(void) {
    if (!tray.on) return;
    session::tell(nx::dbus::to_bus("ReleaseName", {nx::dbus::str(tray.name)}));
    tray = {};
}
void nx_tray_set(int state, int, const char* tooltip) {
    if (!tray.on) return;
    if (std::exchange(tray.state, state) != state) {
        changed("NewIcon");
        changed("NewAttentionIcon");
        changed("NewStatus", {nx::dbus::str(status())});
    }
    if (const std::string tip = tooltip ? tooltip : ""; std::exchange(tray.tip, tip) != tip) changed("NewToolTip");
}

// Wayland has no way to hide a window, and only the desktop raises one
int  nx_window_can_hide(void) { return 0; }
int  nx_window_hidden(void) { return 0; }
void nx_window_show(int) {}
void nx_window_token(const char* token) { tray.token = token ? token : ""; }
const char* nx_window_token_take(void) {
    static std::string taken;
    taken = std::exchange(tray.token, {});
    return taken.c_str();
}

}  // extern "C"
