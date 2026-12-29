// SPDX-License-Identifier: MIT
#pragma once
// What both programs take on the command line, where the settings are, and
// what's done with it all once the settings are read.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifndef _WIN32
#include <signal.h>
#endif

#include "../plugin/host.hpp"
#include "shell.hpp"

namespace nx::next {

struct Options {
    std::string              dir;
    std::vector<std::string> urls;
    std::string              command;           ///< without its /
    bool                     auto_connect = true, plugins = true;
    bool                     existing = false;  ///< for the nexchat that's running, if there's one
};

#ifdef __APPLE__
/// Where OpenSSL finds what it needs in nexchat.app (bundle-mac.cpp). Before there's a second thread.
void bundle_setup();
#endif

inline constexpr const char* help_text =
    "      --tui               Run in the terminal\n"
    "  -a, --no-auto           Don't connect to the networks set to connect at startup\n"
    "  -n, --no-plugins        Don't load plugins and scripts\n"
    "  -d, --cfgdir=PATH       Use PATH as the config folder\n"
    "  -u, --configdir         Print the config folder\n"
    "  -p, --plugindir         Print the folder plugins are loaded from\n"
    "  -c, --command=COMMAND   Run a command after starting, such as \"join #nexchat\"\n"
    "      --url=URL           Open an irc:// or ircs:// address\n"
    "  -e, --existing          Send the URL or command to a nexchat that is already running\n"
    "  -v, --version           Print the version\n"
    "  -h, --help              List the options\n";

#ifdef _WIN32
std::string config_dir();       // desktop-windows.cpp
#else
inline std::string config_dir() {
    if (const char* dir = std::getenv("XDG_CONFIG_HOME"); dir && *dir) return std::string{dir} + "/nexchat";
    const char* home = std::getenv("HOME");
    return std::string{home ? home : "."} + "/.config/nexchat";
}
#endif

/// Nothing if the program has said what it had to: end with `code`.
inline std::optional<Options> parse_options(const char* name, int argc, char** argv, int& code) {
    Options o;
    o.dir = config_dir();
    code = 0;
    bool say_dir = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        const auto value = [&](std::string_view option) -> const char* {
            if (a == option && i + 1 < argc) return argv[++i];
            if (option.starts_with("--") && a.starts_with(option) && a.size() > option.size() && a[option.size()] == '=') return argv[i] + option.size() + 1;
            return nullptr;
        };
        if (a == "-v" || a == "--version") return std::printf("%s %s\n", name, NX_VERSION), std::nullopt;
        if (a == "-h" || a == "--help") return std::printf("Usage: %s [options] [irc://server:port/channel ...]\n\n%s", name, help_text), std::nullopt;
        if (a == "-p" || a == "--plugindir") return std::puts(plugin::library_dir().c_str()), std::nullopt;
        if (a == "-u" || a == "--configdir") say_dir = true;
        else if (a == "-a" || a == "--no-auto") o.auto_connect = false;
        else if (a == "-n" || a == "--no-plugins") o.plugins = false;
        else if (a == "-e" || a == "--existing") o.existing = true;
        else if (a == "--tui" || a.starts_with("--minimize=")) continue;
        else if (a == "--minimize") i += i + 1 < argc && std::string_view{"012"}.contains(argv[i + 1]);     // HexChat's, in somebody's autostart
        else if (const char* dir = a == "-d" ? value("-d") : value("--cfgdir")) o.dir = dir;
        else if (const char* command = a == "-c" ? value("-c") : value("--command")) o.command = command;
        else if (const char* url = value("--url")) o.urls.emplace_back(url);
        else if (!a.starts_with('-')) o.urls.emplace_back(a);
        else return std::fprintf(stderr, "%s: no option %s\n", name, argv[i]), code = 2, std::nullopt;
    }
    // someone who comes from HexChat: a copy of theirs, once
    if (std::error_code none; o.dir == config_dir() && !std::filesystem::exists(o.dir, none))
        for (const char* name : {"hexchat", "HexChat"})
            if (const auto old = std::filesystem::path{o.dir}.parent_path() / name; std::filesystem::is_directory(old, none) && store::copy_folder(old, o.dir)) break;
    if (say_dir) return std::puts(o.dir.c_str()), std::nullopt;
#ifndef _WIN32
    ::signal(SIGPIPE, SIG_IGN);
#endif
#ifdef __APPLE__
    bundle_setup();
#endif
    std::error_code ec;
    std::filesystem::create_directories(o.dir, ec);
    if (ec) return std::fprintf(stderr, "%s: %s: %s\n", name, o.dir.c_str(), ec.message().c_str()), code = 1, std::nullopt;
    return o;
}

/// As if it was typed, without its /, in the tab that's looked at.
inline void run_command(const app::Core::Model& core, const std::string& command) {
    auto& s = app::shell();
    if (command.empty()) return;
    s.input(s.front ? *s.front : s.tabs.empty() ? client::Tab{core.blank, client::BufferId::server} : s.tabs.begin()->first, "/" + command);
}

/// The settings are read: what the command line asked for.
inline void begin(Options& o, app::Core::Model& core) {
    if (o.plugins) plugin::host().start(core);
    run_command(core, std::exchange(o.command, {}));
}

}  // namespace nx::next
