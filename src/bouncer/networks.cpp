// SPDX-License-Identifier: MIT
// Our networks on our own soju: moved there and back, who we are on each, and
// their channels.
#include <algorithm>
#include <charconv>
#include <map>
#include <utility>

#include "../client/text.hpp"
#include "soju.hpp"

namespace nx::bouncer {
namespace {

using store::LoginMethod, store::NetEntry;

std::string dashes(std::string s, std::string_view instead_of) {
    for (char& c : s)
        if (instead_of.contains(c)) c = '-';
    return s;
}
std::string on_it(std::string_view name) { return dashes(std::string{name}, " /:;"); }
std::string pass_file(std::string_view name) { return "pass-" + dashes(std::string{name}, "/ "); }

std::string_view trimmed(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

int number(std::string_view s) {
    int n = 0;
    std::from_chars(s.data(), s.data() + s.size(), n);
    return n;
}

bool by_nickserv(int login) {
    return login >= std::to_underlying(LoginMethod::msg_nickserv) && login <= std::to_underlying(LoginMethod::msg_ns);
}
bool by_sasl(int login) {
    return login == std::to_underlying(LoginMethod::standard) || login == std::to_underlying(LoginMethod::sasl) ||
           (login >= std::to_underlying(LoginMethod::scram_sha1) && login <= std::to_underlying(LoginMethod::scram_sha512));
}

/// nets.ini: what we last set of each network. Values are escaped as in any
/// GKeyFile, which wrote it before.
using Ini = std::map<std::string, std::map<std::string, std::string, std::less<>>, std::less<>>;

std::string escaped(std::string_view s) {
    std::string out;
    bool start = true;
    for (const char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c == ' ' && start) out += "\\s";
        else out += c;
        start = start && c == ' ';
    }
    return out;
}
std::string unescaped(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 == s.size()) { out += s[i]; continue; }
        const char c = s[++i];
        out += c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c == 's' ? ' ' : c;
    }
    return out;
}
Ini parse_ini(std::string_view text) {
    Ini out;
    std::string group;
    while (!text.empty()) {
        const auto line = client::next_item(text, '\n');
        const auto eq = line.find('=');
        if (line.starts_with('[') && line.ends_with(']')) group = line.substr(1, line.size() - 2);
        else if (eq != line.npos && !line.starts_with('#')) out[group][std::string{line.substr(0, eq)}] = unescaped(line.substr(eq + 1));
    }
    return out;
}
std::string ini_text(const Ini& all) {
    std::string out;
    for (const auto& [group, values] : all) {
        out += (out.empty() ? "[" : "\n[") + group + "]\n";
        for (const auto& [key, value] : values) out += key + "=" + escaped(value) + "\n";
    }
    return out;
}

/// What people write as a command, as the raw line soju wants.
std::string raw_line(std::string_view command) {
    if (!command.starts_with('/')) return std::string{command};
    command.remove_prefix(1);
    auto rest = command;
    if (irc::same_name(client::next_word(rest), "msg", irc::CaseMapping::ascii))
        if (const auto to = client::next_word(rest); !rest.empty()) return "PRIVMSG " + std::string{to} + " :" + std::string{rest};
    return std::string{command};
}
std::string identify(const std::string& password) { return "PRIVMSG NickServ :IDENTIFY " + password; }
constexpr const char* locked = "its password is in the keyring, which is locked: connect it once, and try again";

/// All of a network's at once: soju forgets the ones it had. `first` is the
/// login's, if it has one.
std::vector<std::string> connect_commands(const std::string& name, const std::string& first, std::string_view lines) {
    std::vector<std::string> words{"network", "update", name};
    if (!first.empty()) words.insert(words.end(), {"-connect-command", first});
    while (!lines.empty())
        if (const auto line = trimmed(client::next_item(lines, '\n')); !line.empty())
            words.insert(words.end(), {"-connect-command", raw_line(line)});
    if (words.size() == 3) words.insert(words.end(), {"-connect-command", ""});   // that clears them
    return words;
}

}  // namespace

/// How an entry connected before it was moved, by the name it had then.
struct Soju::Direct {
    std::string name, server;
    bool        tls = false;
    std::string user;
    int         login = 0;
    unsigned    flags = 0;       ///< those that were taken away; older files don't have them,
    int         selected = 0;
    std::vector<std::string> servers{};   ///< nor all its addresses
};

std::vector<Soju::Direct> Soju::directs() const {
    std::vector<Direct> out;
    const auto text = read("direct").value_or("");
    for (std::string_view rest = text; !rest.empty();) {
        auto line = client::next_item(rest, '\n');
        if (std::ranges::count(line, '\t') < 4) continue;
        const auto next = [&] { return std::string{client::next_item(line, '\t')}; };
        Direct d;
        d.name = next(), d.server = next(), d.tls = next() == "1", d.user = next();
        d.login = number(next()), d.flags = static_cast<unsigned>(number(next())), d.selected = number(next());
        while (!line.empty()) d.servers.push_back(next());
        out.push_back(std::move(d));
    }
    return out;
}
Done Soju::write_directs(const std::vector<Direct>& all) const {
    std::string text;
    for (const auto& d : all) {
        text += d.name + "\t" + d.server + "\t" + (d.tls ? "1" : "0") + "\t" + d.user + "\t" + std::to_string(d.login) + "\t" +
                std::to_string(d.flags) + "\t" + std::to_string(d.selected);
        for (const auto& s : d.servers) text += "\t" + s;
        text += "\n";
    }
    return write("direct", text);
}
std::optional<Soju::Direct> Soju::direct(const Net& e) const {
    const auto all = directs();
    const auto it = std::ranges::find(all, name_on_it(e), [](const Direct& d) { return on_it(d.name); });
    return it == all.end() ? std::nullopt : std::optional{*it};
}

/// The entry can be renamed once it's there: its login still has that name.
std::string Soju::name_on_it(const Net& e) {
    const auto ours = std::string{user} + "/";
    const bool there = e.servers.size() == 1 && e.servers.front().starts_with("127.0.0.1/") && e.user.starts_with(ours) && e.user != ours;
    return there ? e.user.substr(ours.size()) : on_it(e.name);
}

bool Soju::owns(const Net& e) const {
    const int p = port();
    return p && !e.servers.empty() && !e.password.empty() && e.servers.front() == "127.0.0.1/" + std::to_string(p) && e.password == password();
}

// ── there and back ──────────────────────────────────────────────────────

Done Soju::adopt(const Net& e, const std::string& nick) const {
    if (owns(e)) return {};
    if (e.password_unknown()) return std::unexpected(locked);
    if (e.servers.empty()) return std::unexpected("it has no server address");
    const auto at = static_cast<std::size_t>(e.selected);
    const auto server = store::parse_server_entry(e.servers[at < e.servers.size() ? at : 0], e.has(NetEntry::use_tls));
    const auto host = server.host.contains(':') ? "[" + server.host + "]" : server.host;
    const auto address = (server.tls ? "ircs://" : "irc+insecure://") + host + ":" + std::to_string(server.port);
    const auto name = name_on_it(e);

    // it doesn't connect yet: with its login and channels there first, the one
    // connection soju makes has them all, and isn't a guest's
    if (auto made = tell({"network", "create", "-addr", address, "-name", name, "-nick", nick, "-enabled", "false"}); made) {
        if (auto done = forget_settings(name); !done) return done;   // of one that had this name
    } else {
        // from an earlier try: it waits the same
        if (!made.error().contains("already exists")) return made;
        if (auto off = tell({"network", "update", name, "-addr", address, "-nick", nick, "-enabled", "false"}); !off) return off;
    }
    if (!e.password.empty()) {
        Done login;
        if (by_sasl(e.login)) {
            const bool own = !e.user.empty() && !e.has(NetEntry::use_global);
            login = tell({"sasl", "set-plain", "-network", name, own ? e.user : nick, e.password});
        } else if (by_nickserv(e.login)) {
            login = tell({"network", "update", name, "-connect-command", identify(e.password)});
        } else if (e.login == std::to_underlying(LoginMethod::server_password)) {
            login = tell({"network", "update", name, "-pass", e.password});
        }
        if (!login) return login;
    }
    for (const auto& c : e.channels) (void)tell({"channel", "create", c.name + "/" + name});   // there already is fine
    return tell({"network", "update", name, "-enabled", "true"});
}

Done Soju::go_through(Net& e, const std::string& nick) const {
    if (owns(e) || e.servers.empty()) return {};
    if (e.password_unknown()) return std::unexpected(locked);
    constexpr unsigned taken = NetEntry::use_tls | NetEntry::use_global | NetEntry::allow_invalid;
    const auto at = static_cast<std::size_t>(e.selected);
    const auto& server = e.servers[at < e.servers.size() ? at : 0];
    const bool tls = e.has(NetEntry::use_tls) || server.contains("/+");
    // its own address and login are kept first, to go back as it was
    auto all = directs();
    std::erase_if(all, [&](const Direct& d) { return on_it(d.name) == on_it(e.name); });
    all.push_back({e.name, server, tls, e.user, e.login, e.flags & taken, e.selected, e.servers});
    if (auto kept = write_directs(all); !kept) return kept;
    if (auto kept = keep_password(e.name, e.password); !kept) return kept;

    e.servers = {"127.0.0.1/" + std::to_string(port())};
    e.selected = 0;
    e.user = std::string{user} + "/" + on_it(e.name);
    e.set_password(password());
    e.login = std::to_underlying(LoginMethod::server_password);
    // the user name is soju's login now, so it isn't the global one. The nick
    // still is: with none of its own it follows the settings
    if (e.has(NetEntry::use_global)) e.nick.clear();
    else if (e.nick.empty()) e.nick = nick;
    e.flags &= ~taken;
    return {};
}

Done Soju::release(const Net& e) const {
    if (!owns(e)) return std::unexpected("That network isn't on your bouncer.");
    if (!direct(e)) return std::unexpected("Its own server isn't known any more: write it in the Network List, and it connects directly.");
    const auto name = name_on_it(e);
    if (auto gone = tell({"network", "delete", name}); !gone && !gone.error().contains("unknown network")) return gone;
    return forget_settings(name);
}

bool Soju::go_direct(Net& e) const {
    const auto was = direct(e);
    if (!was) return false;
    const auto name = name_on_it(e);
    const auto pw = own_password(e);
    e.servers = was->servers.empty() ? std::vector{was->server} : was->servers;
    e.selected = was->selected;
    e.flags |= was->flags | (was->tls ? unsigned{NetEntry::use_tls} : 0u);
    e.user = was->user;
    e.login = was->login;
    e.set_password(pw);
    auto all = directs();
    std::erase_if(all, [&](const Direct& d) { return on_it(d.name) == name; });
    (void)write_directs(all);
    (void)keep_password(was->name, "");
    return true;
}

std::optional<std::string> Soju::status() const {
    if (!running()) return {};
    // "Lab (irc+insecure://h:p) [connected as dee]: 3 channels"
    const auto said = admin({"network", "status"}, std::chrono::seconds{2}).value_or("");
    std::string out;
    for (std::string_view rest = said; !rest.empty();) {
        const auto line = client::next_item(rest, '\n');
        const auto from = line.find('['), to = line.find(']', from == line.npos ? 0 : from);
        if (from == line.npos || to == line.npos) continue;
        const auto after = line.substr(to + 1);
        out.append(line.substr(0, line.find_first_of(" ("))).append("\t").append(line.substr(from + 1, to - from - 1)).append("\t");
        out.append(after.starts_with(':') ? trimmed(after.substr(1)) : "").append("\n");
    }
    return out;
}

// ── who we are on one ───────────────────────────────────────────────────

std::string Soju::own_password(const Net& e) const {
    const auto was = direct(e);
    return read(pass_file(was ? was->name : e.name)).value_or("");
}
Done Soju::keep_password(std::string_view name, const std::string& pw) const {
    if (!pw.empty()) return write(pass_file(name), pw);
    std::error_code ec;
    std::filesystem::remove(file(pass_file(name)), ec);
    return {};
}

Soju::Identity Soju::identity(const Net& e, const std::string& nick) const {
    const auto was = direct(e);
    const int login = was ? was->login : 0;
    Identity out{nick, e.has(NetEntry::use_global) || e.nick.empty() ? "your nick in the Network List" : "this network's own nick", {}, {}};
    if (own_password(e).empty()) {
        out.login = "no login: you're connected as a guest";
    } else if (by_sasl(login)) {
        out.account = was && !was->user.empty() ? was->user : nick;
        out.login = "logged in to the account " + *out.account + " (SASL)";
    } else if (by_nickserv(login)) {
        out.account = nick;
        out.login = "identified to NickServ as " + nick;
    } else {
        out.login = "with the server password";
    }
    return out;
}

Done Soju::set_login(const Net& e, const std::string& account, const std::string& pw) const {
    if (!owns(e)) return std::unexpected("That network isn't on your bouncer.");
    const auto name = name_on_it(e);
    auto set = account.empty() ? tell({"sasl", "reset", "-network", name}) : tell({"sasl", "set-plain", "-network", name, account, pw});
    if (!set) return set;
    const auto was = direct(e);
    if (was && by_nickserv(was->login))   // it doesn't identify the old way too
        if (auto done = tell(connect_commands(name, "", setting(e, "commands").value_or(""))); !done) return done;
    // it logs in again with it
    for (const char* on : {"false", "true"})
        if (auto done = tell({"network", "update", name, "-enabled", on}); !done) return done;

    // for going back later
    if (auto kept = keep_password(was ? was->name : e.name, account.empty() ? "" : pw); !kept) return kept;
    auto all = directs();
    for (auto& d : all)
        if (on_it(d.name) == name) d.user = account, d.login = std::to_underlying(account.empty() ? LoginMethod::standard : LoginMethod::sasl);
    return write_directs(all);
}

std::optional<std::string> Soju::setting(const Net& e, std::string_view key) const {
    const auto all = parse_ini(read("nets.ini").value_or(""));
    const auto net = all.find(name_on_it(e));
    if (net == all.end()) return {};
    const auto it = net->second.find(key);
    return it == net->second.end() ? std::nullopt : std::optional{it->second};
}

Done Soju::change(const Net& e, const std::string& key, const std::string& value, std::string_view usual) const {
    if (setting(e, key).value_or(std::string{usual}) == value) return {};
    const auto was = direct(e);
    const auto pw = was && by_nickserv(was->login) ? own_password(e) : "";
    auto words = key == "commands" ? connect_commands(name_on_it(e), pw.empty() ? "" : identify(pw), value)
                                   : Words{"network", "update", name_on_it(e), "-" + key, value};
    if (auto told = tell(std::move(words)); !told) return told;
    auto all = parse_ini(read("nets.ini").value_or(""));
    all[name_on_it(e)][key] = value;
    return write("nets.ini", ini_text(all));
}
Done Soju::forget_settings(const std::string& name) const {
    auto all = parse_ini(read("nets.ini").value_or(""));
    return all.erase(name) ? write("nets.ini", ini_text(all)) : Done{};
}

std::expected<std::string, std::string> Soju::certfp(const Net& e, bool make) const {
    const auto said = admin({"certfp", make ? "generate" : "fingerprint", "-network", name_on_it(e)});
    if (!said) return said;
    constexpr std::string_view label = "SHA-256 fingerprint: ";
    const auto at = said->find(label);
    if (at == said->npos) return "";
    const auto from = at + label.size();
    return said->substr(from, said->find('\n', from) - from);
}

// ── channels ────────────────────────────────────────────────────────────

std::string Soju::channels(const Net& e) const {
    // "#chan [joined, detached]"
    const auto said = admin({"channel", "status", "-network", name_on_it(e)}).value_or("");
    std::string out;
    for (std::string_view rest = said; !rest.empty();) {
        const auto line = client::next_item(rest, '\n');
        const auto at = line.find('[');
        if (at == line.npos) continue;
        const auto state = line.substr(at + 1);
        out.append(trimmed(line.substr(0, at))).append("\t").append(state.substr(0, state.find(']'))).append("\n");
    }
    return out;
}
Done Soju::add_channel(const Net& e, const std::string& name) const {
    auto made = tell({"channel", "create", name + "/" + name_on_it(e)});
    if (!made && made.error().contains("already exists")) return {};
    return made;
}
Done Soju::delete_channel(const Net& e, const std::string& name) const { return tell({"channel", "delete", name + "/" + name_on_it(e)}); }
Done Soju::detach_channel(const Net& e, const std::string& name, bool detached) const {
    return tell({"channel", "update", name + "/" + name_on_it(e), "-detached", detached ? "true" : "false"});
}

}  // namespace nx::bouncer
