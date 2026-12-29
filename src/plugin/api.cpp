// SPDX-License-Identifier: MIT
// What a plugin calls: the functions of hexchat-plugin.h.
#include "host.hpp"

#include <algorithm>
#include <charconv>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <unistd.h>
#endif

namespace nx::plugin {
namespace {

using app::shell;
using client::BufferId, client::Tab;
using Kind = Hook::Kind;
using Value = List::Value;

std::string_view view(const char* s) { return s ? s : ""; }

Plugin& of(hexchat_plugin* ph) { return static_cast<Plugin&>(*ph); }

/// Good until the same is asked again.
const char* answer(Plugin& p, std::string_view what, std::string text) { return (p.answers[std::string{what}] = std::move(text)).c_str(); }

std::string printed(const char* format, va_list args) {
    va_list again;
    va_copy(again, args);
    const int n = std::vsnprintf(nullptr, 0, format, again);
    va_end(again);
    std::string out(static_cast<std::size_t>(std::max(n, 0)), '\0');
    if (n > 0) std::vsnprintf(out.data(), out.size() + 1, format, args);
    return out;
}

/// A plugin may give us anything: what isn't UTF-8 is taken for Latin-1.
std::string utf8(std::string_view s) { return client::to_utf8(s); }

const app::Shell::ShownTab* shown(Tab tab) {
    const auto it = shell().tabs.find(tab);
    return it == shell().tabs.end() ? nullptr : &it->second;
}

int kind_of(Tab tab) {
    if (tab.buffer == BufferId::server) return 1;
    const auto* b = shell().buffer(tab);
    return b && b->kind == client::Buffer::Kind::channel ? 2 : 3;
}

// ── lists ───────────────────────────────────────────────────────────────

constexpr const char* channel_fields[] = {"schannel", "schannelkey", "schanmodes", "schantypes", "pcontext", "iflags", "iid", "ilag", "imaxmodes",
                                          "snetwork", "snickmodes", "snickprefixes", "iqueue", "sserver", "itype", "iusers", nullptr};
constexpr const char* dcc_fields[] = {"iaddress32", "icps", "sdestfile", "sfile", "snick", "iport", "ipos", "iposhigh", "iresume", "iresumehigh",
                                      "isize", "isizehigh", "istatus", "itype", nullptr};
constexpr const char* ignore_fields[] = {"iflags", "smask", nullptr};
constexpr const char* notify_fields[] = {"iflags", "snetworks", "snick", "toff", "ton", "tseen", nullptr};
constexpr const char* user_fields[] = {"saccount", "iaway", "shost", "tlasttalk", "snick", "sprefix", "srealname", "iselected", nullptr};
constexpr const char* all_lists[] = {"channels", "dcc", "ignore", "notify", "users", nullptr};

const char* const* fields_of(std::string_view list) {
    if (list == "channels") return channel_fields;
    if (list == "dcc") return dcc_fields;
    if (list == "ignore") return ignore_fields;
    if (list == "notify") return notify_fields;
    if (list == "users") return user_fields;
    if (list == "lists") return all_lists;
    return nullptr;
}

std::vector<Value> channel_row(Tab tab) {
    const auto* tab_shown = shown(tab);
    const auto* net = shell().network(tab.net);
    const auto* b = shell().buffer(tab);
    if (!tab_shown || !net) return std::vector<Value>(std::size(channel_fields) - 1);
    const auto& has = net->support();
    const auto phase = shell().core->hub.phase(tab.net);
    const bool on = net->online();
    const auto& prefs = shell().core->prefs;
    const long long flags = on << 0 | (!on && phase != client::Hub::Phase::off) << 1 | net->away() << 2 | on << 3 | has.has("WHOX") << 4 |
                            prefs.on("irc_conf_mode") << 6 | 1 << 7 | prefs.on("input_beep_chans") << 8 | 1 << 9 |
                            prefs.on("irc_logging") << 11 | 1 << 12 | prefs.on("text_replay") << 13 | 1 << 14 |
                            prefs.on("text_stripcolor_msg") << 15 | 1 << 16 | 1 << 18 | prefs.on("input_flash_chans") << 19 | 1 << 20 |
                            prefs.on("input_balloon_chans") << 21 | 1 << 22;
    const auto queued = b ? static_cast<long long>(b->sending.size()) : 0;
    return {tab_shown->name, b ? b->key : "", std::string{has.get("CHANMODES").value_or("")}, std::string{has.get("CHANTYPES").value_or("#&")},
            static_cast<void*>(context_of(tab)), flags, static_cast<long long>(std::to_underlying(tab.net)), 0LL, static_cast<long long>(has.number("MODES", 3)),
            app::network_name(tab.net), std::string{has.prefix_modes()}, std::string{has.prefix_symbols()}, queued,
            net->server_name(), static_cast<long long>(kind_of(tab)), static_cast<long long>(tab_shown->users.size())};
}

void user_rows(Tab tab, List& list) {
    const auto* tab_shown = shown(tab);
    const auto* net = shell().network(tab.net);
    const auto* b = shell().buffer(tab);
    if (!tab_shown || !net || !b) return;
    std::map<std::string, long long> spoke;
    const auto key = [&](std::string_view nick) { return irc::fold(nick, net->support().casemapping()); };
    for (const auto& r : b->recent) spoke[key(r.nick)] = std::chrono::system_clock::to_time_t(r.when);
    for (const auto& u : tab_shown->users) {
        const auto* p = net->person(u.nick);
        if (!p) continue;
        const auto last = spoke.find(key(u.nick));
        const auto host = p->user.empty() && p->host.empty() ? Value{} : Value{p->user + "@" + p->host};
        list.rows.push_back({p->account.empty() ? Value{} : Value{p->account}, static_cast<long long>(p->away), host, last == spoke.end() ? 0LL : last->second,
                             p->nick, u.prefix && u.prefix != ' ' ? std::string{u.prefix} : std::string{},
                             p->realname.empty() ? Value{} : Value{p->realname}, 0LL});
    }
}

const Value* find(const List& list, std::string_view name, char type) {
    if (list.at == 0 || list.at > list.rows.size()) return nullptr;
    for (std::size_t i = 0; list.fields[i]; ++i)
        if (list.fields[i][0] == type && name == list.fields[i] + 1) return &list.rows[list.at - 1][i];
    return nullptr;
}

/// No list at all is the row of the tab we're in.
const Value* find(Plugin& p, const List* list, const char* name, char type) {
    if (list) return find(*list, view(name), type);
    static List here;
    here.fields = channel_fields;
    here.rows = {channel_row(p.context)};
    here.at = 1;
    return find(here, view(name), type);
}

// ── addon_<name>.conf ───────────────────────────────────────────────────

std::filesystem::path settings_file(const Plugin& p) {
    std::string name;
    for (const char c : p.name) name += (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ? c : c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : '_';
    return std::filesystem::path{host().core().dir} / ("addon_" + name + ".conf");
}

/// As C writes strings, with \ooo for what isn't ASCII.
std::string escaped(std::string_view s) {
    std::string out;
    for (const char c : s) {
        const auto at = std::string_view{"\b\f\n\r\t\v\\\""}.find(c);
        const auto u = static_cast<unsigned char>(c);
        if (at != std::string_view::npos) out += '\\', out += "bfnrtv\\\""[at];
        else if (u < 0x20 || u >= 0x7f) out += '\\', out += static_cast<char>('0' + (u >> 6)), out += static_cast<char>('0' + (u >> 3 & 7)), out += static_cast<char>('0' + (u & 7));
        else out += c;
    }
    return out;
}
std::string unescaped(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 == s.size()) {
            out += s[i];
            continue;
        }
        const char c = s[++i];
        if (c >= '0' && c <= '7') {
            int code = c - '0';
            for (int more = 0; more < 2 && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '7'; ++more) code = code * 8 + (s[++i] - '0');
            out += static_cast<char>(code);
            continue;
        }
        const auto at = std::string_view{"bfnrtv"}.find(c);
        out += at == std::string_view::npos ? c : "\b\f\n\r\t\v"[at];
    }
    return out;
}

using Settings = std::vector<std::pair<std::string, std::string>>;   ///< the values as they are in the file
/// Nothing when there is a file and it can't be read: it mustn't be written over.
std::optional<Settings> settings_there(const Plugin& p) {
    const auto text = store::read_file(settings_file(p));
    if (!text) return {};
    Settings all;
    for (std::string_view rest = *text; !rest.empty();) {
        auto line = client::next_item(rest, '\n');
        if (line.ends_with('\r')) line.remove_suffix(1);
        const auto eq = line.find('=');
        if (eq == line.npos) continue;
        auto name = line.substr(0, eq), value = line.substr(eq + 1);
        while (name.starts_with(' ') || name.starts_with('\t')) name.remove_prefix(1);
        while (name.ends_with(' ') || name.ends_with('\t')) name.remove_suffix(1);
        while (value.starts_with(' ') || value.starts_with('\t')) value.remove_prefix(1);
        all.emplace_back(name, value);
    }
    return all;
}
Settings read_settings(const Plugin& p) { return settings_there(p).value_or(Settings{}); }
bool write_settings(const Plugin& p, const Settings& all) {
    std::string text;
    for (const auto& [name, value] : all) text += name + " = " + value + "\n";
    return store::write_file(settings_file(p), text).has_value();
}

bool eq(const std::string& a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::ascii); }

int emit(Plugin& p, client::Time at, const char* name, va_list args) {
    std::vector<std::string> all;
    while (all.size() < 5) {
        const char* a = va_arg(args, const char*);
        if (!a) break;
        all.push_back(utf8(a));
    }
    for (int i = 0; i < static_cast<int>(std::size(app::text_events)); ++i) {
        if (!eq(std::string{app::text_events[i].name}, view(name))) continue;
        if (!shown(p.context)) return 0;
        while (std::ssize(all) < app::text_events[i].args) all.emplace_back();
        app::emit(p.context, i, std::move(all), at);
        return 1;
    }
    return 0;
}

Hook* hook(hexchat_plugin* ph, Kind kind, const char* name, int pri, void (*call)(), void* data, bool attrs = false) {
    Hook h{.kind = kind, .plugin = &of(ph), .name = std::string{view(name)}, .pri = pri, .call = call, .data = data};
    h.attrs = attrs;
    return host().add(std::move(h));
}
template <class F> void (*any(F* f))() { return reinterpret_cast<void (*)()>(f); }

}  // namespace

std::optional<List> list_of(std::string_view name, Tab tab) {
    const auto* fields = fields_of(name);
    if (!fields || fields == all_lists) return {};
    List list;
    list.fields = fields;
    const auto& s = shell();
    if (fields == channel_fields)
        for (const auto& [t, unused] : s.tabs) list.rows.push_back(channel_row(t));
    if (fields == user_fields) user_rows(tab, list);
    if (fields == ignore_fields)
        for (const auto& i : s.core->ignores) list.rows.push_back({static_cast<long long>(i.kinds | (i.except ? 32 : 0)), i.mask});
    if (fields == notify_fields)
        for (const auto& f : s.core->friends) {
            const bool on = std::ranges::any_of(s.online, [&](const auto& o) { return eq(o.second, f.nick); });
            list.rows.push_back({static_cast<long long>(on), f.networks.empty() ? Value{} : Value{f.networks}, f.nick, 0LL, 0LL, 0LL});
        }
    if (fields == dcc_fields)
        for (int i = 0; i < nx_core_dcc_count(); ++i) {
            nx_dcc d;
            nx_core_dcc_get(i, &d);
            const auto low = [](unsigned long long n) { return static_cast<long long>(static_cast<std::int32_t>(n & 0xffffffff)); };
            const auto high = [](unsigned long long n) { return static_cast<long long>(n >> 32); };
            const long long type = d.kind == 2 ? 2 : d.kind;
            list.rows.push_back({0LL, static_cast<long long>(std::min(d.cps, 2147483647.0)), std::string{view(d.file)}, std::string{view(d.file)}, std::string{view(d.nick)},
                                 0LL, low(d.pos), high(d.pos), 0LL, 0LL, low(d.size), high(d.size), static_cast<long long>(d.state), type});
        }
    return list;
}

}  // namespace nx::plugin

using namespace nx;
using namespace nx::plugin;

#if defined(__GNUC__) && !defined(_WIN32)
#pragma GCC visibility push(default)
#endif
extern "C" {

hexchat_hook* hexchat_hook_command(hexchat_plugin* ph, const char* name, int pri, hexchat_word_cb* cb, const char* help, void* data) {
    auto* h = hook(ph, Kind::command, name, pri, any(cb), data);
    h->help = view(help);
    return h;
}
hexchat_hook* hexchat_hook_server(hexchat_plugin* ph, const char* name, int pri, hexchat_word_cb* cb, void* data) {
    return hook(ph, Kind::server, name, pri, any(cb), data);
}
hexchat_hook* hexchat_hook_server_attrs(hexchat_plugin* ph, const char* name, int pri, hexchat_word_attrs_cb* cb, void* data) {
    return hook(ph, Kind::server, name, pri, any(cb), data, true);
}
hexchat_hook* hexchat_hook_print(hexchat_plugin* ph, const char* name, int pri, hexchat_print_cb* cb, void* data) {
    return hook(ph, Kind::print, name, pri, any(cb), data);
}
hexchat_hook* hexchat_hook_print_attrs(hexchat_plugin* ph, const char* name, int pri, hexchat_print_attrs_cb* cb, void* data) {
    return hook(ph, Kind::print, name, pri, any(cb), data, true);
}
hexchat_hook* hexchat_hook_timer(hexchat_plugin* ph, int timeout, hexchat_timer_cb* cb, void* data) {
    Hook h{.kind = Kind::timer, .plugin = &of(ph), .call = any(cb), .data = data};
    h.every = std::chrono::milliseconds{std::max(timeout, 1)};
    h.when = Clock::now() + h.every;
    return host().add(std::move(h));
}
hexchat_hook* hexchat_hook_fd(hexchat_plugin* ph, int fd, int flags, hexchat_fd_cb* cb, void* data) {
    Hook h{.kind = Kind::fd, .plugin = &of(ph), .call = any(cb), .data = data};
    h.fd = fd;
    h.flags = flags;
    return host().add(std::move(h));
}
void* hexchat_unhook(hexchat_plugin*, hexchat_hook* h) { return host().remove(h); }

void hexchat_print(hexchat_plugin* ph, const char* text) {
    const auto tab = of(ph).context;
    const auto all = utf8(view(text));
    std::string_view rest = all;
    if (rest.ends_with('\n')) rest.remove_suffix(1);
    do {   // a line each: a tab in one is where its left column ends
        const auto line = client::next_item(rest, '\n');
        if (shown(tab)) app::echo(tab, std::string{line});
    } while (!rest.empty());
}
void hexchat_printf(hexchat_plugin* ph, const char* format, ...) {
    va_list args;
    va_start(args, format);
    const auto text = printed(format, args);
    va_end(args);
    hexchat_print(ph, text.c_str());
}
void hexchat_command(hexchat_plugin* ph, const char* command) {
    const auto tab = of(ph).context;
    if (!shown(tab) || view(command).empty()) return;
    app::Core::run(host().core(), tab, "/" + utf8(command));
}
void hexchat_commandf(hexchat_plugin* ph, const char* format, ...) {
    va_list args;
    va_start(args, format);
    const auto text = printed(format, args);
    va_end(args);
    hexchat_command(ph, text.c_str());
}

int hexchat_emit_print(hexchat_plugin* ph, const char* name, ...) {
    va_list args;
    va_start(args, name);
    const int did = emit(of(ph), client::wall_clock(), name, args);
    va_end(args);
    return did;
}
int hexchat_emit_print_attrs(hexchat_plugin* ph, hexchat_event_attrs* attrs, const char* name, ...) {
    va_list args;
    va_start(args, name);
    const auto at = attrs && attrs->server_time_utc ? client::Time{std::chrono::seconds{attrs->server_time_utc}} : client::wall_clock();
    const int did = emit(of(ph), at, name, args);
    va_end(args);
    return did;
}
hexchat_event_attrs* hexchat_event_attrs_create(hexchat_plugin*) { return static_cast<hexchat_event_attrs*>(std::calloc(1, sizeof(hexchat_event_attrs))); }
void hexchat_event_attrs_free(hexchat_plugin*, hexchat_event_attrs* attrs) { std::free(attrs); }

void hexchat_send_modes(hexchat_plugin* ph, const char** targets, int n, int per_line, char sign, char mode) {
    const auto tab = of(ph).context;
    const auto* net = app::shell().network(tab.net);
    const auto* b = app::shell().buffer(tab);
    if (!net || !b) return;
    if (per_line <= 0) per_line = std::max(net->support().number("MODES", 3), 1);
    for (int i = 0; i < n; i += per_line) {
        const int here = std::min(per_line, n - i);
        std::string line = "/quote MODE " + b->name + " " + sign + std::string(static_cast<std::size_t>(here), mode);
        for (int k = i; k < i + here; ++k) line += " " + std::string{view(targets[k])};
        app::Core::run(host().core(), tab, line);
    }
}

int hexchat_set_context(hexchat_plugin* ph, hexchat_context* ctx) {
    const auto tab = nx::plugin::tab_of(ctx);
    if (!ctx || !shown(tab)) return 0;
    of(ph).context = tab;
    return 1;
}
hexchat_context* hexchat_get_context(hexchat_plugin* ph) { return shown(of(ph).context) ? context_of(of(ph).context) : nullptr; }
hexchat_context* hexchat_find_context(hexchat_plugin* ph, const char* server, const char* channel) {
    const auto& s = app::shell();
    const auto here = of(ph).context;
    // neither: the tab that's looked at; a server alone: its front tab, or its own
    if (!server && !channel) return s.front && shown(*s.front) ? context_of(*s.front) : hexchat_get_context(ph);
    const auto in = [&](client::NetId id) -> hexchat_context* {
        const auto* net = s.network(id);
        if (!net) return nullptr;
        if (!channel) return s.front && s.front->net == id ? context_of(*s.front) : shown({id, BufferId::server}) ? context_of({id, BufferId::server}) : nullptr;
        for (const auto& [tab, t] : s.tabs)
            if (tab.net == id && net->support().same(t.name, channel)) return context_of(tab);
        return nullptr;
    };
    if (!server) {
        if (auto* c = in(here.net)) return c;
        for (const auto& [id, unused] : s.nets)
            if (auto* c = id == here.net ? nullptr : in(id)) return c;
        return nullptr;
    }
    for (const auto& [id, net] : s.nets)
        if (eq(net.name, server) || (s.network(id) && eq(s.network(id)->server_name(), server)))
            if (auto* c = in(id)) return c;
    return nullptr;
}

const char* hexchat_get_info(hexchat_plugin* ph, const char* id) {
    auto& p = of(ph);
    const auto what = view(id);
    const auto say = [&](std::string text) { return answer(p, what, std::move(text)); };
    auto& core = host().core();
    if (what.starts_with("event_text")) {
        auto name = what.substr(10);
        if (name.starts_with(' ')) name.remove_prefix(1);
        for (int i = 0; i < static_cast<int>(std::size(app::text_events)); ++i)
            if (eq(std::string{app::text_events[i].name}, name)) return say(app::shell().events.line(i));
        return nullptr;
    }
    if (what == "version") return NX_VERSION;
    if (what == "configdir" || what == "xchatdir" || what == "xchatdirfs") return say(core.dir);
    if (what == "libdirfs") return say(library_dir());
    if (what == "win_status") return nx_ui_focused() ? "active" : nx_ui_hidden() ? "hidden" : "normal";
    const auto tab = p.context;
    const auto* t = shown(tab);
    const auto* net = app::shell().network(tab.net);
    if (!t || !net) return nullptr;
    const auto* b = app::shell().buffer(tab);
    const auto entry = [&]() -> const store::NetEntry* {
        const auto it = std::ranges::find(core.ids, tab.net);
        return it == core.ids.end() ? nullptr : &core.networks[static_cast<std::size_t>(it - core.ids.begin())];
    };
    if (what == "away") return net->away() ? say(net->away_why()) : nullptr;
    if (what == "channel") return say(t->name);
    if (what == "charset") return say(entry() && !entry()->encoding.empty() ? entry()->encoding : "UTF-8");
    if (what == "inputbox") return say(std::string{view(nx_ui_input_get(app::key_of(tab)))});
    if (what == "modes") return t->modes.empty() ? nullptr : say(t->modes);
    if (what == "network") return say(app::network_name(tab.net));
    if (what == "nick") return say(net->nick());
    if (what == "nickserv" || what == "password") return entry() && !entry()->password.empty() ? say(entry()->password) : nullptr;
    if (what == "server") return net->online() ? say(net->server_name()) : nullptr;
    if (what == "host") {
        const auto* plan = core.hub.plan(tab.net);
        return plan && !plan->servers.empty() ? say(plan->servers.front().host) : nullptr;
    }
    if (what == "topic") return b && !b->topic.empty() ? say(b->topic) : nullptr;
    return nullptr;
}

int hexchat_get_prefs(hexchat_plugin* ph, const char* name, const char** string, int* integer) {
    auto& p = of(ph);
    if (view(name) == "state_cursor") return *integer = nx_ui_input_cursor(app::key_of(p.context)), 2;
    if (view(name) == "id") return *integer = static_cast<int>(std::to_underlying(p.context.net)), 2;
    const auto* setting = app::find_setting(view(name));
    if (!setting) return 0;
    const auto& prefs = host().core().prefs;
    if (setting->kind == app::Setting::Kind::text) return *string = answer(p, "pref:" + std::string{name}, prefs.text(name)), 1;
    *integer = prefs.number(name);
    return setting->kind == app::Setting::Kind::yes_no ? 3 : 2;
}

int hexchat_nickcmp(hexchat_plugin* ph, const char* a, const char* b) {
    const auto* net = app::shell().network(of(ph).context.net);
    const auto how = net ? net->support().casemapping() : irc::CaseMapping::rfc1459;
    const auto order = irc::fold(view(a), how).compare(irc::fold(view(b), how));
    return order < 0 ? -1 : order > 0;
}

hexchat_list* hexchat_list_get(hexchat_plugin* ph, const char* name) {
    auto list = list_of(view(name), of(ph).context);
    return list ? &of(ph).lists.emplace_back(std::move(*list)) : nullptr;
}
void hexchat_list_free(hexchat_plugin* ph, hexchat_list* list) {
    of(ph).lists.remove_if([&](const List& l) { return &l == list; });
}
const char* const* hexchat_list_fields(hexchat_plugin*, const char* name) { return fields_of(view(name)); }
int hexchat_list_next(hexchat_plugin*, hexchat_list* list) { return list && list->at < list->rows.size() ? ++list->at, 1 : 0; }
const char* hexchat_list_str(hexchat_plugin* ph, hexchat_list* list, const char* name) {
    // the context is asked for as a string, for want of a function for pointers
    if (const auto* v = find(of(ph), list, name, 'p')) return static_cast<const char*>(std::get<void*>(*v));
    const auto* v = find(of(ph), list, name, 's');
    const auto* text = v ? std::get_if<std::string>(v) : nullptr;
    if (text && !list) return answer(of(ph), "list:" + std::string{view(name)}, *text);     // that row is gone by the next question
    return text ? text->c_str() : nullptr;
}
int hexchat_list_int(hexchat_plugin* ph, hexchat_list* list, const char* name) {
    const auto* v = find(of(ph), list, name, 'i');
    const auto* n = v ? std::get_if<long long>(v) : nullptr;
    return n ? static_cast<int>(*n) : -1;
}
time_t hexchat_list_time(hexchat_plugin* ph, hexchat_list* list, const char* name) {
    const auto* v = find(of(ph), list, name, 't');
    const auto* n = v ? std::get_if<long long>(v) : nullptr;
    return n ? static_cast<time_t>(*n) : -1;
}

char* hexchat_gettext(hexchat_plugin*, const char* msgid) { return const_cast<char*>(msgid); }
char* hexchat_strip(hexchat_plugin*, const char* str, int len, int flags) {
    const auto text = client::strip_codes(len < 0 ? view(str) : view(str).substr(0, static_cast<std::size_t>(len)), flags & 1, flags & 2);
    auto* out = static_cast<char*>(std::malloc(text.size() + 1));
    if (out) std::memcpy(out, text.c_str(), text.size() + 1);
    return out;
}
void hexchat_free(hexchat_plugin*, void* ptr) { std::free(ptr); }
int hexchat_read_fd(hexchat_plugin*, void* src, char* buf, int* len) {
    if (!src || !buf || !len || *len <= 0) return -1;
    const auto fd = *static_cast<int*>(src);
#ifdef _WIN32
    const int n = ::recv(static_cast<SOCKET>(fd), buf, *len, 0);
#else
    const auto n = ::read(fd, buf, static_cast<std::size_t>(*len));
#endif
    *len = static_cast<int>(std::max<decltype(n)>(n, 0));
    return n > 0 ? 0 : -1;
}

void* hexchat_plugingui_add(hexchat_plugin*, const char* file, const char* name, const char* desc, const char* version, char*) {
    auto& script = host().scripts().emplace_back();
    script.name = view(name), script.version = view(version), script.desc = view(desc), script.path = view(file);
    nx_ui_plugins_changed();
    return static_cast<hexchat_plugin*>(&script);   // it's what the engine asks for the script's settings with
}
void hexchat_plugingui_remove(hexchat_plugin*, void* handle) {
    host().scripts().remove_if([&](const Plugin& s) { return static_cast<const hexchat_plugin*>(&s) == handle; });
    nx_ui_plugins_changed();
}

int hexchat_pluginpref_set_str(hexchat_plugin* ph, const char* var, const char* value) {
    auto all = settings_there(of(ph));
    if (!all) return 0;
    auto text = escaped(view(value));
    if (text.starts_with(' ')) text.replace(0, 1, "\\040");      // those after the = aren't the value's
    const auto it = std::ranges::find_if(*all, [&](const auto& s) { return s.first == view(var); });
    if (it != all->end()) it->second = std::move(text);
    else all->emplace_back(view(var), std::move(text));
    return write_settings(of(ph), *all);
}
int hexchat_pluginpref_get_str(hexchat_plugin* ph, const char* var, char* dest) {
    const auto all = read_settings(of(ph));
    const auto it = std::ranges::find_if(all, [&](const auto& s) { return s.first == view(var); });
    if (it == all.end()) return 0;
    const auto value = unescaped(it->second).substr(0, 511);   // the room there is by contract
    std::memcpy(dest, value.c_str(), value.size() + 1);
    return 1;
}
int hexchat_pluginpref_set_int(hexchat_plugin* ph, const char* var, int value) { return hexchat_pluginpref_set_str(ph, var, std::to_string(value).c_str()); }
int hexchat_pluginpref_get_int(hexchat_plugin* ph, const char* var) {
    char text[512];
    if (!hexchat_pluginpref_get_str(ph, var, text)) return -1;
    int value = 0;
    const auto* end = text + std::strlen(text);
    const auto [at, bad] = std::from_chars(text, end, value);
    return bad == std::errc{} && at == end ? value : -1;   // -1 for text: engines ask this to tell the two apart
}
int hexchat_pluginpref_delete(hexchat_plugin* ph, const char* var) {
    auto all = settings_there(of(ph));
    if (!all) return 0;
    if (std::erase_if(*all, [&](const auto& s) { return s.first == view(var); }) == 0) return 1;
    return write_settings(of(ph), *all);
}
int hexchat_pluginpref_list(hexchat_plugin* ph, char* dest) {
    std::string names;
    for (const auto& [name, value] : read_settings(of(ph)))
        if (names.size() + name.size() + 2 <= 4096) names += name + ",";
    std::memcpy(dest, names.c_str(), names.size() + 1);
    return !names.empty();
}

}  // extern "C"
#if defined(__GNUC__) && !defined(_WIN32)
#pragma GCC visibility pop
#endif

namespace nx::plugin {

void fill(hexchat_plugin& ph) {
    ph = {
        hexchat_hook_command, hexchat_hook_server, hexchat_hook_print, hexchat_hook_timer, hexchat_hook_fd, hexchat_unhook,
        hexchat_print, hexchat_printf, hexchat_command, hexchat_commandf, hexchat_nickcmp, hexchat_set_context, hexchat_find_context,
        hexchat_get_context, hexchat_get_info, hexchat_get_prefs, hexchat_list_get, hexchat_list_free, hexchat_list_fields, hexchat_list_next,
        hexchat_list_str, hexchat_list_int, hexchat_plugingui_add, hexchat_plugingui_remove, hexchat_emit_print, hexchat_read_fd,
        hexchat_list_time, hexchat_gettext, hexchat_send_modes, hexchat_strip, hexchat_free, hexchat_pluginpref_set_str,
        hexchat_pluginpref_get_str, hexchat_pluginpref_set_int, hexchat_pluginpref_get_int, hexchat_pluginpref_delete, hexchat_pluginpref_list,
        hexchat_hook_server_attrs, hexchat_hook_print_attrs, hexchat_emit_print_attrs, hexchat_event_attrs_create, hexchat_event_attrs_free,
    };
}

}  // namespace nx::plugin
