// SPDX-License-Identifier: MIT
#pragma once
// nx::store — the files people already have, as HexChat laid them out. Each is
// parsed from text and written back to text; what we don't know in a file
// stays in it. read_file() and write_file() are the only ones to touch a disk.

#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "../client/hub.hpp"

namespace nx::store {

/// "" when there's no such file.
[[nodiscard]] std::expected<std::string, std::string> read_file(const std::filesystem::path& path);
/// All of it or nothing, and only for our user to read: there are passwords in some.
[[nodiscard]] std::expected<void, std::string> write_file(const std::filesystem::path& path, std::string_view text);
/// Another program's settings, to begin with. Links are left out.
bool copy_folder(const std::filesystem::path& from, const std::filesystem::path& to);

/// `key = value` lines: hexchat.conf, tui.conf.
class Conf {
public:
    [[nodiscard]] static Conf parse(std::string_view text);
    [[nodiscard]] std::string text() const;

    [[nodiscard]] bool has(std::string_view key) const { return at_.contains(key); }
    [[nodiscard]] std::string_view get(std::string_view key, std::string_view otherwise = {}) const;
    [[nodiscard]] int  number(std::string_view key, int otherwise) const;
    [[nodiscard]] bool on(std::string_view key, bool otherwise) const { return number(key, otherwise) != 0; }
    void set(std::string_view key, std::string_view value);
    void set(std::string_view key, int value) { set(key, std::to_string(value)); }

private:
    std::vector<std::pair<std::string, std::string>> lines_;   ///< in the file's order
    std::map<std::string, std::size_t, std::less<>>  at_;
};

// ── servlist.conf: the Network List ─────────────────────────────────────

/// How to log in, as the file numbers it (L=).
enum class LoginMethod : int {
    standard = 0, msg_nickserv = 1, nickserv = 2, ns = 3, msg_ns = 4, auth = 5, sasl = 6, server_password = 7,
    challenge_auth = 8, custom = 9, sasl_external = 10, scram_sha1 = 11, scram_sha256 = 12, scram_sha512 = 13,
};

struct NetEntry {
    enum Flag : unsigned {
        cycle = 1, use_global = 2, use_tls = 4, auto_connect = 8, use_proxy = 16, allow_invalid = 32,
        favorite = 64, stay_online = 128, bouncer = 256,
    };
    std::string name, nick, nick2, user, realname, password, encoding;
    std::string secret;                         ///< K=, ours: the password is in the keyring, under this id
    int         login = 0;                      ///< a LoginMethod, or one newer than us
    unsigned    flags = cycle | use_global | use_proxy;
    int         selected = 0;                   ///< the server to start with
    std::vector<std::string>     servers;       ///< "host", "host/6667", "host/+6697"
    std::vector<std::string>     commands;
    std::vector<client::Channel> channels;
    std::vector<std::string>     unknown;       ///< lines we have no name for

    [[nodiscard]] bool has(Flag f) const noexcept { return flags & f; }
    /// The keyring has it, and hasn't said it yet. Who takes a password away takes
    /// `secret` with it, so that this is never "none": set_password() does.
    [[nodiscard]] bool password_unknown() const noexcept { return password.empty() && !secret.empty(); }
    void set_password(std::string_view p) {
        password = p;
        if (p.empty()) secret.clear();
    }
    bool operator==(const NetEntry&) const = default;
};

[[nodiscard]] std::vector<NetEntry> parse_networks(std::string_view text);
[[nodiscard]] std::string           networks_text(const std::vector<NetEntry>& list, std::string_view version);
[[nodiscard]] client::Server        parse_server_entry(std::string_view entry, bool tls);

/// The proxy to `host`, if any.
[[nodiscard]] net::Proxy make_proxy(const Conf& prefs, std::string_view host);

/// What to connect with: the network's own settings over the preferences.
[[nodiscard]] client::Plan make_plan(const NetEntry& net, const Conf& prefs,
                                     const std::filesystem::path& config_dir);

// ── ignore.conf, notify.conf, sts.conf, lastseen.conf ───────────────────

struct Friend {
    std::string nick, networks;                 ///< "" for every network, else "one,two"
    bool operator==(const Friend&) const = default;
};
[[nodiscard]] std::vector<client::Rules::Ignore> parse_ignores(std::string_view text);
[[nodiscard]] std::string ignores_text(const std::vector<client::Rules::Ignore>& list);
[[nodiscard]] std::vector<Friend> parse_friends(std::string_view text);
[[nodiscard]] std::string friends_text(const std::vector<Friend>& list);
/// The rules on `network` ("" for those that hold everywhere).
[[nodiscard]] client::Rules make_rules(const Conf& prefs, std::vector<client::Rules::Ignore> ignores,
                                       const std::vector<Friend>& friends, std::string_view network);

void parse_sts(std::string_view text, client::StsBook& into, client::Time now);
[[nodiscard]] std::string sts_text(const client::StsBook& book);
/// Network -> when we were last on it.
[[nodiscard]] client::ByName<client::Time> parse_last_seen(std::string_view text);
[[nodiscard]] std::string last_seen_text(const client::ByName<client::Time>& seen);

}  // namespace nx::store
