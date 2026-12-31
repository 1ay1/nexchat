// SPDX-License-Identifier: MIT
#include "store.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

#ifndef _WIN32
#include <cerrno>

#include <fcntl.h>
#include <unistd.h>
#endif

namespace nx::store {
namespace {

using client::next_item;
using client::next_word;
namespace fs = std::filesystem;

std::string_view trim(std::string_view s) {
    const auto from = s.find_first_not_of(" \t\r");
    if (from == s.npos) return {};
    return s.substr(from, s.find_last_not_of(" \t\r") - from + 1);
}

std::string_view next_line(std::string_view& rest) {
    auto line = next_item(rest, '\n');
    if (line.ends_with('\r')) line.remove_suffix(1);
    return line;
}

template <class T> T to_number(std::string_view s, T otherwise) {
    s = trim(s);
    T n{};
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    return ec == std::errc{} && end == s.data() + s.size() ? n : otherwise;
}

/// A value is one line, whoever gave it to us (a bouncer names networks).
std::string one_line(std::string_view s) {
    std::string out{s};
    std::ranges::replace_if(out, [](char c) { return c == '\n' || c == '\r' || c == '\0'; }, ' ');
    return out;
}

std::vector<std::string> list_of(std::string_view s) {
    std::vector<std::string> out;
    while (!s.empty())
        if (const auto item = trim(next_item(s, ',')); !item.empty()) out.emplace_back(item);
    return out;
}

}  // namespace

// ── files ───────────────────────────────────────────────────────────────

std::expected<std::string, std::string> read_file(const fs::path& path) {
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        if (ec) return std::unexpected("can't read " + path.string() + ": " + ec.message());
        return std::string{};
    }
    std::string text;
    char some[16384];
#ifdef _WIN32
    std::ifstream in{path, std::ios::binary};
    if (!in) return std::unexpected("can't read " + path.string());
    // read(), not a streambuf iterator: that one throws when the disk fails
    while (in.read(some, sizeof some), in.gcount() > 0) text.append(some, static_cast<std::size_t>(in.gcount()));
    if (in.bad()) return std::unexpected("can't read " + path.string());
#else
    // not a stream: on macOS a folder, or a disk that fails, is an empty file to those
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    ssize_t n = fd < 0 ? -1 : 0;
    while (fd >= 0 && ((n = ::read(fd, some, sizeof some)) > 0 || (n < 0 && errno == EINTR)))
        if (n > 0) text.append(some, static_cast<std::size_t>(n));
    const int why = errno;
    if (fd >= 0) ::close(fd);
    if (n < 0) return std::unexpected("can't read " + path.string() + ": " + std::generic_category().message(why));
#endif
    return text;
}

std::expected<void, std::string> write_file(const fs::path& path, std::string_view text) {
    std::error_code ec;
    // what a link points to is the file: someone keeps it with their dotfiles
    auto real = fs::is_symlink(path, ec) ? fs::weakly_canonical(path, ec) : path;
    if (ec || real.empty()) real = path;
    auto fresh = real;
    fresh += ".new";
    const auto fail = [&](std::string why) {
        fs::remove(fresh, ec);
        return std::unexpected("can't write " + path.string() + ": " + why);
    };
    fs::remove(fresh, ec);
    {
        std::ofstream out{fresh, std::ios::binary};
        if (!out) return fail("no file can be made there");
        // before there's anything in it to read
        fs::permissions(fresh, fs::perms::owner_read | fs::perms::owner_write, ec);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (!out) return fail("the disk is full, or gone");
    }
#ifndef _WIN32
    // on the disk before it takes the old one's place: the power may go
    if (const int fd = ::open(fresh.c_str(), O_RDONLY | O_CLOEXEC); fd >= 0) {
        const bool kept = ::fsync(fd) == 0;
        ::close(fd);
        if (!kept) return fail("the disk is full, or gone");
    }
#endif
    fs::rename(fresh, real, ec);
    if (ec) return fail(ec.message());
    return {};
}

bool copy_folder(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    // under another name until it's whole: half of it would be taken for all
    auto part = to;
    part += ".part";
    fs::remove_all(part, ec);
    if (!fs::create_directories(part, ec)) return false;
    fs::permissions(part, fs::perms::owner_all, ec);
    for (fs::recursive_directory_iterator it{from, fs::directory_options::skip_permission_denied, ec}, end; !ec && it != end; it.increment(ec)) {
        std::error_code skip;   // one that can't be read doesn't keep the others
        const auto there = part / it->path().lexically_relative(from);
        if (it->is_symlink(skip)) continue;
        if (it->is_directory(skip)) fs::create_directory(there, *it, skip);
        else if (it->is_regular_file(skip)) fs::copy_file(it->path(), there, skip);
    }
    fs::rename(part, to, ec);
    return !ec;
}

// ── key = value ─────────────────────────────────────────────────────────

Conf Conf::parse(std::string_view text) {
    Conf c;
    while (!text.empty()) {
        const auto line = next_line(text);
        const auto eq = line.find('=');
        if (eq == line.npos) continue;
        const auto key = trim(line.substr(0, eq));
        auto value = line.substr(eq + 1);
        if (value.starts_with(' ')) value.remove_prefix(1);   // the rest may be meant
        if (!key.empty()) c.set(key, value);
    }
    return c;
}

std::string Conf::text() const {
    std::string out;
    for (const auto& [key, value] : lines_) out.append(key).append(" = ").append(value).append("\n");
    return out;
}

std::string_view Conf::get(std::string_view key, std::string_view otherwise) const {
    const auto it = at_.find(key);
    return it == at_.end() ? otherwise : std::string_view{lines_[it->second].second};
}

int Conf::number(std::string_view key, int otherwise) const { return to_number(get(key), otherwise); }

void Conf::set(std::string_view key, std::string_view value) {
    const auto [it, added] = at_.try_emplace(std::string{key}, lines_.size());
    if (added) lines_.emplace_back(key, one_line(value));
    else lines_[it->second].second = one_line(value);
}

// ── networks ────────────────────────────────────────────────────────────

std::vector<NetEntry> parse_networks(std::string_view text) {
    std::vector<NetEntry> out;
    while (!text.empty()) {
        const auto line = next_line(text);
        if (line.size() < 2 || line[1] != '=') continue;
        const auto value = line.substr(2);
        if (line[0] == 'N') {
            out.emplace_back().name = value;
            out.back().flags = 0;   // the file says which are on
            continue;
        }
        if (out.empty()) continue;   // v=: the version that wrote it
        auto& net = out.back();
        switch (line[0]) {
            case 'I': net.nick = value; break;
            case 'i': net.nick2 = value; break;
            case 'U': net.user = value; break;
            case 'R': net.realname = value; break;
            case 'P': net.password = value; break;
            case 'K': net.secret = value; break;
            case 'E': net.encoding = value; break;
            case 'L': net.login = to_number(value, 0); break;
            case 'F': net.flags = to_number(value, 0u); break;
            case 'D': net.selected = to_number(value, 0); break;
            case 'S': net.servers.emplace_back(value); break;
            case 'C': net.commands.emplace_back(value); break;
            case 'J': {
                auto rest = value;
                const auto name = next_item(rest, ',');
                if (!name.empty()) net.channels.push_back({std::string{name}, std::string{rest}});
                break;
            }
            default: net.unknown.emplace_back(line);
        }
    }
    return out;
}

std::string networks_text(const std::vector<NetEntry>& list, std::string_view version) {
    std::string out = "v=" + one_line(version) + "\n\n";
    const auto put = [&](char key, std::string_view value) {
        out += key;
        out.append("=").append(one_line(value)).append("\n");
    };
    const auto put_some = [&](char key, std::string_view value) {
        if (!value.empty()) put(key, value);
    };
    for (const auto& net : list) {
        put('N', net.name);
        put_some('I', net.nick);
        put_some('i', net.nick2);
        put_some('U', net.user);
        put_some('R', net.realname);
        put_some('P', net.password);
        put_some('K', net.secret);
        if (net.login) put('L', std::to_string(net.login));
        put_some('E', net.encoding);
        put('F', std::to_string(net.flags));
        put('D', std::to_string(net.selected));
        for (const auto& s : net.servers) put('S', s);
        for (const auto& c : net.commands) put('C', c);
        for (const auto& c : net.channels) put('J', c.key.empty() ? c.name : c.name + "," + c.key);
        for (const auto& line : net.unknown) out.append(one_line(line)).append("\n");
        out += "\n";
    }
    return out;
}

client::Server parse_server_entry(std::string_view entry, bool tls) {
    entry = trim(entry);
    client::Server s;
    // the port is after the last slash; an IPv6 address has none of those
    const auto slash = entry.rfind('/');
    auto port = slash == entry.npos ? std::string_view{} : entry.substr(slash + 1);
    s.host = entry.substr(0, slash);
    if (s.host.starts_with('[') && s.host.ends_with(']')) s.host = s.host.substr(1, s.host.size() - 2);
    s.tls = tls || port.starts_with('+');
    if (port.starts_with('+')) port.remove_prefix(1);
    s.port = to_number<std::uint16_t>(port, 0);
    if (s.port == 0) s.port = s.tls ? 6697 : 6667;
    return s;
}

net::Proxy make_proxy(const Conf& prefs, std::string_view host) {
    using enum net::Proxy::Kind;
    const int kind = prefs.number("net_proxy_type", 0);
    if (prefs.number("net_proxy_use", 0) == 2 || kind < 1 || kind > 5) return {};   // 2: for file transfers only
    if (kind == 5) return net::system_proxy(host);
    net::Proxy proxy{static_cast<net::Proxy::Kind>(kind), std::string{prefs.get("net_proxy_host", "")}, 0, {}, {}};
    proxy.port = static_cast<std::uint16_t>(std::clamp(prefs.number("net_proxy_port", 0), 0, 65535));
    if (prefs.on("net_proxy_auth", false) || proxy.kind == socks4) {
        proxy.user = prefs.get("net_proxy_user", "");
        proxy.password = prefs.get("net_proxy_pass", "");
    }
    return proxy;
}

client::Plan make_plan(const NetEntry& net, const Conf& prefs, const fs::path& config_dir) {
    client::Plan plan;
    plan.name = net.name;
    auto& s = plan.settings;
    auto& login = s.login;
    const bool global = net.has(NetEntry::use_global);
    s.stay_online = net.has(NetEntry::stay_online);
    const auto text = [&](std::string_view key, std::string_view otherwise = {}) { return std::string{prefs.get(key, otherwise)}; };

    // ── who we are ──
    std::vector<std::string> nicks;
    if (!global) nicks = {net.nick, net.nick2};
    nicks.insert(nicks.end(), {text("irc_nick1"), text("irc_nick2"), text("irc_nick3")});
    for (auto& nick : nicks)
        if (!nick.empty() && !std::ranges::contains(login.nicks, nick)) login.nicks.push_back(std::move(nick));
    const auto mine = [&](const std::string& own, std::string_view key) {
        if (!global && !own.empty()) return own;
        auto value = text(key);
        return value.empty() && !login.nicks.empty() ? login.nicks.front() : value;
    };
    login.user = mine(net.user, "irc_user_name");
    // a space would end it; servers keep ten letters or so anyway
    std::ranges::replace(login.user, ' ', '_');
    login.realname = mine(net.realname, "irc_real_name");

    // ── logging in ──
    using enum LoginMethod;
    using Sasl = irc::LoginConfig::Sasl;
    const auto& password = net.password;
    const auto account = !net.user.empty() ? net.user : login.user;
    const auto log_in = [&](std::string mechanism) {
        if (password.empty()) return;
        login.sasl = Sasl::password;
        login.mechanism = std::move(mechanism);
        login.account = account;
        login.password = password;
    };
    const auto identify = [&](std::string line) {
        if (!password.empty()) s.identify = std::move(line);
    };
    switch (static_cast<LoginMethod>(net.login)) {
        case standard: case server_password: login.server_password = password; break;
        case msg_nickserv: identify("PRIVMSG NickServ :IDENTIFY " + password); break;
        case nickserv: identify("NICKSERV IDENTIFY " + password); break;
        case ns: identify("NS IDENTIFY " + password); break;
        case msg_ns: identify("PRIVMSG NS :IDENTIFY " + password); break;
        case auth: identify("AUTH " + account + " " + password); break;
        case sasl: log_in("PLAIN"); break;
        case scram_sha1: log_in("SCRAM-SHA-1"); break;
        case scram_sha256: log_in("SCRAM-SHA-256"); break;
        case scram_sha512: log_in("SCRAM-SHA-512"); break;
        case sasl_external: login.sasl = Sasl::external; break;
        case challenge_auth: s.q_account = account, s.q_password = password; break;
        case custom: break;
    }

    // ── the connection ──
    const bool tls = net.has(NetEntry::use_tls);
    for (const auto& entry : net.servers)
        if (auto server = parse_server_entry(entry, tls); !server.host.empty()) plan.servers.push_back(std::move(server));
    // the one that was chosen goes first
    if (net.selected > 0 && static_cast<std::size_t>(net.selected) < plan.servers.size())
        std::ranges::rotate(plan.servers, plan.servers.begin() + net.selected);
    if (!net.has(NetEntry::cycle) && plan.servers.size() > 1) plan.servers.resize(1);

    plan.tls.accept_invalid = net.has(NetEntry::allow_invalid);
    // a network's name may not climb out of the folder
    std::error_code ec;
    if (const bool plain_name = !net.name.empty() && net.name.find_first_of("/\\") == net.name.npos;
        plain_name && fs::exists(config_dir / "certs" / (net.name + ".pem"), ec))
        plan.tls.client_cert = (config_dir / "certs" / (net.name + ".pem")).string();
    else if (fs::exists(config_dir / "certs" / "client.pem", ec))
        plan.tls.client_cert = (config_dir / "certs" / "client.pem").string();

    plan.bind_host = text("net_bind_host");
    plan.encoding = net.encoding;
    plan.paced = prefs.on("net_throttle", true);
    if (net.has(NetEntry::use_proxy)) plan.proxy = make_proxy(prefs, plan.servers.empty() ? "" : plan.servers.front().host);
    plan.reconnect = prefs.on("net_auto_reconnect", true);
    plan.retry = std::chrono::seconds{std::clamp(prefs.number("net_reconnect_delay", 10), 1, 300)};

    // ── once there ──
    s.channels = net.channels;
    s.commands = net.commands;
    s.join_delay = std::chrono::seconds{std::clamp(prefs.number("irc_join_delay", 5), 0, 60)};
    s.part_message = text("irc_part_reason", "Leaving");
    s.addressee_suffix = text("completion_suffix", ",");
    s.quit_message = text("irc_quit_reason", "Leaving");
    s.away_message = text("away_reason", "I'm busy");
    if (prefs.on("irc_hide_version", false)) s.version.clear();
    s.history = prefs.on("irc_chathistory", true) ? s.history : 0;
    s.history_events = prefs.on("irc_history_events", true);
    s.answers_here = prefs.on("irc_answers_here", true);
    s.notices_here = prefs.number("irc_notice_pos", 0) != 1;
    s.multiline = prefs.on("gui_multiline", false);
    s.typing = prefs.on("gui_typing_send", false);
    s.rejoin_kicked = prefs.on("irc_auto_rejoin", false);
    s.ban_type = std::clamp(prefs.number("irc_ban_type", 1), 0, 3);
    s.metadata = prefs.on("irc_metadata", true);
    s.display_name = text("irc_display_name", "");
    s.avatar = text("irc_avatar", "");
    // the ping is every 30 seconds: less than two of them is no silence
    if (const int silence = prefs.number("net_ping_timeout", 60); silence > 0)
        s.dead_after = std::chrono::seconds{std::max(silence, 60) + 30};
    else s.dead_after = std::chrono::hours{24};
    return plan;
}

// ── lists ───────────────────────────────────────────────────────────────

std::vector<client::Rules::Ignore> parse_ignores(std::string_view text) {
    constexpr int except = 32;
    std::vector<client::Rules::Ignore> out;
    while (!text.empty()) {
        auto line = next_line(text);
        const auto key = trim(next_item(line, '='));
        if (key == "mask" && !trim(line).empty()) out.push_back({std::string{trim(line)}, 0, false});
        if (key != "type" || out.empty()) continue;
        const int type = to_number(line, 0);
        out.back().except = type & except;
        out.back().kinds = static_cast<std::uint8_t>(type & 0b1001'1111);
    }
    return out;
}

std::string ignores_text(const std::vector<client::Rules::Ignore>& list) {
    std::string out;
    for (const auto& i : list)
        out += "mask = " + one_line(i.mask) + "\ntype = " + std::to_string(i.kinds | (i.except ? 32 : 0)) + "\n\n";
    return out;
}

std::vector<Friend> parse_friends(std::string_view text) {
    std::vector<Friend> out;
    while (!text.empty()) {
        auto line = trim(next_line(text));
        const auto nick = next_word(line);
        if (!nick.empty()) out.push_back({std::string{nick}, std::string{line}});
    }
    return out;
}

std::string friends_text(const std::vector<Friend>& list) {
    std::string out;
    for (const auto& f : list) out += one_line(f.nick) + (f.networks.empty() ? "" : " " + one_line(f.networks)) + "\n";
    return out;
}

client::Rules make_rules(const Conf& prefs, std::vector<client::Rules::Ignore> ignores,
                         const std::vector<Friend>& friends, std::string_view network) {
    client::Rules r;
    r.ignores = std::move(ignores);
    r.words = list_of(prefs.get("irc_extra_hilight"));
    r.not_from = list_of(prefs.get("irc_no_hilight"));
    for (const auto& f : friends) {
        const auto only = list_of(f.networks);
        const auto here = [&](const auto& n) { return irc::same_name(n, network, irc::CaseMapping::ascii); };
        if (only.empty() || std::ranges::any_of(only, here)) r.friends.push_back(f.nick);
    }
    return r;
}

void parse_sts(std::string_view text, client::StsBook& into, client::Time now) {
    while (!text.empty()) {
        auto line = next_line(text);
        const auto host = next_word(line), port = next_word(line), until = next_word(line);
        const auto p = to_number<std::uint16_t>(port, 0);
        const auto left = std::chrono::floor<std::chrono::seconds>(client::parse_unix(until) - now);
        if (!host.empty() && p && left.count() > 0) into.set(host, p, left, now);
    }
}

std::string sts_text(const client::StsBook& book) {
    std::string out;
    for (const auto& [host, rule] : book.rules())
        out += host + " " + std::to_string(rule.port) + " " +
               std::to_string(std::chrono::floor<std::chrono::seconds>(rule.until).time_since_epoch().count()) + "\n";
    return out;
}

client::ByName<client::Time> parse_last_seen(std::string_view text) {
    client::ByName<client::Time> out;
    while (!text.empty()) {
        const auto line = next_line(text);
        const auto eq = line.rfind('=');   // a network's name may have one
        if (eq == line.npos || eq == 0) continue;
        // "1700000000.123"; before 0.5.4 it was whole seconds
        auto when = trim(line.substr(eq + 1));
        const auto t = client::parse_unix(client::next_item(when, '.'));
        int ms = 0;
        if (when.size() == 3) std::from_chars(when.data(), when.data() + 3, ms);
        if (t != client::Time{}) out.insert_or_assign(std::string{trim(line.substr(0, eq))}, t + std::chrono::milliseconds{std::max(ms, 0)});
    }
    return out;
}

std::string last_seen_text(const client::ByName<client::Time>& seen) {
    std::string out = "[seen]\n";
    for (const auto& [name, t] : seen) {
        const auto ms = std::chrono::floor<std::chrono::milliseconds>(t).time_since_epoch().count();
        out += one_line(name) + "=" + std::to_string(ms / 1000) + (ms % 1000 ? std::format(".{:03}", ms % 1000) : "") + "\n";
    }
    return out;
}

}  // namespace nx::store
