// SPDX-License-Identifier: MIT
// What the window asks of a Linux desktop: its font, a bell, and
// over D-Bus light or dark, notifications and the file chooser (the portal's,
// the only one a Flatpak has). Without a bus there are none of these. The icon
// in the panel is in tray-linux.cpp.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <openssl/crypto.h>

#include "../client/text.hpp"
#include "desktop.hpp"
#include "shell.hpp"
#include "tray.h"

namespace {

using nx::client::next_item;

bool testing() { return std::getenv("NEXCHAT_SELFTEST") || std::getenv("NEXCHAT_SHOT"); }

std::string_view trimmed(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

/// `key` in [group] of an ini file under ~/.config, or "".
std::string from_ini(const char* file, std::string_view group, std::string_view key) {
    const char *config = std::getenv("XDG_CONFIG_HOME"), *home = std::getenv("HOME");
    const auto dir = config && *config ? std::filesystem::path{config} : std::filesystem::path{home ? home : "."} / ".config";
    const auto text = nx::store::read_file(dir / file).value_or("");
    bool in = false;
    for (std::string_view rest = text; !rest.empty();) {
        auto line = trimmed(next_item(rest, '\n'));
        if (line.starts_with('[')) in = line.size() == group.size() + 2 && line.substr(1, group.size()) == group;
        else if (in && trimmed(next_item(line, '=')) == key) return std::string{trimmed(line)};
    }
    return {};
}

/// "Noto Sans 10", or KDE's "Noto Sans,10,-1,5,400,0": as "Noto Sans 10".
std::string font_name(std::string_view s) {
    if (s.size() > 1 && (s.front() == '"' || s.front() == '\'') && s.back() == s.front()) s = s.substr(1, s.size() - 2);
    if (!s.contains(',')) return std::string{s};
    std::string out{trimmed(next_item(s, ','))};
    if (const auto size = trimmed(next_item(s, ',')); !out.empty() && !size.empty() && size.front() != '-') out.append(" ").append(size);
    return out;
}

std::string output_of(const char* command) {
    std::string out;
    if (FILE* p = ::popen(command, "r")) {
        std::array<char, 256> part;
        for (std::size_t n; (n = std::fread(part.data(), 1, part.size(), p)) > 0;) out.append(part.data(), n);
        ::pclose(p);
    }
    return out;
}

using namespace nx::dbus;
namespace session = nx::next::session;

constexpr const char* app_id = "io.github.nexchat";      // data/misc/io.github.nexchat.desktop
constexpr const char* portal = "org.freedesktop.portal.Desktop";
constexpr const char* portal_path = "/org/freedesktop/portal/desktop";
constexpr const char* settings = "org.freedesktop.portal.Settings";
constexpr const char* chooser = "org.freedesktop.portal.FileChooser";
constexpr const char* notify = "org.freedesktop.Notifications";
constexpr const char* notify_path = "/org/freedesktop/Notifications";

struct Note     { std::string title, body, tab; };
struct Choosing { std::string path; nx_files_done done; void* ud; };

struct {
    std::string           name;                 ///< ours on the bus, "" while there's none
    std::optional<bool>   dark;
    std::string           portal, notifier;     ///< whose signals count
    int                   chooser = 0;          ///< the portal's version; 0: it has none
    std::vector<Choosing> choosing;

    struct Abilities { bool markup = false, replies = false; };
    std::optional<Abilities>             can;   ///< of what shows notifications; asked with the first
    bool                                 asking = false;
    std::vector<Note>                    notes; ///< waiting for that
    std::map<std::uint32_t, std::string> shown; ///< its number -> the tab it's about
    std::map<std::string, unsigned>      read;  ///< tab -> how often: one read before its number came goes at once
} bus;

// ── light or dark ───────────────────────────────────────────────────────

Message read_scheme() { return call(portal, portal_path, settings, "Read", {str("org.freedesktop.appearance"), str("color-scheme")}); }
/// The portal wraps it once or twice: 1 is dark, 2 light, 0 as you like.
void scheme(const Value* v) { if (v && v->bare().type == "u") bus.dark = v->bare().number == 1; }

// ── notifications ───────────────────────────────────────────────────────

void close_note(std::uint32_t id) { session::tell(call(notify, notify_path, notify, "CloseNotification", {u32(id)})); }

std::string escaped(std::string_view s) {
    std::string out;
    for (const char c : s) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += c;
    }
    return out;
}

void show(const Note& n) {
    std::vector<std::string> actions;
    std::vector<Pair> hints{{"desktop-entry", str(app_id)}, {"category", str("im.received")}};
    if (!n.tab.empty()) {
        actions = {"default", "Show"};              // a click on it
        if (bus.can->replies) {
            actions.insert(actions.end(), {"inline-reply", "Reply"});
            hints.push_back({"x-kde-reply-placeholder-text", str("Reply")});
        }
    }
    // the text is from the network: never markup of its own
    session::ask(call(notify, notify_path, notify, "Notify",
                      {str("nexchat"), u32(0), str(app_id), str(n.title), str(bus.can->markup ? escaped(n.body) : n.body),
                       strings(actions), dict(std::move(hints)), i32(-1)}),
        [tab = n.tab, times = bus.read[n.tab]](const Message& m) {
            const auto* id = m.arg(0, "u");
            if (!id || tab.empty()) return;
            const auto number = static_cast<std::uint32_t>(id->number);
            if (bus.read[tab] != times) close_note(number);
            else bus.shown[number] = tab;
        });
}

void abilities(const Message& m) {
    const auto notes = std::exchange(bus.notes, {});
    bus.asking = false;
    const auto* all = m.arg(0, "as");
    if (!all) return;                               // nobody shows any; the next one asks again
    bus.notifier = m.sender;
    bus.can.emplace();
    for (const auto& a : all->items) {
        bus.can->markup |= a.text == "body-markup";
        bus.can->replies |= a.text == "inline-reply";
    }
    for (const auto& n : notes) show(n);
}

void note_signal(const Message& m) {
    const auto* id = m.arg(0, "u");
    // every program's are told to every program
    const auto it = id ? bus.shown.find(static_cast<std::uint32_t>(id->number)) : bus.shown.end();
    if (it == bus.shown.end()) return;
    const auto tab = it->second;
    if (m.member == "ActivationToken") nx_window_token(std::string{m.text(1)}.c_str());     // just before the click it's for
    else if (m.member == "ActionInvoked" && m.text(1) == "default") nx_core_notification_picked(tab.c_str(), nullptr);
    else if (m.member == "NotificationClosed") bus.shown.erase(it);
    else if (m.member == "NotificationReplied" && !m.text(1).empty()) {
        nx_core_notification_picked(tab.c_str(), std::string{m.text(1)}.c_str());
        nx_ui_notify_withdraw(tab.c_str());         // answered is read
    }
}

// ── the file chooser ────────────────────────────────────────────────────

void chosen(const std::string& request, const Value* uris) {
    const auto it = std::ranges::find(bus.choosing, request, &Choosing::path);
    if (it == bus.choosing.end()) return;
    const auto c = *it;                             // the answer may ask for another
    bus.choosing.erase(it);
    if (uris && uris->type == "as")
        for (const auto& uri : uris->items) {
            const auto slash = uri.text.find('/', 7);
            if (!uri.text.starts_with("file://") || slash == std::string::npos) continue;
            if (const auto path = unescaped(std::string_view{uri.text}.substr(slash)); !path.contains('\0')) c.done(c.ud, path.c_str());
        }
    c.done(c.ud, nullptr);
}

void ask_portal() {
    session::ask(read_scheme(), [](const Message& m) { if (m.type == Message::Type::reply) bus.portal = m.sender, scheme(m.arg(0, "v")); });
    session::ask(call(portal, portal_path, "org.freedesktop.DBus.Properties", "Get", {str(chooser), str("version")}), [](const Message& m) {
        if (const auto* v = m.arg(0, "v"); v && v->bare().type == "u") bus.portal = m.sender, bus.chooser = static_cast<int>(v->bare().number);
    });
}

void up(const std::string& name) {
    bus.name = name;
    const std::string from_portal = std::string{"type='signal',sender='"} + portal + "',interface='";
    session::tell(add_match(from_portal + settings + "',member='SettingChanged',arg0='org.freedesktop.appearance'"));
    session::tell(add_match(from_portal + "org.freedesktop.portal.Request',member='Response'"));
    session::tell(add_match(std::string{"type='signal',sender='"} + notify + "',interface='" + notify + "'"));
    session::tell(add_match(session::owner_rule(notify)));
    session::tell(add_match(session::owner_rule(portal)));
    ask_portal();
}

}  // namespace

namespace nx::next::desktop {

void look() {
    using namespace std::chrono_literals;
    if (session::address().empty()) return;
    auto c = Connection::open(session::address());
    if (!c) return;
    if (const auto m = c->call(read_scheme(), 200ms)) scheme(m->arg(0, "v"));
}

void heard(const BusEvent& e) {
    if (const auto* u = std::get_if<Up>(&e)) return up(u->name);
    if (std::holds_alternative<Down>(e)) {
        bus.name.clear();
        bus.chooser = 0;
        while (!bus.choosing.empty()) chosen(std::string{bus.choosing.front().path}, nullptr);
        return;
    }
    const auto& m = std::get<Message>(e);
    if (session::answered(m) || tray_heard(m)) return;
    if (m.type != Message::Type::signal) return session::tell(unknown(m));
    if (session::owner_changed(m, notify)) {        // another one, or none: it knows nothing of ours
        bus.can.reset();
        bus.shown.clear();
    } else if (session::owner_changed(m, portal)) {
        bus.portal = m.text(2);
        while (!bus.choosing.empty()) chosen(std::string{bus.choosing.front().path}, nullptr);  // the old one's
        if (!bus.portal.empty()) ask_portal();
    } else if (m.sender == bus.notifier && m.interface == notify) {
        note_signal(m);
    } else if (m.sender == bus.portal && m.member == "SettingChanged" && m.text(0) == "org.freedesktop.appearance" && m.text(1) == "color-scheme") {
        scheme(m.arg(2, "v"));
    } else if (m.sender == bus.portal && m.member == "Response") {
        const auto *how = m.arg(0, "u"), *what = m.arg(1, "a{sv}");
        chosen(m.path, how && how->number == 0 && what ? what->find("uris") : nullptr);
    }
}

}  // namespace nx::next::desktop

extern "C" {

int nx_system_dark(void) {
    if (bus.dark) return *bus.dark;
    const auto theme = from_ini("gtk-3.0/settings.ini", "Settings", "gtk-application-prefer-dark-theme");
    return theme == "1" || theme == "true";
}

const char* nx_system_font(int n) {
    static std::vector<std::string> names;
    static int asked = 0;
    if (testing() && !std::getenv("NEXCHAT_SYSTEM_FONT")) return nullptr;   // the same on every machine
    const auto add = [&](std::string name) { if (!name.empty()) names.push_back(std::move(name)); };
    if (asked == 0) {
        asked = 1;
        const char* desktop = std::getenv("XDG_CURRENT_DESKTOP");
        const bool kde = desktop && std::string_view{desktop}.contains("KDE");
        if (kde) add(font_name(from_ini("kdeglobals", "General", "font")));
        for (const char* file : {"gtk-4.0/settings.ini", "gtk-3.0/settings.ini"}) add(font_name(from_ini(file, "Settings", "gtk-font-name")));
        if (!kde) add(font_name(from_ini("kdeglobals", "General", "font")));
    }
    if (n >= static_cast<int>(names.size()) && asked == 1) {
        asked = 2;
        add(output_of("fc-match -f '%{family[0]}' sans-serif 2>/dev/null"));
    }
    return n >= 0 && n < static_cast<int>(names.size()) ? names[static_cast<std::size_t>(n)].c_str() : nullptr;
}

const char* nx_about(void) {
    static const std::string text = [] {
        std::string system = "Unknown";
        const auto release = nx::store::read_file("/etc/os-release").value_or("");
        for (std::string_view rest = release; !rest.empty();) {
            auto line = next_item(rest, '\n');
            if (next_item(line, '=') == "PRETTY_NAME") system = font_name(line);
        }
        return "System\t" + system + "\nTLS\t" + OpenSSL_version(OPENSSL_VERSION);
    }();
    return text.c_str();
}

void nx_ui_bell(void) { if (!testing()) nx_sound_play("/usr/share/sounds/freedesktop/stereo/bell.oga"); }
void nx_ui_flash(void) { nx_ui_bell(); }

void nx_ui_notify(const char* title, const char* body, const char* tab) {
    if (nx_tray_quiet()) return;
    Note n{title ? title : "", body ? body : "", tab ? tab : ""};
    if (bus.can) return show(n);
    // how does it read a body, and can it be answered there?
    if (!bus.asking && !(bus.asking = session::ask(call(notify, notify_path, notify, "GetCapabilities"), abilities))) return;
    if (bus.notes.size() < 20) bus.notes.push_back(std::move(n));
}
void nx_ui_notify_withdraw(const char* tab) {
    if (!tab || !*tab) return;
    ++bus.read[tab];
    std::erase_if(bus.notes, [&](const Note& n) { return n.tab == tab; });
    std::erase_if(bus.shown, [&](const auto& s) {
        if (s.second != tab) return false;
        close_note(s.first);
        return true;
    });
}

int nx_ui_choose_file(const char* title, const char* initial, int flags, nx_files_done done, void* ud) {
    // folders came with its third version. 0: a path is typed
    if (bus.name.empty() || bus.chooser < 1 || ((flags & NX_FILE_FOLDER) && bus.chooser < 3)) return 0;
    // the request's path is known before it's made: its answer can't be missed
    const auto token = "nexchat" + std::to_string(std::random_device{}());
    auto sender = bus.name.substr(1);
    std::ranges::replace(sender, '.', '_');
    const auto request = std::string{portal_path} + "/request/" + sender + "/" + token;

    std::vector<Pair> options{{"handle_token", str(token)}};
    if (flags & NX_FILE_MULTI) options.push_back({"multiple", boolean(true)});
    if (flags & NX_FILE_FOLDER) options.push_back({"directory", boolean(true)});
    const std::filesystem::path start{initial ? initial : ""};
    const auto dir = flags & NX_FILE_FOLDER ? start : start.parent_path();
    std::error_code none;
    if (dir.is_absolute() && std::filesystem::is_directory(dir, none)) options.push_back({"current_folder", bytes(dir.string() + '\0')});
    if ((flags & NX_FILE_SAVE) && start.has_filename()) options.push_back({"current_name", str(start.filename().string())});
    // a window's title, not the question a typed path is asked with
    std::string name = title ? title : "";
    if (name.ends_with(':')) name.pop_back();

    const bool asked = session::ask(call(portal, portal_path, chooser, flags & NX_FILE_SAVE ? "SaveFile" : "OpenFile", {str(""), str(name), dict(std::move(options))}),
        [request](const Message& m) {
            if (m.type == Message::Type::error) return chosen(request, nullptr);
            // an old portal has a path of its own for it
            for (auto& c : bus.choosing) if (c.path == request && !m.text(0).empty()) c.path = m.text(0);
        });
    if (asked) bus.choosing.push_back({request, done, ud});
    return asked;
}

// what's picked in the panel comes as a message already
void nx_loop_wake(void) {}

}  // extern "C"
