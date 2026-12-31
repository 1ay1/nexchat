// SPDX-License-Identifier: MIT
// The commands that are neither a network's nor Core's: what they do is on
// the screen, or with the plugins.
#include <algorithm>
#include <memory>
#include <ranges>
#include <utility>

#include "../../plugin/host.hpp"
#include "../command_docs.hpp"
#include "shell.hpp"

namespace nx::app {
namespace {

using client::Tab, client::next_word;

bool same(std::string_view a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::ascii); }

/// A word, or "several in quotes".
std::string quoted(std::string_view& rest) {
    while (rest.starts_with(' ')) rest.remove_prefix(1);
    if (!rest.starts_with('"')) return std::string{next_word(rest)};
    rest.remove_prefix(1);
    const auto end = std::min(rest.find('"'), rest.size());
    std::string out{rest.substr(0, end)};
    rest.remove_prefix(std::min(end + 1, rest.size()));
    return out;
}

// ── questions ───────────────────────────────────────────────────────────

struct Question { Tab tab; std::string command; };

/// /getstr <default> <command> <question>, and /getint
void ask_for(Tab tab, std::string_view args) {
    const auto first = quoted(args), command = quoted(args), question = quoted(args);
    if (question.empty()) return star(tab, "Usage: /getstr <default> <command> <question>");
    nx_ui_prompt(question.c_str(), first.c_str(), [](void* ud, int ok, const char* text) {
        const std::unique_ptr<Question> q{static_cast<Question*>(ud)};
        if (ok) shell().input(q->tab, "/" + q->command + " " + (text ? text : ""));
    }, new Question{tab, command});
}

/// /getbool <command> <title> <question>
void ask_yes(Tab tab, std::string_view args) {
    const auto command = quoted(args), title = quoted(args), question = quoted(args);
    if (question.empty()) return star(tab, "Usage: /getbool <command> <title> <question>");
    nx_ui_confirm(question.c_str(), [](void* ud, int yes) {
        const std::unique_ptr<Question> q{static_cast<Question*>(ud)};
        shell().input(q->tab, "/" + q->command + (yes ? " 1" : " 0"));
    }, new Question{tab, command});
}

/// /getfile [-folder] [-multi] [-save] <command> <title> [<initial>]
void ask_file(Tab tab, std::string_view args) {
    int flags = 0;
    auto command = quoted(args);
    for (; command.starts_with('-'); command = quoted(args))
        flags |= same(command, "-folder") ? NX_FILE_FOLDER : same(command, "-multi") ? NX_FILE_MULTI : same(command, "-save") ? NX_FILE_SAVE : 0;
    const auto title = quoted(args), initial = quoted(args);
    if (title.empty()) return star(tab, "Usage: /getfile [-folder] [-multi] [-save] <command> <title> [<initial>]");
    auto q = std::make_unique<Question>(tab, command);
    const auto got = [](void* ud, const char* path) {
        auto* question = static_cast<Question*>(ud);
        if (path) shell().input(question->tab, "/" + question->command + " \"" + path + "\"");
        else delete question;
    };
    if (nx_ui_choose_file(title.c_str(), initial.c_str(), flags, got, q.get())) return (void)q.release();
    nx_ui_prompt(title.c_str(), initial.c_str(), [](void* ud, int ok, const char* text) {
        const std::unique_ptr<Question> asked{static_cast<Question*>(ud)};
        if (ok && text && *text) shell().input(asked->tab, "/" + asked->command + " \"" + text + "\"");
    }, q.release());
}

// ── the window ──────────────────────────────────────────────────────────

/// /menu [-t<state>] [-e<enabled>] [other flags] ADD|DEL <path> [<command>] [<command when it's off>]
void menu(std::string_view args) {
    auto& items = shell().menu;
    int state = -1;
    bool enabled = true;
    auto word = quoted(args);
    for (; word.starts_with('-') && word.size() > 1; word = quoted(args)) {
        if (word[1] == 't') state = word.ends_with('0') ? 0 : 1;
        if (word[1] == 'e') enabled = !word.ends_with('0');
    }
    const auto path = quoted(args);
    if (path.empty()) return;
    const auto under = [&](const Shell::MenuItem& i) { return i.path == path || i.path.starts_with(path + "/"); };
    if (same(word, "DEL")) std::erase_if(items, under);
    if (same(word, "ADD")) {
        std::erase_if(items, [&](const auto& i) { return i.path == path; });
        auto on = quoted(args), off = quoted(args);
        items.push_back({path, std::move(on), std::move(off), state, enabled});
    }
    nx_ui_menus_changed();
}

/// /gui SHOW, HIDE, FOCUS, FLASH, COLOR <n>, MENU TOGGLE, MSGBOX <text>
void gui(Tab tab, std::string_view args) {
    const auto what = next_word(args);
    const auto key = key_of(tab);
    if (same(what, "SHOW") || same(what, "FOCUS")) nx_ui_buffer_focus(key), nx_ui_window(1);
    else if (same(what, "HIDE")) nx_ui_window(0);
    else if (same(what, "FLASH")) nx_ui_flash();
    else if (same(what, "COLOR") && !args.empty()) nx_ui_buffer_activity(key, std::clamp(args.front() - '0', 0, 3));
    else if (same(what, "MSGBOX")) nx_ui_message(std::string{args}.c_str(), 0);
    else if (same(what, "MENU") && same(args, "TOGGLE"))
        shell().ask(Core::SetPref{"gui_hide_menu", shell().core->prefs.on("gui_hide_menu") ? "0" : "1"});
    else if (!same(what, "APPLY") && !same(what, "ATTACH") && !same(what, "DETACH") && !same(what, "ICONIFY"))
        star(tab, "Usage: /gui SHOW|HIDE|FOCUS|FLASH|COLOR <n>|MENU TOGGLE|MSGBOX <text>");
}

/// The row under the user list: /addbutton <name> <action>, /delbutton <name>
void button(Tab tab, std::string_view args, bool add) {
    const auto name = quoted(args);
    if (name.empty() || (add && args.empty())) return star(tab, add ? "Usage: /addbutton <name> <action>" : "Usage: /delbutton <name>");
    auto all = shell().lists[NX_LIST_BUTTONS];
    const auto had = std::erase_if(all, [&](const auto& b) { return same(b.first, name); });
    if (add) all.emplace_back(name, args);
    else if (had == 0) return star(tab, "There's no button " + name);
    std::vector<const char*> names, commands;
    for (const auto& [n, c] : all) names.push_back(n.c_str()), commands.push_back(c.c_str());
    nx_list_save(NX_LIST_BUTTONS, names.data(), commands.data(), static_cast<int>(all.size()));
}

void clear(Tab tab, std::string_view args) {
    if (same(args, "ALL")) {
        for (const auto& [t, unused] : shell().tabs) nx_ui_clear(key_of(t), 0);
        return;
    }
    int lines = 0;   // of the end: -3 for those of the start
    for (auto rest = args; const char d : next_word(rest)) if (d >= '0' && d <= '9' && lines < 100'000) lines = lines * 10 + d - '0';
    if (args.starts_with('-')) lines = -lines;
    nx_ui_clear(key_of(tab), lines);
}

// ── help ────────────────────────────────────────────────────────────────

/// As many as fit in a line, then the next.
void columns(Tab tab, std::string_view title, const std::vector<std::string>& names) {
    if (names.empty()) return;
    star(tab, std::string{title});
    std::string line;
    for (const auto& name : names) {
        if (line.size() + name.size() > 76) echo(tab, "\t" + std::exchange(line, ""));
        line += (line.empty() ? "" : "  ") + name;
    }
    echo(tab, "\t" + line);
}

void help(Tab tab, std::string_view args) {
    const auto what = next_word(args);
    const auto plugins = plugin::host().commands();
    if (what.empty()) {
        std::vector<std::string> ours, own;
        for (const auto& c : command_docs()) ours.emplace_back(c.name);
        for (const auto& [name, unused] : shell().core->commands) own.push_back(irc::fold(name, irc::CaseMapping::ascii));
        std::ranges::sort(own);
        own.erase(std::ranges::unique(own).begin(), own.end());
        columns(tab, "Commands:", ours);
        columns(tab, "Yours:", own);
        columns(tab, "From plugins and scripts:", plugins);
        return star(tab, "Type /help <command> for what one does, or /help -l for them all");
    }
    if (same(what, "-l")) {
        for (const auto& c : command_docs()) echo(tab, "/" + std::string{c.name} + "\t" + std::string{c.what});
        for (const auto& name : plugins)
            if (const auto* h = plugin::host().command(name)) echo(tab, "/" + name + "\t" + h->help);
        return;
    }
    const auto name = what.starts_with('/') ? what.substr(1) : what;
    bool any = false;
    for (const auto& [theirs, command] : shell().core->commands)
        if (same(theirs, name)) star(tab, "/" + std::string{name} + " is yours: " + command), any = true;
    if (const auto* h = plugin::host().command(name)) {
        star(tab, h->help.empty() ? "/" + std::string{name} + " is a plugin's, which doesn't say more" : h->help);
        any = true;
    }
    if (const auto* c = command_doc(name)) {
        star(tab, "Usage: /" + std::string{c->name} + (c->usage.empty() ? "" : " " + std::string{c->usage}));
        star(tab, std::string{c->what});
        if (!c->example.empty()) star(tab, "For example: " + std::string{c->example});
        any = true;
    }
    if (!any) star(tab, "There's no command /" + std::string{name});
}

/// A command one slip away: a letter too many, too few, wrong, or two swapped.
std::string_view close_to(std::string_view typed) {
    if (typed.size() < 3) return {};
    const auto one_off = [](std::string_view a, std::string_view b) {
        std::size_t i = 0, k = 0;
        while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
        while (k < a.size() - i && k < b.size() - i && a[a.size() - 1 - k] == b[b.size() - 1 - k]) ++k;
        const auto x = a.substr(i, a.size() - i - k), y = b.substr(i, b.size() - i - k);
        return std::max(x.size(), y.size()) == 1 || (x.size() == 2 && y.size() == 2 && x[0] == y[1] && x[1] == y[0]);
    };
    for (const bool common : {true, false})
        for (const auto& c : command_docs())
            if (c.common == common && one_off(typed, c.name)) return c.name;
    return {};
}

// ── plugins ─────────────────────────────────────────────────────────────

/// `~` is home; a name alone is in addons/, else where the plugins that come with nexchat are.
std::string find_file(std::string_view name) {
    namespace fs = std::filesystem;
    if (name.starts_with("~/"))
        if (const char* home = std::getenv("HOME")) return home + std::string{name.substr(1)};
    if (name.find_first_of("/\\") != name.npos) return std::string{name};
    std::error_code ec;
    for (const auto& dir : {shell().core->dir + "/addons", plugin::library_dir()})
        if (const auto path = fs::path{dir} / name; fs::exists(path, ec)) return path.string();
    return std::string{name};
}

bool is_library(std::string_view name) { return name.ends_with(".so") || name.ends_with(".dll") || name.ends_with(".dylib"); }

/// A script has been taken by the plugin for its language before this.
void load(Tab tab, std::string_view args) {
    auto name = quoted(args);
    if (name == "-e") {
        const auto text = store::read_file(find_file(quoted(args)));
        if (!text) return star(tab, text.error());
        for (std::string_view rest = *text; !rest.empty();) {
            auto line = client::next_item(rest, '\n');
            if (line.ends_with('\r')) line.remove_suffix(1);
            if (!line.empty()) shell().input(tab, (line.starts_with('/') ? "" : "/") + std::string{line});
        }
        return;
    }
    if (name.empty()) return star(tab, "Usage: /load [-e] <file>");
    if (!is_library(name)) return star(tab, "No plugin here knows what to do with " + name);
    if (const auto did = plugin::host().load(find_file(name), std::string{args}); !did) star(tab, did.error());
}

void unload(Tab tab, std::string_view args, bool again) {
    const auto name = quoted(args);
    if (name.empty()) return star(tab, again ? "Usage: /reload <name>" : "Usage: /unload <name>");
    const auto did = again ? plugin::host().reload(name) : plugin::host().unload(name);
    if (!did) star(tab, did.error());
}

}  // namespace

void command(const Core::Command& c) {
    auto& s = shell();
    const auto& name = c.name;
    std::string_view args = c.args;
    if (name == "echo") {
        echo(c.tab, with_codes(args));
    } else if (name == "clear") {
        clear(c.tab, args);
    } else if (name == "getstr" || name == "getint") {
        ask_for(c.tab, args);
    } else if (name == "getbool") {
        ask_yes(c.tab, args);
    } else if (name == "getfile") {
        ask_file(c.tab, args);
    } else if (name == "url") {
        nx_core_open_url(c.args.c_str());
    } else if (name == "lastlog") {
        lastlog(c.tab, args);
    } else if (name == "catchup") {
        catch_up(c.tab);
    } else if (name == "bouncer") {
        bouncer_command(c);
    } else if (name == "help") {
        help(c.tab, args);
    } else if (name == "load") {
        load(c.tab, args);
    } else if (name == "unload" || name == "reload") {
        unload(c.tab, args, name == "reload");
    } else if (name == "menu") {
        menu(args);
    } else if (name == "gui") {
        gui(c.tab, args);
    } else if (name == "addbutton" || name == "delbutton") {
        button(c.tab, args, name == "addbutton");
    } else if (name == "settab") {
        if (!args.empty()) nx_ui_buffer_rename(key_of(c.tab), c.args.c_str());
    } else if (name == "splay") {
        if (args.empty()) star(c.tab, "Usage: /splay <soundfile>");
        else nx_sound_play(quoted(args).c_str());
    } else if (name == "tray") {
        if (same(quoted(args), "-b")) {
            const auto title = quoted(args);
            const auto it = s.tabs.find(c.tab);
            nx_ui_notify(title.c_str(), std::string{args}.c_str(), (network_name(c.tab.net) + "\t" + (it == s.tabs.end() ? "" : it->second.name)).c_str());
        }
    } else if (name == "settext") {
        nx_ui_input_set(key_of(c.tab), c.args.c_str());
    } else if (name == "setcursor") {
        const bool by = args.starts_with('-') || args.starts_with('+');
        nx_ui_input_set_cursor(key_of(c.tab), by, std::atoi(c.args.c_str() + (args.starts_with('+') ? 1 : 0)));
    } else if (name == "killall") {
        s.ask(Core::Quit{});
    } else if (name == "uselect") {
        // the user list's selection is the person's
    } else if (!look_up_command(c)) {
        // a server's own command
        const auto* net = s.network(c.tab.net);
        const auto guess = close_to(name);   // connected, it may be the server's: /time isn't /timer
        if (!net || !net->online()) return star(c.tab, "There's no command /" + name + (guess.empty() ? ": /help lists them" : ". Did you mean /" + std::string{guess} + "?"));
        auto raw = name;
        for (char& l : raw) if (l >= 'a' && l <= 'z') l = static_cast<char>(l - 32);
        s.input(c.tab, "/quote " + raw + (args.empty() ? "" : " " + c.args));
    }
}

}  // namespace nx::app
