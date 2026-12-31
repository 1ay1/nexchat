// SPDX-License-Identifier: MIT
// /lastlog: the lines that match, in a tab of their own.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>
#include <utility>

#include "shell.hpp"

namespace nx::app {
namespace {

using client::Tab;

const char* why(const std::regex_error& e) {
    switch (e.code()) {
        case std::regex_constants::error_paren: return "a ( or ) is missing its other half";
        case std::regex_constants::error_brack: return "a [ or ] is missing its other half";
        case std::regex_constants::error_brace: return "a { or } is missing its other half";
        case std::regex_constants::error_badrepeat: return "there's nothing before a *, + or ? to repeat";
        case std::regex_constants::error_escape: return "a \\ is before something it can't be before";
        default: return "it isn't a regular expression";
    }
}

/// What's looked for, by itself: a job takes a copy along.
struct Wanted {
    std::string text;
    bool        exact = false, light = false;
    std::optional<std::regex> regex;

    /// Where in `line`, of plain text; nothing if it isn't.
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> in(const std::string& line) const {
        if (regex) try {
            std::smatch m;
            if (!std::regex_search(line, m, *regex)) return {};
            return std::pair{static_cast<std::size_t>(m.position()), static_cast<std::size_t>(m.length())};
        } catch (const std::regex_error&) {
            return {};   // too much work, on this line
        }
        const auto at = (exact ? line : irc::fold(line, irc::CaseMapping::ascii)).find(text);
        return at == line.npos ? std::nullopt : std::optional{std::pair{at, text.size()}};
    }
    /// The line as it's shown, or "".
    [[nodiscard]] std::string shown(const std::string& line) const {
        const auto plain = client::plain_text(line);
        const auto at = in(plain);
        if (!at) return {};
        if (!light) return line;
        return plain.substr(0, at->first) + "\x02\x03" "19" + plain.substr(at->first, at->second) + "\x0f" + plain.substr(at->first + at->second);
    }
};

void say_in(Tab to, const std::string& text) { nx_ui_print(key_of(to), ("\x03" "24*\x0f\t" + text).c_str(), std::time(nullptr), 0); }
void title(Tab to, const std::string& text, std::time_t at) { nx_ui_print(key_of(to), ("\x03" "22" + text + "\x0f").c_str(), at, 0); }

void open(Tab to) { results_tab(to, "(lastlog)"); }

// ── saved logs ──────────────────────────────────────────────────────────

/// The log files a mask has: `*` for the network, the tab, the day.
std::string any_day(std::string_view mask) {
    std::string out;
    for (std::size_t i = 0; i < mask.size(); ++i) {
        const char next = mask[i] == '%' && i + 1 < mask.size() ? mask[i + 1] : '\0';
        if (!next) {
            out += mask[i];
            continue;
        }
        ++i;
        if (next == '%') out += "%%";
        else if (!out.ends_with('*')) out += '*';
    }
    return out;
}

struct Found { std::string file; std::vector<std::string> lines; };

std::vector<Found> search_logs(const std::string& pattern, const Wanted& wanted) {
    namespace fs = std::filesystem;
    constexpr std::size_t most = 5000;
    // from the last folder that's the same for all of them
    const auto root = pattern.substr(0, pattern.substr(0, pattern.find('*')).rfind('/'));
    std::vector<std::string> files;
    std::error_code ec;
    for (fs::recursive_directory_iterator it{root, fs::directory_options::skip_permission_denied, ec}, end; !ec && it != end; it.increment(ec))
        if (std::error_code e; it->is_regular_file(e))
            if (auto path = it->path().generic_string(); client::mask_matches(pattern, path, irc::CaseMapping::ascii)) files.push_back(std::move(path));
    std::ranges::sort(files);
    std::vector<Found> all;
    std::size_t count = 0;
    for (const auto& file : files) {
        std::ifstream in{file, std::ios::binary};
        Found found{file.substr(std::min(root.size() + 1, file.size())), {}};
        for (std::string line; count < most && std::getline(in, line);) {
            if (line.ends_with('\r')) line.pop_back();
            if (auto shown = wanted.shown(client::to_utf8(line)); !shown.empty()) found.lines.push_back(std::move(shown)), ++count;
        }
        if (!found.lines.empty()) all.push_back(std::move(found));
    }
    return all;
}

void in_logs(Tab tab, Tab to, Wanted wanted) {
    auto& s = shell();
    const auto* b = s.buffer(tab);
    if (!b) return;
    const auto* plan = s.core->hub.plan(tab.net);
    const auto name = network_name(tab.net);
    auto pattern = log_path(any_day(s.core->prefs.text("irc_logmask")), name, plan && !plan->servers.empty() ? plan->servers.front().host : name,
                            tab.buffer == client::BufferId::server ? "server" : b->name, client::wall_clock());
    if (!std::filesystem::path{pattern}.is_absolute()) pattern = s.core->dir + "/" + pattern;
    open(to);
    say_in(to, "Searching your logs\xe2\x80\xa6");
    s.ask(Core::Work{[=, wanted = std::move(wanted)]() -> std::function<void()> {
        return [to, text = wanted.text, all = search_logs(pattern, wanted)] {
            if (!shell().tabs.contains(to)) return;
            nx_ui_clear(key_of(to), 0);
            for (const auto& [file, lines] : all) {
                title(to, file, std::time(nullptr));
                for (const auto& line : lines) nx_ui_print(key_of(to), line.c_str(), std::time(nullptr), 0);
            }
            if (all.empty()) say_in(to, "No log has \"" + text + "\"");
        };
    }});
}

}  // namespace

void results_tab(Tab to, const char* name) {
    auto& s = shell();
    if (!s.tabs.contains(to)) {
        s.tabs[to].name = name;
        nx_ui_buffer_new(key_of(to), key_of(to.net), NX_BUF_QUERY, name, 1);
    } else {
        nx_ui_clear(key_of(to), 0);
        nx_ui_buffer_focus(key_of(to));
    }
}

void lastlog(Tab tab, std::string_view args) {
    auto& s = shell();
    bool every = false, regex = false, logs = false, bouncer = false;
    Wanted wanted;
    const Tab to{tab.net, lastlog_buffer};
    const auto say = [&](const std::string& text) { say_in(s.front == to ? to : tab, text); };
    while (args.starts_with('-')) {
        auto rest = args;
        const auto flag = client::next_word(rest);
        if (flag == "-s") bouncer = true;
        else if (flag == "-a") every = true;
        else if (flag == "-l") logs = true;
        else if (flag == "-m") wanted.exact = true;
        else if (flag == "-r") regex = true;
        else if (flag == "-h") wanted.light = true;
        else if (flag != "--") break;   // the text begins with a dash
        args = rest;
        if (flag == "--") break;
    }
    if (args.empty()) return say("Usage: /lastlog [-a] [-l] [-s] [-h] [-m] [-r] [--] <string>");
    wanted.text = wanted.exact ? std::string{args} : irc::fold(args, irc::CaseMapping::ascii);
    if (regex) try {
        wanted.regex.emplace(std::string{args}, wanted.exact ? std::regex::ECMAScript : std::regex::ECMAScript | std::regex::icase);
    } catch (const std::regex_error& e) {
        return say("\"" + std::string{args} + "\": " + why(e));
    }

    s.searched = tab;
    if (bouncer) {   // what it finds comes to bouncer_happened()
        const auto* net = s.network(tab.net);
        if (!net || !net->has("soju.im/search")) return say("This server can't search its history (it takes soju).");
        std::string places;
        for (const auto& [id, b] : net->buffers())
            if (id != client::BufferId::server && (every || id == tab.buffer)) places += (places.empty() ? "" : ",") + b.name;
        if (places.empty()) return say("Type it in a channel or a private chat, or use -a for all of them.");
        open(to);
        return s.input(tab, "/bouncer search " + places + " " + std::string{args});
    }
    if (logs) return in_logs(tab, to, std::move(wanted));
    open(to);
    int found = 0;
    for (const auto& [from, shown] : s.tabs) {
        if (is_results(from) || (every ? false : from != tab)) continue;
        bool said = false;
        for (int i = 0, n = nx_ui_line_count(key_of(from)); i < n; ++i) {
            std::time_t at = 0;
            const char* raw = nx_ui_line_get(key_of(from), i, &at);
            if (!raw || !*raw) continue;
            const auto line = wanted.shown(raw);
            if (line.empty()) continue;
            if (every && !std::exchange(said, true)) title(to, shown.name, at);
            nx_ui_print(key_of(to), line.c_str(), at, 0);
            ++found;
        }
    }
    if (!found) say_in(to, "Nothing has \"" + std::string{args} + "\"");
}

}  // namespace nx::app
