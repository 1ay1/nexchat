// SPDX-License-Identifier: MIT
// The files the window's Settings menu edits (lists.h): menus and buttons,
// text events, sounds, keys, colours. What's changed is Core's to write.
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <mmsystem.h>
#else
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../../plugin/host.hpp"
#include "shell.hpp"

namespace nx::app {
namespace {

using File = Core::File;
using Pairs = Shell::Pairs;

struct List { File file; Pairs defaults; };

/// In lists.h's order, and what's in them for who has no such file.
const List& list_of(int which) {
    static const std::array<List, NX_LISTS> all{{
        {File::replaces, {{"teh", "the"}}},
        {File::ctcp_replies, {}},
        {File::tab_buttons, {{"WhoIs", "whois %s %s"}, {"Send", "send %s"}, {"Chat", "dcc chat %s"}, {"Clear", "clear"}, {"Ping", "ping %s"}}},
        {File::url_handlers, {}},
        {File::commands, {}},   // Core has them
        {File::buttons, {{"Op", "op %a"}, {"DeOp", "deop %a"}, {"Ban", "ban %s"}, {"Kick", "getstr \"bye\" \"kick %s\" \"Why %s is kicked:\""},
                         {"Send File", "send %s"}, {"Dialog", "query %s"}}},
        {File::popups, {{"Open Dialog Window", "QUERY %s"}, {"WhoIs", "WHOIS %s %s"}, {"Add to Friends", "NOTIFY %s"}, {"Ignore", "ignore %s!*@* ALL"},
                        {"SUB", "Operator Actions"}, {"Give Ops", "OP %a"}, {"Take Ops", "DEOP %a"}, {"Give Voice", "VOICE %a"},
                        {"Take Voice", "DEVOICE %a"}, {"SEP", ""}, {"Kick", "KICK %s"}, {"Ban", "BAN %s"}, {"Kick and Ban", "KICKBAN %s"}, {"ENDSUB", ""}}},
        {File::user_menu, {{"Leave Channel", "part"}, {"Join Channel...", "getstr # join \"Enter Channel to Join:\""}, {"Server Links", "quote LINKS"},
                           {"Ping Server", "ping"}, {"TOGGLE Hide Version", "irc_hide_version"}}},
    }};
    return all[static_cast<std::size_t>(which)];
}

/// A line break would begin another key.
std::string one_line(const char* s) {
    std::string out = s ? s : "";
    std::ranges::replace_if(out, [](char c) { return c == '\n' || c == '\r'; }, ' ');
    return out;
}

std::string_view text_of(File f) { return shell().core->text[std::to_underlying(f)]; }

template <class F> void each_line(std::string_view text, F&& f) {
    while (!text.empty()) {
        auto line = client::next_item(text, '\n');
        if (line.ends_with('\r')) line.remove_suffix(1);
        f(line);
    }
}

int event_named(std::string_view name) {
    const auto it = std::ranges::find(text_events, name, &TextEvent::name);
    return it == std::end(text_events) ? -1 : static_cast<int>(it - std::begin(text_events));
}

void load_sounds(std::string_view text) {
    auto& sounds = shell().sounds;
    sounds.clear();
    int event = -1;
    each_line(text, [&](std::string_view line) {
        if (line.starts_with("event=")) event = event_named(line.substr(6));
        else if (line.starts_with("sound=") && event >= 0 && line.size() > 6) sounds[std::exchange(event, -1)] = line.substr(6);
    });
}

// "color_19 = dddd 3333 3333"; the interface's own begin at 256
void load_colors(std::string_view text) {
    auto& s = shell();
    s.colors.fill(-1);
    s.other_colors.clear();
    each_line(text, [&](std::string_view line) {
        int n = -1;
        unsigned r = 0, g = 0, b = 0;
        if (std::sscanf(std::string{line}.c_str(), "color_%d = %4x %4x %4x", &n, &r, &g, &b) == 4) {
            if (n >= 256) n += 32 - 256;
            if (n >= 0 && n < NX_COLORS) s.colors[static_cast<std::size_t>(n)] = static_cast<int>((r >> 8) << 16 | (g >> 8) << 8 | b >> 8);
        } else if (!line.empty()) {
            s.other_colors.append(line).append("\n");
        }
    });
}

}  // namespace

void load_settings() {
    auto& s = shell();
    s.events.load(text_of(File::events));
    load_keys(text_of(File::keys));
    load_sounds(text_of(File::sounds));
    load_colors(text_of(File::colors));
    for (int i = 0; i < NX_LISTS; ++i) {
        auto& list = s.lists[static_cast<std::size_t>(i)];
        list = i == NX_LIST_COMMANDS ? s.core->commands : parse_pairs(text_of(list_of(i).file));
        if (list.empty()) list = list_of(i).defaults;
    }
}

bool run_program(std::vector<std::vector<std::string>> any_of) {
#ifdef _WIN32
    for (const auto& args : any_of) {
        // a batch file is read by cmd.exe, which has its own idea of quotes
        auto name = args.front();
        std::ranges::transform(name, name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        if (name.contains(".bat") || name.contains(".cmd")) continue;
        std::string line;
        for (const auto& a : args) {   // as CommandLineToArgvW takes it apart
            line += line.empty() ? "\"" : " \"";
            std::size_t slashes = 0;
            for (const char c : a) {
                if (c == '"') line.append(slashes + 1, '\\');
                slashes = c == '\\' ? slashes + 1 : 0;
                line += c;
            }
            line.append(slashes, '\\');
            line += '"';
        }
        auto wide = std::filesystem::path{std::u8string{line.begin(), line.end()}}.wstring();
        STARTUPINFOW how{};
        how.cb = sizeof how;
        PROCESS_INFORMATION it{};
        if (!::CreateProcessW(nullptr, wide.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &how, &it)) continue;
        ::CloseHandle(it.hThread);
        ::CloseHandle(it.hProcess);
        return true;
    }
    return false;
#else
    std::vector<std::vector<char*>> all;   // before the fork: nothing is allocated after it
    for (auto& args : any_of) {
        auto& argv = all.emplace_back();
        for (auto& a : args) argv.push_back(a.data());
        argv.push_back(nullptr);
    }
    // twice removed, so it's nobody's zombie
    const pid_t child = ::fork();
    if (child < 0) return false;
    if (child == 0) {
        if (::fork() == 0) {
            ::setsid();
            if (const int none = ::open("/dev/null", O_RDWR); none >= 0)
                for (int fd = 0; fd < 3; ++fd) ::dup2(none, fd);
            for (const auto& argv : all) ::execvp(argv[0], argv.data());   // back only if it isn't there
        }
        ::_exit(0);
    }
    int status = 0;
    return ::waitpid(child, &status, 0) == child;
#endif
}

void play_event(int event) {
    if (const auto it = shell().sounds.find(event); it != shell().sounds.end()) nx_sound_play(it->second.c_str());
}

std::vector<Core::Msg> take_asks(std::optional<client::Tab> front) {
    auto& s = shell();
    std::vector<Core::Msg> out;
    // the list as edited goes before what's asked of it (connect)
    if (s.rows) out.push_back(Core::SetNetworks{*std::exchange(s.rows, std::nullopt)});
    looked_at(front);
    if (front != s.front) {
        s.front = front;
        if (front)
            if (const auto it = s.tabs.find(*front); it != s.tabs.end()) {
                it->second.weight = Line::Weight::none;
                nx_ui_notify_withdraw((network_name(front->net) + "\t" + it->second.name).c_str());
            }
        s.ask(Core::Focus{front});
        if (front) (void)plugin::host().printing(*front, "Focus Tab", {}, client::wall_clock());
    }
    if (!s.core->late->empty()) s.ask(Core::Settle{});   // a plugin ran something outside of an update of Core's
    if (!s.kept.empty()) s.ask(Core::Keep{std::exchange(s.kept, {})});
    for (const auto& ask : s.asks)
        if (const auto* set = std::get_if<Core::SetPref>(&ask)) s.on_their_way.push_back(*set);
    std::ranges::move(std::exchange(s.asks, {}), std::back_inserter(out));
    return out;
}

}  // namespace nx::app

using namespace nx::app;

extern "C" {

int  nx_list_count(int which) { return static_cast<int>(shell().lists[static_cast<std::size_t>(which)].size()); }
void nx_list_get(int which, int i, const char** name, const char** cmd) {
    const auto& list = shell().lists[static_cast<std::size_t>(which)];
    const bool there = i >= 0 && static_cast<std::size_t>(i) < list.size();
    *name = there ? list[static_cast<std::size_t>(i)].first.c_str() : "";
    *cmd = there ? list[static_cast<std::size_t>(i)].second.c_str() : "";
}
int nx_list_save(int which, const char* const* names, const char* const* cmds, int n) {
    auto& s = shell();
    Pairs list;
    std::string text;
    for (int i = 0; i < n; ++i) {
        const auto& [name, cmd] = list.emplace_back(one_line(names[i]), one_line(cmds[i]));
        text += "NAME " + name + "\nCMD " + cmd + "\n\n";
    }
    s.lists[static_cast<std::size_t>(which)] = std::move(list);
    s.ask(Core::SetFile{list_of(which).file, std::move(text)});
    nx_ui_menus_changed();
    return 1;
}

int  nx_event_count(void) { return static_cast<int>(std::size(text_events)); }
void nx_event_get(int i, const char** name, const char** text) {
    *name = text_events[static_cast<std::size_t>(i)].name.data();
    *text = shell().events.line(i).c_str();
}
const char* nx_event_arg(int i, int k) { return k >= 0 && k < text_events[static_cast<std::size_t>(i)].args ? "" : nullptr; }
int  nx_event_set(int i, const char* text) { return shell().events.set(i, text); }
void nx_events_save(void) { shell().ask(Core::SetFile{Core::File::events, shell().events.conf()}); }

const char* nx_sound_get(int i) {
    const auto it = shell().sounds.find(i);
    return it == shell().sounds.end() ? "" : it->second.c_str();
}
void nx_sound_set(int i, const char* file) {
    auto& s = shell();
    if (auto name = one_line(file); name.empty()) s.sounds.erase(i);
    else s.sounds[i] = std::move(name);
    std::string text;
    for (const auto& [event, sound] : s.sounds)
        text.append("event=").append(text_events[static_cast<std::size_t>(event)].name).append("\nsound=").append(sound).append("\n\n");
    s.ask(Core::SetFile{Core::File::sounds, std::move(text)});
}
void nx_sound_play(const char* file) {
    if (!file || !*file) return;
    std::filesystem::path path{file};
    if (path.is_relative()) path = std::filesystem::path{shell().core->dir} / "sounds" / path;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return;
#ifdef _WIN32
    ::PlaySoundW(path.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
#else
    const auto p = path.string();
#ifdef __APPLE__
    run_program({{"afplay", p}});
#else
    run_program({{"pw-play", p}, {"paplay", p}, {"play", "-q", p}, {"aplay", "-q", p}});
#endif
#endif
}

int nx_keys_save(const char* const* cells, int rows) {
    std::string text;
    for (int i = 0; i < rows; ++i, cells += 4) {
        text += "ACCEL=" + one_line(cells[0]) + "\n" + one_line(cells[1]) + "\n";
        for (int k = 1; k <= 2; ++k) {
            const auto data = one_line(cells[k + 1]);
            text += "D" + std::to_string(k) + (data.empty() ? "!" : ":" + data) + "\n";
        }
        text += "\n";
    }
    load_keys(text);
    nx_core_keybinds_default();
    shell().ask(Core::SetFile{Core::File::keys, std::move(text)});
    return 1;
}

int  nx_color_get(int i) { return i >= 0 && i < NX_COLORS ? shell().colors[static_cast<std::size_t>(i)] : -1; }
void nx_color_set(int i, int rgb) {
    if (i < 0 || i >= NX_COLORS) return;
    auto& s = shell();
    s.colors[static_cast<std::size_t>(i)] = rgb;
    std::string text = s.other_colors;
    for (int k = 0; k < NX_COLORS; ++k) {
        const int c = s.colors[static_cast<std::size_t>(k)];
        if (c < 0) continue;
        char line[64];
        std::snprintf(line, sizeof line, "color_%d = %04x %04x %04x\n", k < 32 ? k : k - 32 + 256,
                      static_cast<unsigned>((c >> 16 & 255) * 257), static_cast<unsigned>((c >> 8 & 255) * 257), static_cast<unsigned>((c & 255) * 257));
        text += line;
    }
    s.ask(Core::SetFile{Core::File::colors, std::move(text)});
}

void nx_core_free(void* p) { std::free(p); }

}  // extern "C"
