// SPDX-License-Identifier: MIT
#include "remote.hpp"

#include <algorithm>
#include <memory>

namespace nx::next::remote {
namespace {

using namespace dbus;
using plugin::Plugin;

constexpr const char* service = "io.github.nexchat.service";
constexpr const char* shared_path = "/org/hexchat/Remote";
constexpr const char* plugin_interface = "org.hexchat.plugin";
constexpr const char* connection_interface = "org.hexchat.connection";

struct Client;
struct Hooked {
    std::uint32_t id = 0;
    std::string   owner;            ///< who asked for it, on the bus
    Client*       client = nullptr;
    int           answer = 0;       ///< HEXCHAT_EAT_*: they can't say each time
    hexchat_hook* hook = nullptr;
};
struct Listed { std::string owner; hexchat_list* list = nullptr; };

/// One object: the shared one, or what a Connect made.
struct Client {
    std::string                          path, owner;       ///< the shared one has no owner
    Plugin                               plugin;
    std::optional<client::Tab>           context;           ///< none chosen: the tab that's looked at
    std::vector<std::unique_ptr<Hooked>> hooks;
    std::map<std::uint32_t, Listed>      lists;
};

std::vector<std::unique_ptr<Client>> clients;
std::uint32_t                        last_id = 0;           // of hooks, lists and objects
std::vector<client::Tab>             tabs;                  // a context's number is its place here + 1

std::uint32_t id_of(client::Tab tab) {
    auto it = std::ranges::find(tabs, tab);
    if (it == tabs.end()) it = tabs.insert(tabs.end(), tab);
    return static_cast<std::uint32_t>(it - tabs.begin()) + 1;
}
std::uint32_t id_of(hexchat_context* c) { return c ? id_of(plugin::tab_of(c)) : 0; }

Client& add(std::string path, std::string owner) {
    auto& c = *clients.emplace_back(std::make_unique<Client>());
    c.path = std::move(path);
    c.owner = std::move(owner);
    static_cast<hexchat_plugin&>(c.plugin) = {};
    plugin::fill(c.plugin);
    c.plugin.name = "D-Bus";
    return c;
}

// ── hooks ───────────────────────────────────────────────────────────────

/// word[0] is nothing, and what's past the last is "".
Value words(char** word) {
    std::vector<std::string> out;
    int n = plugin::Words::most - 1;
    while (n > 0 && (!word[n] || !*word[n])) --n;
    for (int i = 1; i <= n; ++i) out.emplace_back(word[i] ? word[i] : "");
    return strings(out);
}
void tell(const Hooked& h, const char* what, std::vector<Value> args) {
    args.push_back(u32(h.id));
    args.push_back(u32(id_of(h.client->plugin.context)));
    auto m = signal(h.client->path, plugin_interface, what, std::move(args));
    m.destination = h.owner;        // what's said here is nobody else's
    session::tell(std::move(m));
}
int on_command(char** word, char** eol, void* data) {
    const auto& h = *static_cast<Hooked*>(data);
    tell(h, "CommandSignal", {words(word), words(eol)});
    return h.answer;
}
int on_server(char** word, char** eol, void* data) {
    const auto& h = *static_cast<Hooked*>(data);
    tell(h, "ServerSignal", {words(word), words(eol)});
    return h.answer;
}
int on_print(char** word, void* data) {
    const auto& h = *static_cast<Hooked*>(data);
    tell(h, "PrintSignal", {words(word)});
    return h.answer;
}

void drop(Client& c, const std::string& owner) {
    std::erase_if(c.hooks, [&](const auto& h) { return h->owner == owner && (c.plugin.hexchat_unhook(&c.plugin, h->hook), true); });
    std::erase_if(c.lists, [&](const auto& l) { return l.second.owner == owner && (c.plugin.hexchat_list_free(&c.plugin, l.second.list), true); });
}
void gone(const std::string& owner) {
    for (auto& c : clients) drop(*c, owner);
    std::erase_if(clients, [&](const auto& c) { return c->owner == owner; });
}
/// Hears of it when `owner` leaves the bus.
void watch(const std::string& owner) {
    static std::vector<std::string> watched;
    if (std::ranges::contains(watched, owner)) return;
    watched.push_back(owner);
    session::tell(add_match(session::owner_rule(owner)));
}

// ── methods ─────────────────────────────────────────────────────────────

struct Method { const char *name, *in, *out; };
constexpr Method connection_methods[] = {{"Connect", "ssss", "s"}, {"Disconnect", "", ""}};
constexpr Method plugin_methods[] = {
    {"Command", "s", ""}, {"Print", "s", ""}, {"FindContext", "ss", "u"}, {"GetContext", "", "u"}, {"SetContext", "u", "b"},
    {"GetInfo", "s", "s"}, {"GetPrefs", "s", "isi"}, {"HookCommand", "sisi", "u"}, {"HookServer", "sii", "u"}, {"HookPrint", "sii", "u"},
    {"Unhook", "u", ""}, {"ListGet", "s", "u"}, {"ListNext", "u", "b"}, {"ListStr", "us", "s"}, {"ListInt", "us", "i"},
    {"ListTime", "us", "t"}, {"ListFields", "s", "as"}, {"ListFree", "u", ""}, {"EmitPrint", "sas", "b"}, {"Nickcmp", "ss", "i"},
    {"Strip", "sii", "s"}, {"SendModes", "asiyy", ""},
};

/// For Introspect; every type here is one letter, or "as".
std::string arguments(std::string_view types, const char* direction) {
    std::string out;
    for (std::size_t i = 0; i < types.size(); ++i) {
        const auto type = types.substr(i, types[i] == 'a' ? 2 : 1);
        i += type.size() - 1;
        out += "<arg type=\"" + std::string{type} + "\"" + direction + "/>";
    }
    return out;
}
std::string described(std::span<const Method> methods) {
    std::string out;
    for (const auto& m : methods)
        out += std::string{"  <method name=\""} + m.name + "\">" + arguments(m.in, " direction=\"in\"") + arguments(m.out, " direction=\"out\"") + "</method>\n";
    return out;
}
const Method* find(std::span<const Method> methods, std::string_view name) {
    const auto it = std::ranges::find(methods, name, &Method::name);
    return it == methods.end() ? nullptr : &*it;
}

Message connection_call(Client& c, const Message& m) {
    if (m.member == "Connect") {
        auto& made = add("/org/hexchat/" + std::to_string(++last_id), m.sender);
        made.plugin.name = m.text(1);
        made.plugin.desc = m.text(2);
        made.plugin.version = m.text(3);
        watch(m.sender);
        return reply(m, {str(made.path)});
    }
    // the shared one stays, without what they had there
    const auto done = reply(m);
    if (c.owner.empty()) drop(c, m.sender);
    else drop(c, c.owner), std::erase_if(clients, [&](const auto& x) { return x.get() == &c; });
    return done;
}

Message plugin_call(Client& c, const Message& m) {
    auto* ph = &c.plugin;
    const std::string first{m.text(0)}, second{m.text(1)};
    const auto number = [&](std::size_t i) { return static_cast<int>(m.body[i].number); };
    const auto said = [&](const char* s) { return reply(m, {str(s ? s : "")}); };
    // a callback has been through here, and left its own
    const auto& s = app::shell();
    if (c.context && !s.tabs.contains(*c.context)) c.context.reset();
    c.plugin.context = c.context ? *c.context : s.front && s.tabs.contains(*s.front) ? *s.front : s.tabs.empty() ? client::Tab{} : s.tabs.begin()->first;

    if (m.member == "Command") return ph->hexchat_command(ph, first.c_str()), reply(m);
    if (m.member == "Print") return ph->hexchat_print(ph, first.c_str()), reply(m);
    if (m.member == "GetContext") return reply(m, {u32(id_of(ph->hexchat_get_context(ph)))});
    if (m.member == "FindContext")
        return reply(m, {u32(id_of(ph->hexchat_find_context(ph, first.empty() ? nullptr : first.c_str(), second.empty() ? nullptr : second.c_str())))});
    if (m.member == "SetContext") {
        const auto id = static_cast<std::size_t>(m.body[0].number);
        const bool is = id > 0 && id <= tabs.size() && s.tabs.contains(tabs[id - 1]);
        if (is) c.context = tabs[id - 1];
        return reply(m, {boolean(is)});
    }
    if (m.member == "GetInfo") return said(ph->hexchat_get_info(ph, first.c_str()));
    if (m.member == "GetPrefs") {
        const char* text = nullptr;
        int n = 0;
        const int type = ph->hexchat_get_prefs(ph, first.c_str(), &text, &n);
        return reply(m, {i32(type), str(type == 1 && text ? text : ""), i32(type > 1 ? n : 0)});
    }
    if (m.member.starts_with("Hook")) {
        auto& h = *c.hooks.emplace_back(std::make_unique<Hooked>());
        h.id = ++last_id;
        h.owner = m.sender;
        h.client = &c;
        h.answer = number(m.body.size() - 1);
        if (m.member == "HookCommand") h.hook = ph->hexchat_hook_command(ph, first.c_str(), number(1), on_command, m.text(2).empty() ? nullptr : m.body[2].text.c_str(), &h);
        else if (m.member == "HookServer") h.hook = ph->hexchat_hook_server(ph, first.c_str(), number(1), on_server, &h);
        else h.hook = ph->hexchat_hook_print(ph, first.c_str(), number(1), on_print, &h);
        watch(m.sender);
        return reply(m, {u32(h.id)});
    }
    if (m.member == "Unhook") {
        std::erase_if(c.hooks, [&](const auto& h) { return h->id == m.body[0].number && (ph->hexchat_unhook(ph, h->hook), true); });
        return reply(m);
    }
    if (m.member == "ListGet") {
        auto* list = ph->hexchat_list_get(ph, first.c_str());
        if (!list) return reply(m, {u32(0)});
        c.lists[++last_id] = {m.sender, list};
        watch(m.sender);
        return reply(m, {u32(last_id)});
    }
    if (m.member == "ListFields") {
        std::vector<std::string> names;
        const char* const* all = ph->hexchat_list_fields(ph, first.c_str());
        // each starts with its type; "lists" is of names alone
        for (; all && *all; ++all) names.emplace_back(*all);
        return reply(m, {strings(names)});
    }
    if (m.member.starts_with("List")) {
        const auto it = c.lists.find(static_cast<std::uint32_t>(m.body[0].number));
        auto* list = it == c.lists.end() ? nullptr : it->second.list;
        if (!list) return failure(m, "org.freedesktop.DBus.Error.InvalidArgs", "There's no such list");
        if (m.member == "ListNext") return reply(m, {boolean(ph->hexchat_list_next(ph, list) != 0)});
        if (m.member == "ListStr") return said(second == "context" ? "" : ph->hexchat_list_str(ph, list, second.c_str()));
        if (m.member == "ListTime") return reply(m, {dbus::number('t', ph->hexchat_list_time(ph, list, second.c_str()))});
        if (m.member == "ListInt" && second == "context")   // its number, as everywhere here
            return reply(m, {i32(static_cast<std::int32_t>(id_of(reinterpret_cast<hexchat_context*>(const_cast<char*>(ph->hexchat_list_str(ph, list, "context"))))))});
        if (m.member == "ListInt") return reply(m, {i32(ph->hexchat_list_int(ph, list, second.c_str()))});
        ph->hexchat_list_free(ph, list);
        c.lists.erase(it);
        return reply(m);
    }
    if (m.member == "EmitPrint") {
        const char* a[5] = {};
        for (std::size_t i = 0; i < std::min<std::size_t>(std::size(a), m.body[1].items.size()); ++i) a[i] = m.body[1].items[i].text.c_str();
        return reply(m, {boolean(ph->hexchat_emit_print(ph, first.c_str(), a[0], a[1], a[2], a[3], a[4], nullptr) != 0)});
    }
    if (m.member == "Nickcmp") return reply(m, {i32(ph->hexchat_nickcmp(ph, first.c_str(), second.c_str()))});
    if (m.member == "Strip") {
        const int length = std::min(number(1), static_cast<int>(first.size()));
        char* text = ph->hexchat_strip(ph, first.c_str(), length, number(2));
        const auto done = said(text);
        ph->hexchat_free(ph, text);
        return done;
    }
    std::vector<const char*> who;                           // SendModes
    for (const auto& v : m.body[0].items) who.push_back(v.text.c_str());
    if (!who.empty())
        ph->hexchat_send_modes(ph, who.data(), static_cast<int>(who.size()), number(1), static_cast<char>(number(2)), static_cast<char>(number(3)));
    return reply(m);
}

}  // namespace

std::optional<int> hand_over(const Options& o) {
    using namespace std::chrono_literals;
    if (session::address().empty()) return {};
    auto bus = Connection::open(session::address());
    if (!bus) return {};
    const auto there = bus->call(to_bus("NameHasOwner", {str(service)}), 5s);
    if (!there || !there->arg(0, "b") || !there->body[0].number) return {};

    std::vector<std::string> commands;
    for (const auto& url : o.urls)
        if (std::ranges::none_of(url, [](char c) { return static_cast<unsigned char>(c) < ' '; }))
            commands.push_back("url " + url);
    if (!o.command.empty()) commands.push_back(o.command);
    if (commands.empty()) commands.emplace_back("gui FOCUS");
    for (const auto& c : commands)
        if (const auto did = bus->call(call(service, shared_path, plugin_interface, "Command", {str(c)}), 10s); !did)
            return std::fprintf(stderr, "The nexchat that's running: %s\n", did.error().c_str()), 1;
    return 0;
}

void start() {
    if (session::address().empty()) return;
    add(shared_path, "");
    session::tell(request_name(service));
}

bool heard(const Message& m) {
    if (m.type == Message::Type::signal && m.member == "NameOwnerChanged" && m.sender == "org.freedesktop.DBus" && m.text(0).starts_with(':')) {
        if (m.text(2).empty()) gone(std::string{m.text(0)});
        return true;
    }
    if (m.type != Message::Type::call) return false;
    const auto it = std::ranges::find(clients, m.path, [](const auto& c) { return c->path; });
    if (it == clients.end() || (!(*it)->owner.empty() && (*it)->owner != m.sender)) return false;
    static const Interface object[] = {
        {connection_interface, described(connection_methods), {}},
        {plugin_interface, described(plugin_methods) +
            "  <signal name=\"CommandSignal\"><arg type=\"as\"/><arg type=\"as\"/><arg type=\"u\"/><arg type=\"u\"/></signal>\n"
            "  <signal name=\"ServerSignal\"><arg type=\"as\"/><arg type=\"as\"/><arg type=\"u\"/><arg type=\"u\"/></signal>\n"
            "  <signal name=\"PrintSignal\"><arg type=\"as\"/><arg type=\"u\"/><arg type=\"u\"/></signal>\n"
            "  <signal name=\"UnloadSignal\"/>\n", {}},
    };
    if (const auto did = answer(m, object)) return session::tell(*did), true;
    const bool any = m.interface.empty();
    const auto* c = any || m.interface == connection_interface ? find(connection_methods, m.member) : nullptr;
    const auto* p = any || m.interface == plugin_interface ? find(plugin_methods, m.member) : nullptr;
    if (!c && !p) session::tell(unknown(m));
    else if (const std::string takes = (c ? c : p)->in; m.signature() != takes)
        session::tell(failure(m, "org.freedesktop.DBus.Error.InvalidArgs", m.member + " takes (" + takes + ")"));
    else session::tell(c ? connection_call(**it, m) : plugin_call(**it, m));
    return true;
}

void end() {
    for (const auto& c : clients) {
        std::vector<std::string> who;
        if (!c->owner.empty()) who.push_back(c->owner);
        for (const auto& h : c->hooks) if (!std::ranges::contains(who, h->owner)) who.push_back(h->owner);
        for (const auto& w : who) {
            auto m = signal(c->path, plugin_interface, "UnloadSignal");
            m.destination = w;
            session::tell(std::move(m));
        }
    }
}

}  // namespace nx::next::remote
