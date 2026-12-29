// SPDX-License-Identifier: MIT
#include "bus.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "../client/text.hpp"

namespace nx::dbus {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using client::next_item;

constexpr const char* bus_name = "org.freedesktop.DBus";
constexpr const char* bus_path = "/org/freedesktop/DBus";

int hex(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/// One address: "unix:path=/run/user/1000/bus,guid=…"
Result<net::Fd> connect_to(std::string_view address) {
    if (next_item(address, ':') != "unix") return std::unexpected("only a unix socket will do");
    std::string where;
    while (!address.empty()) {
        auto value = next_item(address, ',');
        const auto key = next_item(value, '=');
        if (key == "path") where = unescaped(value);
        if (key == "abstract") where = '\0' + unescaped(value);
    }
    sockaddr_un to{};
    to.sun_family = AF_UNIX;
    if (where.empty() || where.size() >= sizeof to.sun_path) return std::unexpected("no path in the bus's address");
    std::memcpy(to.sun_path, where.data(), where.size());
    const bool abstract = where[0] == '\0';
    const auto length = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + where.size() + (abstract ? 0 : 1));

    net::Fd fd{::socket(AF_UNIX, SOCK_STREAM, 0)};
    if (!fd) return std::unexpected(net::system_error(errno));
    ::fcntl(fd.get(), F_SETFD, FD_CLOEXEC);
    ::fcntl(fd.get(), F_SETFL, ::fcntl(fd.get(), F_GETFL) | O_NONBLOCK);
    if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&to), length) != 0) return std::unexpected(net::system_error(errno));
    return fd;
}

}  // namespace

std::string unescaped(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) {
            out += static_cast<char>(hex(s[i + 1]) * 16 + hex(s[i + 2]));
            i += 2;
        } else out += s[i];
    }
    return out;
}

std::string session_address() {
    if (const char* a = std::getenv("DBUS_SESSION_BUS_ADDRESS"); a && *a) return a;
    // where systemd has it, when nobody said
    const char* dir = std::getenv("XDG_RUNTIME_DIR");
    const auto path = std::string{dir ? dir : ""} + "/bus";
    struct stat st {};
    return dir && *dir && ::stat(path.c_str(), &st) == 0 && S_ISSOCK(st.st_mode) && st.st_uid == ::getuid() ? "unix:path=" + path : "";
}

// ── the connection ──────────────────────────────────────────────────────

Result<Connection> Connection::open(std::string_view addresses, std::stop_token stop) {
    std::string why = "there's no session bus";
    while (!addresses.empty()) {
        auto fd = connect_to(next_item(addresses, ';'));
        if (!fd) {
            why = fd.error();
            continue;
        }
        Connection c;
        c.socket_ = std::move(*fd);
        if (const auto in = c.log_in(stop); !in) {
            why = in.error();
            continue;
        }
        const auto hello = c.call(to_bus("Hello", {}), 10s, stop);
        if (!hello) return std::unexpected(hello.error());
        c.name_ = hello->text(0);
        return c;
    }
    return std::unexpected(std::move(why));
}

Result<> Connection::log_in(std::stop_token stop) {
    // who we are, in hex; the socket proves it
    static constexpr char digits[] = "0123456789abcdef";
    out_ = '\0';
    out_ += "AUTH EXTERNAL ";
    for (const char c : std::to_string(::getuid())) out_ += digits[c >> 4], out_ += digits[c & 15];
    out_ += "\r\n";
    const auto until = Clock::now() + 10s;
    while (!in_.contains("\r\n")) {
        if (const auto sent = flush(); !sent) return sent;
        if (const auto ready = wait(until, stop); !ready) return ready;
        char part[512];
        const auto n = ::recv(socket_.get(), part, sizeof part, 0);
        if (n == 0) return std::unexpected("the bus hung up");
        if (n < 0 && errno != EAGAIN && errno != EINTR) return std::unexpected(net::system_error(errno));
        if (n > 0) in_.append(part, static_cast<std::size_t>(n));
        if (in_.size() > 4096) return std::unexpected("that isn't D-Bus");
    }
    if (!in_.starts_with("OK ")) return std::unexpected("the bus doesn't know us");
    in_.clear();
    out_ += "BEGIN\r\n";
    return {};
}

/// For something to read, or room to write if there's something to.
Result<> Connection::wait(Clock::time_point until, std::stop_token stop) {
    for (;;) {
        if (stop.stop_requested()) return std::unexpected("stopped");
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now());
        if (left <= 0ms) return std::unexpected("the bus doesn't answer");
        pollfd p{socket_.get(), static_cast<short>(sending() ? POLLIN | POLLOUT : POLLIN), 0};
        if (::poll(&p, 1, static_cast<int>(std::min(left, 100ms).count())) > 0) return {};
    }
}

Result<> Connection::flush() {
    std::size_t done = 0;
    while (done < out_.size()) {
        const auto n = ::send(socket_.get(), out_.data() + done, out_.size() - done, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) break;
        if (n < 0) return std::unexpected(net::system_error(errno));
        done += static_cast<std::size_t>(n);
    }
    out_.erase(0, done);
    return {};
}

Result<> Connection::receive(std::vector<Message>& into) {
    char part[16384];
    const auto n = ::recv(socket_.get(), part, sizeof part, 0);
    if (n == 0) return std::unexpected("the bus hung up");
    if (n < 0) return errno == EAGAIN || errno == EINTR ? Result<>{} : std::unexpected(net::system_error(errno));
    std::string_view got{part, static_cast<std::size_t>(n)};
    const auto past = std::min(skip_, got.size());
    skip_ -= past;
    got.remove_prefix(past);
    in_ += got;
    std::string_view rest = in_;
    while (rest.size() >= 16) {
        const auto size = message_size(rest);
        if (!size) return std::unexpected(size.error());
        if (*size > max_message) {
            const auto here = std::min(*size, rest.size());
            skip_ = *size - here;
            rest.remove_prefix(here);
            continue;
        }
        if (rest.size() < *size) break;
        // one we can't read is theirs, and no reason to leave the bus
        if (auto m = read_message(rest.substr(0, *size))) into.push_back(std::move(*m));
        rest.remove_prefix(*size);
    }
    in_.erase(0, in_.size() - rest.size());
    return {};
}

Result<Message> Connection::call(Message m, std::chrono::milliseconds patience, std::stop_token stop) {
    m.serial = ++serial_;
    const auto bytes = write_message(m);
    if (!bytes) return std::unexpected(bytes.error());
    queue(*bytes);
    const auto until = Clock::now() + patience;
    std::vector<Message> got;
    for (;;) {
        if (const auto sent = flush(); !sent) return std::unexpected(sent.error());
        if (const auto ready = wait(until, stop); !ready) return std::unexpected(ready.error());
        if (const auto read = receive(got); !read) return std::unexpected(read.error());
        for (auto& g : got) {
            if (g.reply_to != m.serial) continue;
            if (g.type == Message::Type::error) return std::unexpected(g.error + ": " + std::string{g.text(0)});
            if (g.type == Message::Type::reply) return std::move(g);
        }
        got.clear();
    }
}

// ── what we say ─────────────────────────────────────────────────────────

struct Bus::State {
    std::mutex                 lock;
    std::string                out;
    bool                       over = false;
    std::atomic<std::uint32_t> serial{16};   // below are those of Connection::call
    net::Waker                 waker;
};

Bus::Bus() : state_(std::make_shared<State>()) {}

std::uint32_t Bus::send(Message m) const {
    m.serial = ++state_->serial;
    const auto bytes = write_message(m);
    if (!bytes) return 0;
    {
        const std::scoped_lock hold{state_->lock};
        // it isn't taking any: a bus that's stuck doesn't get to fill the memory
        if (state_->over || state_->out.size() > 2 * max_message) return 0;
        state_->out += *bytes;
    }
    state_->waker.wake();
    return m.serial;
}

void run_bus(const std::string& address, const Bus& bus, std::stop_token stop, const Emit& emit) {
    auto& box = *bus.state_;
    const std::stop_callback wake{stop, [&] { box.waker.wake(); }};
    const auto end = [&](std::string why) {
        {
            const std::scoped_lock hold{box.lock};
            box.over = true;
            box.out.clear();
        }
        emit(Down{std::move(why)});
    };
    auto c = Connection::open(address, stop);
    if (!c) return end(c.error());
    emit(Up{c->name()});

    std::vector<Message> got;
    for (;;) {
        box.waker.drain();
        if (const auto sent = c->flush(); !sent) return end(sent.error());
        if (!c->sending()) {        // what's stuck stays in the box, which has a limit
            {
                const std::scoped_lock hold{box.lock};
                c->queue(std::exchange(box.out, {}));
            }
            if (const auto sent = c->flush(); !sent) return end(sent.error());
        }
        if (stop.stop_requested()) return end("stopped");
        pollfd p[] = {{c->fd(), static_cast<short>(c->sending() ? POLLIN | POLLOUT : POLLIN), 0}, {box.waker.fd(), POLLIN, 0}};
        if (::poll(p, 2, -1) < 0) continue;
        if (p[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            const auto read = c->receive(got);
            for (auto& m : got) emit(std::move(m));
            got.clear();
            if (!read) return end(read.error());
        }
    }
}

Message to_bus(std::string member, std::vector<Value> body) {
    return call(bus_name, bus_path, bus_name, std::move(member), std::move(body));
}
Message request_name(std::string_view name) { return to_bus("RequestName", {str(name), u32(0)}); }
Message add_match(std::string_view rule) {
    auto m = to_bus("AddMatch", {str(rule)});
    m.flags = Message::no_reply;
    return m;
}

// ── objects of ours ─────────────────────────────────────────────────────

std::optional<Message> answer(const Message& call, std::span<const Interface> object) {
    const auto is = [&](std::string_view interface, std::string_view member) {
        return call.member == member && (call.interface == interface || call.interface.empty());
    };
    if (is("org.freedesktop.DBus.Peer", "Ping")) return reply(call);
    if (is("org.freedesktop.DBus.Introspectable", "Introspect")) {
        std::string xml = "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
                          " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n<node>\n";
        for (const auto& i : object) {
            xml += " <interface name=\"" + i.name + "\">\n" + i.xml;
            for (const auto& p : i.properties) xml += "  <property name=\"" + p.key + "\" type=\"" + p.value.type + "\" access=\"read\"/>\n";
            xml += " </interface>\n";
        }
        return reply(call, {str(xml + "</node>\n")});
    }
    const bool one = is("org.freedesktop.DBus.Properties", "Get"), all = is("org.freedesktop.DBus.Properties", "GetAll");
    if (is("org.freedesktop.DBus.Properties", "Set"))
        return failure(call, "org.freedesktop.DBus.Error.PropertyReadOnly", "It can't be set");
    if (!one && !all) return std::nullopt;
    for (const auto& i : object) {
        if (call.text(0) != i.name) continue;
        if (all) return reply(call, {dict(i.properties)});
        for (const auto& p : i.properties)
            if (p.key == call.text(1)) return reply(call, {variant(p.value)});
        return failure(call, "org.freedesktop.DBus.Error.UnknownProperty", "There's no such property");
    }
    return failure(call, "org.freedesktop.DBus.Error.UnknownInterface", "There's no such interface");
}

Message unknown(const Message& call) {
    return failure(call, "org.freedesktop.DBus.Error.UnknownMethod", "There's no " + call.interface + "." + call.member + " at " + call.path);
}

}  // namespace nx::dbus
