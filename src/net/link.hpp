// SPDX-License-Identifier: MIT
#pragma once
// nx::net — one connection to a server, from looking its name up to hanging
// up. run_link() has a thread to itself (a jaal stream: stream.hpp) and tells
// what happens; the program sends through the Outbox, from its own thread.
//
//   Outbox out;
//   run_link(options, out, stop, emit);       // over there; Closed comes last
//   out.send(Lane::talk, "PRIVMSG #c :hi");   // here; never waits
//   out.close("QUIT :bye");                   // and nothing after that

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <variant>
#include <vector>

#include "backlog.hpp"
#include "proxy.hpp"
#include "queue.hpp"
#include "transport.hpp"

namespace nx::net {

struct LinkOptions {
    std::string   host;
    std::uint16_t port = 6697;
    bool          tls = true;
    TlsOptions    tls_options;
    std::string   bind_host;   ///< connect from this address; "" for any
    Proxy         proxy;
    std::string   ident;       ///< whose connection our ident server says it is
    std::chrono::milliseconds timeout{30'000};   ///< to connect, and again to shake hands
};

struct LookingUp  { std::string host; };
struct Connecting { std::string address; };       ///< one for each address tried
struct Opened     { std::string address; std::optional<TlsInfo> tls; };
/// Without CR LF, never empty ones. Nothing more is read while too many are unread.
struct Lines      { std::vector<std::string> lines; Unread unread = {}; };
struct Sent       { std::vector<std::string> lines; };   ///< they waited for the pace until now
struct Closed     { std::string why; };           ///< "" when we asked for it
using LinkEvent = std::variant<LookingUp, Connecting, Opened, Lines, Sent, Closed>;

/// The sending end. Copies share one connection; use a new one for the next.
class Outbox {
public:
    Outbox();

    /// `line` without CR LF, from irc::compose().
    void send(Lane lane, std::string line, bool focused = false) const;
    void pace(Pace p) const;
    /// Forget what hasn't been sent; how many lines that was.
    std::size_t clear() const;
    [[nodiscard]] std::size_t waiting() const;
    /// Hang up, in two seconds at most. What the pace lets through still goes
    /// out, then `last`; the rest is dropped (all at once would be a flood,
    /// and the server would hang up before it reads the QUIT).
    void close(std::string last = {}) const;

private:
    friend void run_link(const LinkOptions&, const Outbox&, std::stop_token,
                         const std::function<void(LinkEvent)>&);
    struct State;
    std::shared_ptr<State> state_;
};

void run_link(const LinkOptions& options, const Outbox& outbox, std::stop_token stop,
              const std::function<void(LinkEvent)>& emit);

}  // namespace nx::net
