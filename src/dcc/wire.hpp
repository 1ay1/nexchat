// SPDX-License-Identifier: MIT
#pragma once
// nx::dcc — one transfer or direct chat on the wire, from opening a port or
// connecting to the last byte. run_wire() has a thread to itself (a jaal
// stream: stream.hpp) and tells what happens; Transfers steers it with a
// Control. Finished or Failed comes last, or nothing when it was told to stop.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "../net/backlog.hpp"
#include "../net/proxy.hpp"

namespace nx::dcc {

/// So many bytes a second, over all who share it. Copies are the same one.
class Throttle {
public:
    using Time = std::chrono::steady_clock::time_point;

    explicit Throttle(std::uint64_t a_second = 0);   ///< 0: as fast as it goes
    void limit(std::uint64_t a_second) const;
    /// How many of `want` may go now; they count as gone.
    [[nodiscard]] std::size_t take(std::size_t want, Time now) const;
    void give_back(std::size_t unused) const;

private:
    struct State;
    std::shared_ptr<State> state_;
};

/// The other side's word on a transfer that is under way already.
class Control {
public:
    Control();

    /// Where to connect to: the answer to a passive offer.
    void go(std::string host, std::uint16_t port) const;
    /// Begin at this byte. False: too late, it has begun.
    [[nodiscard]] bool start_at(std::uint64_t at) const;
    /// A line of a direct chat, without CR LF.
    void say(std::string line) const;

private:
    friend class Wire;
    struct State;
    std::shared_ptr<State> state_;
};

struct WireOptions {
    enum class Job : std::uint8_t { send, receive, chat } job = Job::chat;
    /// `answer`: they open the port, and Control::go() says where.
    /// `either`: listen, but `answer` if nobody could reach us.
    enum class Reach : std::uint8_t { connect, listen, answer, either } reach = Reach::connect;

    std::string   host;                  ///< connect: an address, never a name
    std::uint16_t port = 0;
    net::Proxy    proxy;                 ///< to connect through
    std::uint16_t port_first = 0, port_last = 0;   ///< listen on one of these; 0 for any
    std::string   own_host;              ///< listen: the address to tell; "" for the one that leads to
    std::string   server;                ///< …this

    std::string   path;                  ///< send: the file. receive: the folder
    std::string   done_folder;           ///< receive: where whole files go; "" for the same
    std::string   name;                  ///< receive: a safe_name()
    std::uint64_t size = 0;              ///< receive: as announced, and not a byte more
    bool          resume = true;         ///< receive: go on with what's there
    int           permissions = 0600;

    bool          fast = true;           ///< send: don't wait for each block to be acknowledged
    std::size_t   block = 1024;          ///< …which are this long
    Throttle      own_limit, all_limit;
    std::chrono::seconds timeout{180}, stall{60};   ///< 0: never
};

struct Ready     { std::string address; std::uint16_t port = 0; std::uint64_t size = 0; };   ///< tell them; port 0: passive
struct Partial   { std::uint64_t at = 0; };           ///< that much is here: Control::start_at() what they agree to
struct Connected { std::string address; };
struct Progress  { std::uint64_t at = 0, cps = 0; };
struct Heard     { std::vector<std::string> lines; net::Unread unread = {}; };
struct Finished  { std::string path; std::uint64_t cps = 0; };
struct Failed {
    enum class Why : std::uint8_t { error, file, timeout, stalled } why = Why::error;
    std::string text;
};
using WireEvent = std::variant<Ready, Partial, Connected, Progress, Heard, Finished, Failed>;

void run_wire(const WireOptions& options, const Control& control, std::stop_token stop,
              const std::function<void(WireEvent)>& emit);

/// Acknowledgements count in 32 bits, and files don't: the next position after
/// `before` that ends in `ack`.
[[nodiscard]] constexpr std::uint64_t unwrap_ack(std::uint64_t before, std::uint32_t ack) noexcept {
    const auto at = (before & ~std::uint64_t{0xffffffff}) | ack;
    return at < before ? at + (std::uint64_t{1} << 32) : at;
}

/// "photo.jpg", 2 -> "photo (2).jpg"
[[nodiscard]] std::string numbered(std::string_view name, int n);

}  // namespace nx::dcc
