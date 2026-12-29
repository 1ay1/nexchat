// SPDX-License-Identifier: MIT
#pragma once
// nx::client::Bouncer — what stays online for us behind a connection: soju,
// ZNC, or the network itself (draft/persistence). Network fills it in
// (bouncer.cpp); it's empty on a plain server.

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nx::client {

struct Bouncer {
    enum class Kind : std::uint8_t { none, persist, znc, soju };

    /// A network it's on for us.
    struct Net {
        std::string id, name, host, nick, username, realname;
        std::string state;                       ///< "connected", "connecting", "disconnected"
        std::string error;                       ///< why it isn't connected, or ""
        int         port = 0;                    ///< 0: not said
        bool        tls = true;
        [[nodiscard]] const std::string& label() const noexcept { return name.empty() ? id : name; }
        bool operator==(const Net&) const = default;
    };

    Kind                kind = Kind::none;
    std::string         bound;                   ///< soju: the network this connection is on, by id
    std::vector<Net>    networks;
    bool                known = false;           ///< that's all of them
    std::optional<bool> stays;                   ///< persistence: are we kept online?

    [[nodiscard]] bool is_bouncer() const noexcept { return kind == Kind::soju || kind == Kind::znc; }
    /// By name or id.
    [[nodiscard]] const Net* find(std::string_view name) const;

    // ── on its way ──
    std::optional<bool> stay_wanted;             ///< asked for with /bouncer on or off
    bool                stay_asked = false;      ///< how it stands, asked by ourselves
    bool                table = false;           ///< ZNC's ListNetworks is coming
    std::vector<Net>    rows;                    ///< of it, so far
    std::vector<std::string> listed;             ///< soju: the ids in the list that's coming
    /// Something told to ZNC's *controlpanel, in one or more lines.
    struct Job { int answers; std::string done, refused; };
    std::deque<Job>     jobs;
    struct Search { std::string text; std::deque<std::string> places; int hits = 0; std::string trouble; };
    std::optional<Search> search;
};

/// "soju", "ZNC", "the network itself", "".
[[nodiscard]] std::string_view name_of(Bouncer::Kind k) noexcept;

/// `host[:port] [-notls] [nick]`, as /bouncer add has it after the name.
/// Port 6667 is without TLS unless there's a + before it.
struct BouncerAddress {
    std::string host, nick;
    int         port = 6697;
    bool        tls = true;
};
[[nodiscard]] std::optional<BouncerAddress> parse_bouncer_address(std::string_view args);

}  // namespace nx::client
