// SPDX-License-Identifier: MIT
#pragma once
// nx::dbus — a connection to the session bus. A program has it as a jaal
// subscription (stream.hpp): every message for us comes as an event, and what
// we say goes through a Bus, from any thread. A reply has the number send()
// gave for the call.

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <variant>

#include "../net/socket.hpp"
#include "wire.hpp"

namespace nx::dbus {

/// Where the session bus is, "" when there's none.
[[nodiscard]] std::string session_address();
/// With what %20 stands for: in the bus's address, and in a file:// one.
[[nodiscard]] std::string unescaped(std::string_view s);

class Connection {
public:
    /// Connects, logs in and says Hello. `addresses` as in DBUS_SESSION_BUS_ADDRESS.
    [[nodiscard]] static Result<Connection> open(std::string_view addresses, std::stop_token stop = {});

    /// Ours on the bus: ":1.42"
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] int  fd() const noexcept { return socket_.get(); }
    [[nodiscard]] bool sending() const noexcept { return !out_.empty(); }

    void queue(std::string_view message) { out_ += message; }
    /// As much as the socket takes.
    [[nodiscard]] Result<> flush();
    /// What has come, without waiting.
    [[nodiscard]] Result<> receive(std::vector<Message>& into);
    /// Send it and wait for the answer. For a program that does nothing else.
    [[nodiscard]] Result<Message> call(Message m, std::chrono::milliseconds patience, std::stop_token stop = {});

private:
    [[nodiscard]] Result<> log_in(std::stop_token stop);
    [[nodiscard]] Result<> wait(std::chrono::steady_clock::time_point until, std::stop_token stop);

    net::Fd       socket_;
    std::string   in_, out_, name_;
    std::size_t   skip_ = 0;      ///< what's still to come of a message that's too long
    std::uint32_t serial_ = 0;
};

struct Up   { std::string name; };
struct Down { std::string why; };
using BusEvent = std::variant<Up, Message, Down>;
using Emit = std::function<void(BusEvent)>;

/// What we say. Copies are the same one; any thread may use it, also before
/// there's a connection.
class Bus {
public:
    Bus();
    /// Its number, or 0 when it can't be sent: the bus is gone, or it's no message.
    std::uint32_t send(Message m) const;

private:
    friend void run_bus(const std::string&, const Bus&, std::stop_token, const Emit&);
    struct State;
    std::shared_ptr<State> state_;
};

/// Until it's told to stop or the bus goes; ends with a Down either way.
void run_bus(const std::string& address, const Bus& bus, std::stop_token stop, const Emit& emit);

// ── what's asked of the bus itself ──────────────────────────────────────

[[nodiscard]] Message to_bus(std::string member, std::vector<Value> body);
/// Answered with 1 if it's ours now; if not, it will be once those before us leave.
[[nodiscard]] Message request_name(std::string_view name);
[[nodiscard]] Message add_match(std::string_view rule);

// ── objects of ours ─────────────────────────────────────────────────────

struct Interface {
    std::string       name;
    std::string       xml;          ///< its methods and signals, for Introspect
    std::vector<Pair> properties;   ///< read-only
};
/// The answer to what every object is asked: its properties, what it can do.
/// Nothing when the call is for the object itself.
[[nodiscard]] std::optional<Message> answer(const Message& call, std::span<const Interface> object);
/// To what nobody took.
[[nodiscard]] Message unknown(const Message& call);

}  // namespace nx::dbus
