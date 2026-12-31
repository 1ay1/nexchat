// SPDX-License-Identifier: MIT
// What the UI asks (fe-core/bridge.h's nx_core_*): tabs, people, settings,
// what's typed. Reading is from Core's model; doing is a message to it.
#include <algorithm>
#include <cstring>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#include "../../plugin/host.hpp"
#include "../../bouncer/process.hpp"
#include "../command_docs.hpp"
#include "../link_command.hpp"
#include "shell.hpp"

namespace nx::app {

using client::BufferId, client::NetId, client::Tab, client::next_word;

Shell& shell() {
    static Shell s;
    return s;
}

// a network's key, and above it those of its tabs. All even: an odd one is a
// tab of the UI's own (the raw log)
constexpr int tab_bits = 20;
nx_key key_of(NetId net) { return static_cast<nx_key>(std::to_underlying(net)) << tab_bits; }
nx_key key_of(Tab t) { return key_of(t.net) | (static_cast<nx_key>(std::to_underlying(t.buffer)) + 1) << 1; }
Tab tab_of(nx_key key) {
    const auto low = static_cast<std::uint32_t>(key & ((1u << tab_bits) - 1)) >> 1;
    return {static_cast<NetId>(key >> tab_bits), static_cast<BufferId>(low ? low - 1 : 0)};
}

void load_terminal(std::string_view text) {
    while (!text.empty()) {
        auto line = client::next_item(text, '\n');
        if (line.ends_with('\r')) line.remove_suffix(1);
        const auto eq = line.find('=');
        if (eq != line.npos && !line.starts_with('#')) shell().terminal.emplace_back(line.substr(0, eq), line.substr(eq + 1));
    }
}

namespace {

std::string_view view(const char* s) { return s ? s : ""; }

/// Set a moment ago, and not in the model yet.
const Core::SetPref* pending(std::string_view name) {
    const auto& asks = shell().asks;
    for (const auto& ask : asks | std::views::reverse)
        if (const auto* set = std::get_if<Core::SetPref>(&ask); set && set->name == name) return set;
    for (const auto& set : shell().on_their_way | std::views::reverse)
        if (set.name == name) return &set;
    return nullptr;
}

std::string pref(std::string_view name) {
    if (const auto* set = pending(name)) return set->value;
    return shell().core ? shell().core->prefs.text(name) : "";
}

/// As the person has it, with the command character for '/'.
void typed(Tab tab, std::string_view text) {
    if (tab.buffer == lastlog_buffer) tab = shell().searched;   // what's typed there is for the tab it's about
    const char slash = nx_core_cmd_char();
    if (text.size() > 1 && text[0] == slash && text[1] == slash) return shell().input(tab, "/say " + std::string{text.substr(1)});
    if (!text.empty() && text[0] == slash) {
        auto rest = text.substr(1);
        // the Channel List, not a thousand lines
        if (irc::same_name(next_word(rest), "list", irc::CaseMapping::ascii) && shell().network(tab.net) && shell().network(tab.net)->online())
            return nx_core_chanlist_refresh(key_of(tab.net), std::string{rest}.c_str());
        return shell().input(tab, "/" + std::string{text.substr(1)});
    }
    if (text.starts_with('/')) return shell().input(tab, "/say " + std::string{text});
    shell().input(tab, std::string{text});
}

bool begins(std::string_view text, std::string_view with) {
    return text.size() >= with.size() && irc::same_name(text.substr(0, with.size()), with, irc::CaseMapping::rfc1459);
}

/// Who spoke last comes first, then by name.
std::vector<std::string> nicks(Tab tab, std::string_view word) {
    std::vector<std::string> out;
    const auto* b = shell().buffer(tab);
    if (!b) return out;
    const auto& net = *shell().network(tab.net);
    const auto add = [&](std::string_view nick) {
        if (begins(nick, word) && !net.support().same(nick, net.nick()) && !std::ranges::contains(out, nick)) out.emplace_back(nick);
    };
    const bool channel = b->kind == client::Buffer::Kind::channel;
    for (const auto& r : b->recent | std::views::reverse)
        if (!channel || b->members.contains(irc::fold(r.nick, net.support().casemapping()))) add(r.nick);
    for (const auto& [key, modes] : b->members)
        if (const auto* p = net.person(key)) add(p->nick);
    if (b->kind == client::Buffer::Kind::query) add(b->name);
    return out;
}

std::vector<std::string> channels(NetId id, std::string_view word) {
    std::vector<std::string> out;
    if (const auto* net = shell().network(id))
        for (const auto& [buffer, b] : net->buffers())
            if (b.kind == client::Buffer::Kind::channel && begins(b.name, word)) out.push_back(b.name);
    return out;
}

#ifndef _WIN32
/// Start it and don't wait. The words are its arguments: no shell sees them.
bool start(const char* program, const char* argument) { return run_program({{program, argument}}); }
#endif

char* copy(std::string_view s) { return ::strdup(std::string{s}.c_str()); }

}  // namespace
}  // namespace nx::app

using namespace nx::app;
using namespace nx;

extern "C" {

// ── what's typed and clicked ────────────────────────────────────────────

void nx_core_input(nx_key buf, const char* text) { typed(tab_of(buf), view(text)); }
void nx_core_command(nx_key buf, const char* cmd) { typed(tab_of(buf), std::string(1, nx_core_cmd_char()) + std::string{view(cmd)}); }
void nx_core_run_typed(nx_key buf, const char* d1) {
    for (auto rest = view(d1); !rest.empty();)
        if (const auto line = client::next_item(rest, '\n'); !line.empty()) typed(tab_of(buf), line);
}
void nx_core_join(nx_key net, const char* chan) {
    if (chan && *chan) shell().input({tab_of(net).net, client::BufferId::server}, "/join " + std::string{chan});
}
void nx_core_nick_command(nx_key buf, const char* cmd, const char* nick) {
    const auto tab = tab_of(buf);
    const auto* net = shell().network(tab.net);
    const auto* b = shell().buffer(tab);
    const auto* who = net ? net->person(view(nick)) : nullptr;
    std::string out = "/";
    for (const char* p = cmd ? cmd : ""; *p; ++p) {
        if (*p != '%' || !p[1]) {
            out += *p;
            continue;
        }
        switch (*++p) {
            case 's': case 'a': out += view(nick); break;
            case 'c': out += b ? b->name : ""; break;
            case 'e': out += network_name(tab.net); break;
            case 'h': out += who && !who->host.empty() ? who->host : "*"; break;
            case 'n': out += net ? net->nick() : ""; break;
            case 'u': out += who ? who->account : ""; break;
            case 't': out += date(client::Time{std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now())}); break;
            case '%': out += '%'; break;
            default: out += '%', out += *p;
        }
    }
    shell().input(tab, std::move(out));
}
void nx_core_open_url(const char* url) {
    const std::string to{view(url)};
    if (to.empty()) return;
    if (begins(to, "irc://") || begins(to, "ircs://")) return shell().ask(Core::OpenUrl{to});
    if (word_type({}, to) != 1) return;   // never a file name or an option
    const auto full = begins(to, "www.") ? "https://" + to : to;
#ifdef _WIN32
    if (begins(to, "file:")) return;        // it would run a program, from another computer too
    ::ShellExecuteW(nullptr, L"open", std::filesystem::path{std::u8string{full.begin(), full.end()}}.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elifdef __APPLE__
    start("open", full.c_str());
#else
    start("xdg-open", full.c_str());
#endif
}

void nx_core_open_url_with(const char* cmd, const char* url) {
    auto argv = link_command(view(cmd), view(url));
    if (!argv) return nx_ui_message(argv.error().c_str(), 1);
    const auto program = argv->front();
#ifndef _WIN32
    if (bouncer::find_program(program).empty()) return nx_ui_message(("There's no program " + program + " here.").c_str(), 1);
#endif
    if (!run_program({std::move(*argv)})) nx_ui_message(("Can't run " + program + ".").c_str(), 1);
}

void nx_core_notification_picked(const char* tab, const char* reply) {
    auto& s = shell();
    const auto it = std::ranges::find_if(s.tabs, [&](const auto& t) { return network_name(t.first.net) + "\t" + t.second.name == view(tab); });
    if (reply && *reply) {      // said there, never a command; the window stays where it is
        for (auto rest = view(reply); it != s.tabs.end() && !rest.empty();)
            if (auto line = client::next_item(rest, '\n'); !line.empty()) s.input(it->first, "/say " + std::string{line});
        return;
    }
    if (it != s.tabs.end()) nx_ui_buffer_focus(key_of(it->first));
    nx_ui_window(1);
}
void nx_core_focus(nx_key) {}             // the program sees which tab is in front
void nx_core_window_focused(void) {
    if (const auto& front = shell().front) (void)plugin::host().printing(*front, "Focus Window", {}, client::wall_clock());
}
void nx_core_close(nx_key buf) {
    auto& s = shell();
    const auto tab = tab_of(buf);
    if (tab.buffer == lastlog_buffer) return s.tabs.erase(tab), nx_ui_buffer_free(buf);
    if (tab.buffer != client::BufferId::server) return s.ask(Core::CloseTab{tab});
    if (tab.net == s.core->blank) return;
    s.ask(Core::Disconnect{tab.net, ""});
    s.hidden.insert(tab.net);
    // there's always a tab to type in
    if (s.nets.size() == 1) {
        const auto blank = s.core->blank;
        s.nets[blank].name = "nexchat";
        s.tabs[{blank, client::BufferId::server}].name = "nexchat";
        nx_ui_network_new(key_of(blank), "nexchat");
        nx_ui_buffer_new(key_of(client::Tab{blank, client::BufferId::server}), key_of(blank), NX_BUF_SERVER, "nexchat", 1);
    }
    std::vector<client::Tab> gone;
    for (const auto& [t, shown] : s.tabs)
        if (t.net == tab.net) gone.push_back(t);
    for (const auto t : gone | std::views::reverse) {
        (void)plugin::host().printing(t, "Close Context", {}, client::wall_clock());
        s.tabs.erase(t);
        nx_ui_buffer_free(key_of(t));
    }
    s.nets.erase(tab.net);
    nx_ui_network_free(key_of(tab.net));
}
void nx_core_quit(void) { shell().ask(Core::Quit{}); }
int  nx_core_done(void) { return shell().done; }

// ── what's been said ────────────────────────────────────────────────────

int nx_core_sending(nx_key buf, int* queued) {
    const auto* b = shell().buffer(tab_of(buf));
    *queued = 0;
    return b ? static_cast<int>(b->sending.size()) : 0;
}
const char* nx_core_sending_text(nx_key buf, int i) {
    const auto* b = shell().buffer(tab_of(buf));
    return b && i >= 0 && static_cast<std::size_t>(i) < b->sending.size() ? b->sending[static_cast<std::size_t>(i)].text.c_str() : nullptr;
}
void nx_core_sending_stop(nx_key buf) { shell().input(tab_of(buf), "/flushq"); }

int nx_core_history_older(nx_key buf, time_t oldest) {
    const auto tab = tab_of(buf);
    const auto* net = shell().network(tab.net);
    if (net && (!net->online() || net->catching_up(tab.buffer))) return -1;
    if (!net || !(net->has("draft/chathistory") || net->has("chathistory")) || tab.buffer == client::BufferId::server) return 0;
    shell().older.insert(tab);
    shell().ask(Core::Older{tab, client::Time{std::chrono::seconds{oldest}}});
    return 1;
}

int nx_core_reply_recent(nx_key buf, int i, const char** msgid, const char** line) {
    static std::string text;
    const auto* b = shell().buffer(tab_of(buf));
    if (!b) return 0;
    for (const auto& r : b->recent | std::views::reverse) {
        if (r.msgid.empty() || i-- > 0) continue;
        text = r.nick + "\t" + client::plain_text(r.text);
        *msgid = r.msgid.c_str();
        *line = text.c_str();
        return 1;
    }
    return 0;
}
const char* nx_core_reply_lookup(nx_key buf, const char* msgid) {
    static std::string text;
    const auto* b = shell().buffer(tab_of(buf));
    if (!b || !msgid || !*msgid) return nullptr;
    const auto it = std::ranges::find(b->recent, view(msgid), &client::Recent::msgid);
    if (it == b->recent.end()) return nullptr;
    text = it->nick + "\t" + client::plain_text(it->text);
    return text.c_str();
}
void nx_core_reply_send(nx_key buf, const char* msgid, const char* text) {
    shell().ask(Core::Reply{tab_of(buf), std::string{view(msgid)}, std::string{view(text)}});
}
void nx_core_react(nx_key buf, const char* msgid, const char* emoji) {
    const auto tab = tab_of(buf);
    const auto* net = shell().network(tab.net);
    const auto shown = shell().tabs.find(tab);
    if (!net || shown == shell().tabs.end()) return;
    const auto on = shown->second.reactions.find(std::string{view(msgid)});
    const bool ours = on != shown->second.reactions.end() && std::ranges::contains(on->second, std::pair{std::string{view(emoji)}, net->nick()});
    shell().ask(Core::React{tab, std::string{view(msgid)}, std::string{view(emoji)}, !ours});
}

int nx_core_word_type(nx_key buf, const char* word) { return word_type(tab_of(buf), view(word)); }

// ── people ──────────────────────────────────────────────────────────────

const char* nx_core_user_meta(nx_key buf, const char* nick, const char* key) {
    static std::string s;
    const auto* net = shell().network(tab_of(buf).net);
    s = net && nick && key ? client::plain_text(net->about(nick, key)) : std::string{};
    return s.c_str();
}
const char* nx_core_ulist_doubleclick(void) { static std::string s; return (s = pref("gui_ulist_doubleclick")).c_str(); }
void nx_core_users_resync(nx_key) {}       // Changed does it, when the sort order did
int  nx_core_popup_count(void) { return static_cast<int>(shell().lists[NX_LIST_POPUP].size()); }
void nx_core_popup_get(int i, const char** name, const char** cmd) {
    const auto& [n, c] = shell().lists[NX_LIST_POPUP][static_cast<std::size_t>(i)];
    *name = n.c_str(), *cmd = c.c_str();
}

nx_key nx_core_buffer_net(nx_key buf) { return key_of(tab_of(buf).net); }
nx_key nx_core_lastact(void) {
    const std::pair<const client::Tab, Shell::ShownTab>* best = nullptr;
    for (const auto& t : shell().tabs)
        if (t.second.weight != Line::Weight::none && (!best || t.second.weight > best->second.weight)) best = &t;
    return best ? key_of(best->first) : 0;
}

// ── settings ────────────────────────────────────────────────────────────

int nx_core_pref_int(const char* name) {
    if (const auto* set = pending(view(name))) return std::atoi(set->value.c_str());
    return shell().core ? shell().core->prefs.number(view(name)) : 0;
}
const char* nx_core_pref_str(const char* name) {
    static std::string text[4];            // the last few stay good, as a caller may hold two
    static unsigned at = 0;
    auto& s = text[++at % 4];
    return (s = pref(view(name))).c_str();
}
void nx_core_pref_set_str(const char* name, const char* value) {
    shell().ask(Core::SetPref{std::string{view(name)}, std::string{view(value)}});
}
void nx_core_pref_set_int(const char* name, int value) { shell().ask(Core::SetPref{std::string{view(name)}, std::to_string(value)}); }
void nx_core_prefs_save(void) {}           // Core does, whenever one changes
unsigned int nx_core_prefs_version(void) { return shell().prefs_version; }
char nx_core_cmd_char(void) {
    const auto c = pref("input_command_char");
    return c.empty() ? '/' : c.front();
}
int  nx_core_slist_skip(void) { return nx_core_pref_int("gui_slist_skip"); }
void nx_core_slist_skip_set(int skip) { nx_core_pref_set_int("gui_slist_skip", skip); }

const char* nx_core_tui_get(const char* key) {
    const auto& all = shell().terminal;
    const auto it = std::ranges::find(all, view(key), &std::pair<std::string, std::string>::first);
    return it == all.end() ? "" : it->second.c_str();
}
void nx_core_tui_set(const char* key, const char* value) {
    auto& all = shell().terminal;
    const auto it = std::ranges::find(all, view(key), &std::pair<std::string, std::string>::first);
    if (it == all.end()) all.emplace_back(view(key), view(value));
    else if (it->second == view(value)) return;
    else it->second = view(value);
    std::string text = "[tui]\n";
    for (const auto& [k, v] : all) text += k + "=" + v + "\n";
    shell().ask(Core::SetFile{Core::File::terminal, std::move(text)});
}

// ── completion ──────────────────────────────────────────────────────────

int nx_core_complete(nx_key buf, const char* word, int at_start, char* out, int outlen) {
    const auto tab = tab_of(buf);
    const auto w = view(word);
    std::vector<std::string> found;
    if (at_start && w.starts_with(nx_core_cmd_char())) {
        for (const auto& c : command_docs())
            if (begins(c.name, w.substr(1))) found.push_back(std::string(1, nx_core_cmd_char()) + std::string{c.name});
    } else if (const auto* net = shell().network(tab.net); net && net->support().is_channel(w)) {
        found = channels(tab.net, w);
    } else if (!w.empty()) {
        found = nicks(tab, w);
    }
    int n = 0;
    std::size_t at = 0;
    const auto room = static_cast<std::size_t>(outlen);
    for (const auto& f : found) {
        if (at + f.size() + 2 > room) break;
        std::memcpy(out + at, f.c_str(), f.size() + 1);
        at += f.size() + 1;
        ++n;
    }
    if (at < room) out[at] = 0;
    return n;
}

nx_cmd_list* nx_core_cmd_suggest(nx_key buf, const char* text, int cursor) {
    const auto line = view(text);
    if (!line.starts_with(nx_core_cmd_char()) || !nx_core_pref_int("gui_input_cmdhelp")) return nullptr;
    const auto at = std::min(static_cast<std::size_t>(std::max(cursor, 0)), line.size());
    const auto space = std::min(line.find(' '), line.size());
    const auto name = line.substr(1, space - 1);
    struct Row { std::string name, middle, what, insert, heading, cmd; };
    std::vector<Row> rows;
    std::string usage, what, example;
    int arg_start = -1, arg_end = -1;
    std::size_t word = 0;
    const bool args = at > space;
    if (!args) {
        const auto so_far = line.substr(1, at ? at - 1 : 0);
        const auto add = [&](const CommandDoc& c, const char* heading) {
            rows.push_back({"/" + std::string{c.name}, std::string{c.usage}, std::string{c.what}, std::string{c.name}, heading, std::string{c.name}});
        };
        if (so_far.empty()) {
            for (const auto& c : command_docs()) if (c.common) add(c, "Most used");
            for (const auto& c : command_docs()) if (!c.common) add(c, "All commands");
        } else {
            for (const auto& c : command_docs()) if (begins(c.name, so_far)) add(c, "");
            // the one typed in full, then the short ones
            std::ranges::stable_sort(rows, {}, [](const Row& r) { return r.insert.size(); });
            for (const auto& c : command_docs()) if (!begins(c.name, so_far) && c.name.contains(irc::fold(so_far, irc::CaseMapping::ascii))) add(c, "");
        }
    } else {
        const auto* it = command_doc(name);
        if (!it) return nullptr;
        what = it->what, example = it->example;
        usage = "/" + std::string{it->name} + " " + std::string{it->usage};
        word = line.rfind(' ', at - 1) + 1;
        // the argument it's about: as many words into the usage as into the line
        auto nth = std::ranges::count(line.substr(space, word - space), ' ') - 1;
        std::size_t from = it->name.size() + 1;
        for (; nth > 0 && from != usage.npos; --nth) from = usage.find(' ', from + 1);
        if (from != usage.npos && from + 1 < usage.size()) {
            arg_start = static_cast<int>(from + 1);
            arg_end = static_cast<int>(std::min(usage.find(' ', from + 1), usage.size()));
        }
        const auto arg = arg_start < 0 ? std::string_view{} : std::string_view{usage}.substr(static_cast<std::size_t>(arg_start), static_cast<std::size_t>(arg_end - arg_start));
        const auto so_far = line.substr(word, at - word);
        if (arg.contains("nick"))
            for (auto& n : nicks(tab_of(buf), so_far)) rows.push_back({n, "", "", n, "", ""});
        if (arg.contains("channel"))
            for (auto& c : channels(tab_of(buf).net, so_far)) rows.push_back({c, "", "", c, "", ""});
    }
    if (rows.empty() && !args) return nullptr;
    if (rows.size() > 400) rows.resize(400);
    auto* l = static_cast<nx_cmd_list*>(std::calloc(1, sizeof(nx_cmd_list)));
    l->items = static_cast<nx_cmd_item*>(std::calloc(rows.size() + 1, sizeof(nx_cmd_item)));
    for (const auto& r : rows) l->items[l->n++] = {copy(r.name), copy(r.middle), copy(r.what), copy(r.insert), copy(r.heading), copy(r.cmd)};
    l->args = args;
    l->word_start = static_cast<int>(word);
    l->usage = copy(usage);
    l->arg_start = arg_start, l->arg_end = arg_end;
    l->desc = copy(what), l->example = copy(example);
    return l;
}
void nx_cmd_list_free(nx_cmd_list* l) {
    if (!l) return;
    for (int i = 0; i < l->n; ++i)
        for (char* s : {l->items[i].name, l->items[i].middle, l->items[i].desc, l->items[i].insert, l->items[i].heading, l->items[i].cmd}) std::free(s);
    for (void* p : {static_cast<void*>(l->items), static_cast<void*>(l->usage), static_cast<void*>(l->desc), static_cast<void*>(l->example)}) std::free(p);
    std::free(l);
}
char* nx_core_cmd_details(const char* cmd) {
    const auto* c = command_doc(view(cmd));
    return copy(!c ? "" : std::string{c->what} + (c->example.empty() ? "" : "\n" + std::string{c->example}));
}

void nx_core_gfree(void* p) { std::free(p); }
void nx_core_strfreev(char** v) {
    for (char** s = v; s && *s; ++s) std::free(*s);
    std::free(v);
}

}  // extern "C"
