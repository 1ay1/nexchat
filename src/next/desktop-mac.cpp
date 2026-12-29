// SPDX-License-Identifier: MIT
// What the window asks of macOS, and what's done about what macOS tells it.
// The Cocoa part is ../fe-mayag/platform/mac.m; what that hears goes through
// the inbox, so it's done as a message of the program (window.hpp).
//
// No mayag headers here: they declare CoreFoundation by themselves, and that
// doesn't go with its own headers.
#include <cstdlib>
#include <string>

#include <CoreFoundation/CoreFoundation.h>
#include <openssl/crypto.h>
#include <sys/sysctl.h>

#include "bridge.h"
#include "desktop.hpp"
#include "lists.h"
#include "mac.h"
#include "shell.hpp"
#include "tray.h"

extern "C" void NSBeep(void);

namespace {

using nx::app::Core;
using nx::app::shell;
using nx::next::inbox;

bool testing() { return std::getenv("NEXCHAT_SELFTEST") || std::getenv("NEXCHAT_SHOT"); }

std::string text(const char* s) { return s ? s : ""; }

}  // namespace

namespace nx::next::desktop {

void look() {}      // nx_system_dark() can be asked at any time
void heard(const Event&) {
    for (const auto& work : inbox().take()) work();
}

}  // namespace nx::next::desktop

extern "C" {

// ── what mac.m hears ────────────────────────────────────────────────────

/// Something was picked in a menu: the message that comes looks what.
void nx_loop_wake(void) { inbox().put([] {}); }
void nx_mac_quit(void) { inbox().put([] { nx_core_quit(); }); }
void nx_mac_open_url(const char* url) {
    inbox().put([url = text(url)] { shell().ask(Core::OpenUrl{url}); });
}
void nx_mac_notification(const char* tab, const char* reply) {
    inbox().put([tab = text(tab), reply = text(reply), clicked = !reply] {
        // an empty answer isn't a click
        if (clicked || !reply.empty()) nx_core_notification_picked(tab.c_str(), clicked ? nullptr : reply.c_str());
    });
}
void nx_mac_file_chosen(nx_files_done done, void* ud, const char* path) {
    inbox().put([=, last = !path, path = text(path)] { done(ud, last ? nullptr : path.c_str()); });
}
void nx_mac_network_back(void) { inbox().put([] { shell().ask(Core::NetworkBack{}); }); }
void nx_mac_locked(int locked) {
    inbox().put([on = locked != 0] { shell().ask(Core::Locked{on}); });
}

// ── what the window asks ────────────────────────────────────────────────

/// Asked again whenever the window gets the focus.
int nx_system_dark(void) {
    CFPreferencesAppSynchronize(kCFPreferencesAnyApplication);
    const CFPropertyListRef v = CFPreferencesCopyAppValue(CFSTR("AppleInterfaceStyle"), kCFPreferencesAnyApplication);
    if (!v) return 0;
    const bool dark = CFGetTypeID(v) == CFStringGetTypeID() && CFStringCompare(static_cast<CFStringRef>(v), CFSTR("Dark"), 0) == kCFCompareEqualTo;
    CFRelease(v);
    return dark;
}

const char* nx_system_font(int) { return nullptr; }     // mayag starts with the system's

const char* nx_about(void) {
    static const std::string about = [] {
        char version[32] = "";
        std::size_t size = sizeof version;
        const bool known = ::sysctlbyname("kern.osproductversion", version, &size, nullptr, 0) == 0;
        return "System\tmacOS" + (known ? " " + std::string{version} : "") + "\nTLS\t" + OpenSSL_version(OPENSSL_VERSION);
    }();
    return about.c_str();
}

void nx_ui_bell(void) { if (!testing()) NSBeep(); }
void nx_ui_flash(void) { if (!testing()) nx_mac_attention(); }

void nx_ui_notify(const char* title, const char* body, const char* tab) {
    if (nx_tray_quiet() || testing()) return;
    if (nx_mac_notify(title ? title : "", body ? body : "", tab ? tab : "")) return;
    // Not run from its bundle: by script. The text goes in as arguments, never
    // as part of it: it's from the network.
    nx::app::run_program({{"/usr/bin/osascript", "-e", "on run argv",
                           "-e", "display notification (item 2 of argv) with title (item 1 of argv)",
                           "-e", "end run", "--", text(title), text(body)}});
}
void nx_ui_notify_withdraw(const char* tab) { if (tab && *tab) nx_mac_unnotify(tab); }

int nx_ui_choose_file(const char* title, const char* initial, int flags, nx_files_done done, void* ud) {
    if (testing()) return 0;        // nobody there to choose one
    nx_mac_choose_file(title, initial, flags, done, ud);
    return 1;
}

}  // extern "C"
