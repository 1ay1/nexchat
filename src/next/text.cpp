// SPDX-License-Identifier: MIT
// nexchat-text: the program without a screen, for the tests: what's printed
// goes to stdout, what comes on stdin is typed in the tab that was last in
// front. Not installed.

#include <iostream>
#include <map>
#include <string>

#include <poll.h>
#include <unistd.h>

#include <jaal/host/headless.hpp>

#include "bridge.h"
#include "bridge-bnc.h"
#include "options.hpp"

namespace nx::next {
namespace {

using app::Core, app::shell;

struct Tab { std::string name, input; std::vector<std::pair<std::string, time_t>> lines; };
std::map<nx_key, Tab> tabs;
nx_key front = 0;
Options options;

void say(std::string_view text, time_t at = 0) {
    std::string out;
    if (nx_core_pref_int("stamp_text") && at) {
        char stamp[16];
        std::strftime(stamp, sizeof stamp, "%H:%M ", std::localtime(&at));
        out = stamp;
    }
    out += client::plain_text(text);
    for (char& c : out)
        if (c == '\t') c = ' ';
    std::cout << out << std::endl;
}

struct Text {
    struct ToCore   { Core::Msg msg; };
    struct FromCore { Core::Out out; };
    struct Typed    { std::string line; };
    using Msg = std::variant<ToCore, FromCore, Typed>;
    using Cmd = jaal::Cmd<Msg>;
    using Sub = jaal::Sub<Msg>;
    using C = jaal::child<Core, Text, ToCore, FromCore>;
    struct Model { Core::Model core; std::vector<std::string> typed; };

    static Cmd init(Model& m) {
        app::attach(m.core);
        return Cmd::send(ToCore{Core::Open{options.dir, options.auto_connect, options.urls}});
    }
    static Cmd update(Model& m, ToCore c) {
        app::attach(m.core);
        Cmd did = C::update(m.core, std::move(c));
        if (std::exchange(shell().started, false)) begin(options, m.core);
        return settle(m, std::move(did));
    }
    static Cmd update(Model& m, FromCore c) {
        app::show(c.out);
        return settle(m, {});
    }
    static Cmd update(Model& m, Typed t) {
        app::attach(m.core);
        m.typed.push_back(std::move(t.line));
        return settle(m, {});
    }
    static Cmd settle(Model& m, Cmd did) {
        if (shell().done) return Cmd::quit();
        if (tabs.contains(front))   // what's typed before there's a tab waits for one
            for (const auto& line : std::exchange(m.typed, {})) nx_core_input(front, line.c_str());
        std::vector<Cmd> cmds;
        cmds.push_back(std::move(did));
        for (auto& ask : app::take_asks(tabs.contains(front) ? std::optional{app::tab_of(front)} : std::nullopt)) cmds.push_back(Cmd::send(ToCore{std::move(ask)}));
        return Cmd::batch(std::move(cmds));
    }
    static Sub subscribe(const Model& m) {
        std::vector<Sub> subs;
        subs.push_back(C::subscribe(m.core));
        subs.push_back(Sub::stream("stdin", [](jaal::Sink<Msg> out, std::stop_token stop) {
            std::string rest;
            while (!stop.stop_requested()) {
                pollfd p{0, POLLIN, 0};
                if (::poll(&p, 1, 100) <= 0) continue;
                char some[4096];
                const auto n = ::read(0, some, sizeof some);
                if (n <= 0) return;
                rest.append(some, static_cast<std::size_t>(n));
                for (std::size_t end; (end = rest.find('\n')) != rest.npos; rest.erase(0, end + 1)) out.send(Typed{rest.substr(0, end)});
            }
        }));
        return Sub::batch(std::move(subs));
    }
};

}  // namespace
}  // namespace nx::next

int main(int argc, char** argv) {
    using namespace nx::next;
    int code = 0;
    auto parsed = parse_options("nexchat", argc, argv, code);
    if (!parsed) return code;
    options = std::move(*parsed);
    jaal::headless<Text, jaal::event_of_t<Text>, jaal::platform::steady_clock> program;
    while (!program.quit()) (void)program.run_until_idle(std::chrono::milliseconds{200});
    return std::move(program).finish();
}

using namespace nx::next;

extern "C" {

void nx_ui_buffer_new(nx_key buf, nx_key, int, const char* name, int focus) {
    tabs[buf].name = name;
    if (focus || !tabs.contains(front)) front = buf;
}
void nx_ui_buffer_free(nx_key buf) {
    tabs.erase(buf);
    if (front == buf) front = tabs.empty() ? 0 : tabs.begin()->first;
}
void nx_ui_buffer_rename(nx_key buf, const char* name) { tabs[buf].name = name; }
void nx_ui_buffer_focus(nx_key buf) { if (tabs.contains(buf)) front = buf; }
void nx_ui_buffer_activity(nx_key, int) {}
void nx_ui_buffer_joined(nx_key, int) {}
void nx_ui_buffer_topic(nx_key, const char*) {}
void nx_ui_buffer_modes(nx_key, const char*) {}
void nx_ui_buffer_typing(nx_key, const char*) {}
void nx_ui_print(nx_key buf, const char* text, time_t at, int) {
    tabs[buf].lines.emplace_back(text, at);
    say(text, at);
}
void nx_ui_clear(nx_key buf, int) { tabs[buf].lines.clear(); }
void nx_ui_sending(nx_key) {}
const char* nx_ui_input_get(nx_key buf) { return tabs[buf].input.c_str(); }
int  nx_ui_input_cursor(nx_key) { return 0; }
void nx_ui_input_set(nx_key buf, const char* text) { tabs[buf].input = text; }
void nx_ui_input_set_cursor(nx_key, int, int) {}
int  nx_ui_line_count(nx_key buf) { return static_cast<int>(tabs[buf].lines.size()); }
const char* nx_ui_line_get(nx_key buf, int i, time_t* at) {
    const auto& line = tabs[buf].lines[static_cast<std::size_t>(i)];
    if (at) *at = line.second;
    return line.first.c_str();
}
int  nx_ui_joinpart(nx_key, int, const char*, time_t) { return 0; }
void nx_ui_notify(const char* title, const char* body, const char*) { std::cout << "NOTIFY " << title << ": " << body << std::endl; }
void nx_ui_notify_withdraw(const char*) {}
void nx_ui_window(int) {}
int  nx_ui_hidden(void) { return 0; }
int  nx_ui_focused(void) { return 0; }
void nx_ui_bell(void) {}
void nx_ui_menus_changed(void) {}
void nx_ui_print_older(nx_key buf, const char* text, time_t at, int kind) { nx_ui_print(buf, text, at, kind); }
void nx_ui_older_done(nx_key, int) {}
void nx_ui_reply_pick(nx_key, const char*) {}
int  nx_ui_react(nx_key, const char*, const char*, const char*) { return 0; }
void nx_ui_users_clear(nx_key) {}
void nx_ui_user_set(nx_key, const char*, char, int, int, int, const char*) {}
void nx_ui_user_remove(nx_key, const char*) {}
void nx_ui_users_count(nx_key, int, int) {}
void nx_ui_network_new(nx_key, const char*) {}
void nx_ui_network_free(nx_key) {}
void nx_ui_network_name(nx_key, const char*) {}
void nx_ui_network_nick(nx_key, const char*) {}
void nx_ui_network_state(nx_key, int, int) {}
void nx_ui_network_lag(nx_key, double) {}
void nx_ui_network_away(nx_key, int) {}
void nx_ui_message(const char* text, int) { say(text); }
void nx_ui_prompt(const char* title, const char*, nx_str_done done, void* ud) { say(title), done(ud, 0, nullptr); }
void nx_ui_confirm(const char* message, nx_yes_done done, void* ud) { say(message), done(ud, 0); }
int  nx_ui_choose_file(const char*, const char*, int, nx_files_done, void*) { return 0; }
void nx_ui_flash(void) {}
void nx_ui_open_network_list(void) {}
void nx_ui_chanlist_begin(nx_key) {}
void nx_ui_chanlist_add(nx_key, const char*, int, const char*) {}
void nx_ui_chanlist_end(nx_key) {}
void nx_ui_lists_changed(void) {}
void nx_ui_dcc_changed(void) {}
int  nx_ui_open_transfers(int) { return 0; }
void nx_ui_rawlog(nx_key, const char*, int) {}
void nx_ui_url_added(void) {}
void nx_ui_mentions_changed(void) {}
void nx_ui_plugins_changed(void) {}
void nx_ui_ban_add(nx_key, int, const char*, const char*, const char*) {}
void nx_ui_ban_end(nx_key) {}
void nx_ui_bouncer_changed(void) {}
void nx_ui_open_bouncer(int) { say("[the Bouncer window]"); }

}  // extern "C"
