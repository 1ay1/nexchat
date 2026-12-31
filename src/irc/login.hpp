// SPDX-License-Identifier: MIT
#pragma once
// nx::irc::Login — from an open connection to "Welcome": capabilities, SASL,
// STS, and a nick that's free.
//
// It has no socket and no clock. Lines go in; what to send and what happened
// come out:
//
//   Login login{config};
//   run(login.start());
//   run(login.on(message));      // every message, for as long as it's connected
//
// After the welcome it still answers CAP NEW and CAP DEL.

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "message.hpp"
#include "scram.hpp"

namespace nx::irc {

struct LoginConfig {
    std::vector<std::string> nicks;       ///< in the order to try them
    std::string user, realname;
    std::string server_password;          ///< PASS; "" for none

    enum class Sasl : std::uint8_t { off, password, external } sasl = Sasl::off;
    std::string mechanism;                ///< only this one ("SCRAM-SHA-1"); "" for the best there is
    std::string account, password;
    std::string nonce;                    ///< random, new for every connection (Scram)
    bool sasl_required = false;           ///< without it, don't connect

    bool tls = false;
    bool tls_verified = false;            ///< the certificate is good: an STS policy counts
    bool plain_without_tls = false;       ///< send the password in clear text if need be

    std::vector<std::string> caps;        ///< to ask for, when the server has them
    std::vector<std::string> caps_without_history;   ///< and these when it has no draft/chathistory
    std::string away;                     ///< why we're away: said before anyone sees us (draft/pre-away)
};

namespace event {
struct Welcome     { std::string nick; };
struct CapsChanged {};
struct LoggedIn    {};                              ///< SASL worked
struct SaslFailed  { std::string why; };            ///< and we go on without
struct StsUpgrade  { std::uint16_t port; };         ///< hang up, come back with TLS on this port
struct StsPolicy   { std::uint64_t seconds; };      ///< TLS only, for this long (0: forget it)
struct Refused     { std::string why; };            ///< it's over: hang up
}  // namespace event
using LoginEvent = std::variant<event::Welcome, event::CapsChanged, event::LoggedIn, event::SaslFailed,
                                event::StsUpgrade, event::StsPolicy, event::Refused>;

struct LoginStep {
    std::vector<std::string> send;        ///< lines, without CR LF
    std::vector<LoginEvent>  events;
};

class Login {
public:
    explicit Login(LoginConfig config);

    [[nodiscard]] LoginStep start();
    [[nodiscard]] LoginStep on(const Message& m);

    [[nodiscard]] bool registered() const noexcept { return phase_ == Phase::online; }
    [[nodiscard]] bool has(std::string_view cap) const { return enabled_.contains(cap); }
    /// Someone else had the nick we'd rather have.
    [[nodiscard]] bool first_nick_taken() const noexcept { return first_taken_; }
    /// What the server said with it ("max-bytes=4096,max-lines=24"), or "".
    [[nodiscard]] std::string_view value(std::string_view cap) const {
        const auto it = offered_.find(cap);
        return it == offered_.end() ? std::string_view{} : it->second;
    }

private:
    enum class Phase : std::uint8_t { idle, registering, online, over };
    enum class Mech : std::uint8_t { none, external, scram_sha512, scram_sha256, scram_sha1, plain };
    [[nodiscard]] static bool is_scram(Mech m) noexcept { return m >= Mech::scram_sha512 && m <= Mech::scram_sha1; }
    [[nodiscard]] static std::string_view name_of(Mech m) noexcept;

    void send(std::string_view command, std::initializer_list<std::string_view> params);
    void refuse(std::string why);

    void on_cap(const Message& m);
    void offer(std::string_view list);
    void withdraw(std::string_view list);
    bool sts(std::string_view value);     ///< false: we're leaving
    void request_offered();
    void next_request();
    void settle();                        ///< nothing left to wait for: CAP END

    [[nodiscard]] Mech pick_mech() const;
    [[nodiscard]] bool start_sasl();
    void on_authenticate(std::string_view chunk);
    void authenticate(std::string_view payload);
    void sasl_failed(std::string why);

    void next_nick(bool taken, std::string_view why);

    LoginConfig cfg_;
    LoginStep   step_;
    Phase       phase_ = Phase::idle;
    std::string nick_;
    std::size_t nicks_tried_ = 0, nicks_made_up_ = 0;
    bool        first_taken_ = false;

    std::map<std::string, std::string, std::less<>> offered_;   ///< name -> value
    std::set<std::string, std::less<>>              enabled_;
    std::deque<std::vector<std::string>>            requests_;  ///< the first is on its way
    bool cap_ended_ = false;

    Mech                       mech_ = Mech::none;              ///< while SASL runs
    bool                       logged_in_ = false;
    bool                       answered_ = false;               ///< we've sent credentials
    std::optional<Scram>       scram_;
    std::string                incoming_;                       ///< AUTHENTICATE, in pieces of 400
    std::optional<std::string> mechs_;                          ///< from 908
};

}  // namespace nx::irc
