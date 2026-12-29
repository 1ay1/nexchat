// SPDX-License-Identifier: MIT
#include "link.hpp"

#include "identd.hpp"

#include <algorithm>
#include <array>
#include <mutex>
#include <thread>
#include <utility>

namespace nx::net {

struct Outbox::State {
    std::mutex mutex;
    SendQueue  queue;
    bool       closing = false;
    std::string last;
    Waker      waker;
    Backlog    unread{waker};
};

Outbox::Outbox() : state_(std::make_shared<State>()) {}

void Outbox::send(Lane lane, std::string line, bool focused) const {
    {
        const std::lock_guard lock{state_->mutex};
        if (state_->closing) return;
        state_->queue.push(lane, std::move(line), focused);
    }
    state_->waker.wake();
}
void Outbox::pace(Pace p) const {
    {
        const std::lock_guard lock{state_->mutex};
        state_->queue.pace(p);
    }
    state_->waker.wake();
}
std::size_t Outbox::clear() const {
    const std::lock_guard lock{state_->mutex};
    const auto n = state_->queue.size();
    state_->queue.clear();
    return n;
}
std::size_t Outbox::waiting() const {
    const std::lock_guard lock{state_->mutex};
    return state_->queue.size();
}
void Outbox::close(std::string last) const {
    {
        const std::lock_guard lock{state_->mutex};
        if (state_->closing) return;
        state_->closing = true;
        state_->last = std::move(last);
    }
    state_->waker.wake();
}

namespace {

using namespace std::chrono_literals;
using namespace std::string_literals;
using Clock = std::chrono::steady_clock;
using Emit = std::function<void(LinkEvent)>;

constexpr auto   head_start = 250ms;          // RFC 8305: before the next address
constexpr auto   goodbye = 2s;
constexpr std::size_t longest_line = 64 * 1024;   // tags take 8 KiB, bouncers a bit more
constexpr std::size_t read_at_once = 64 * 1024;   // then see to sending

/// We hung up while it was still connecting: Closed says no more.
struct Cancelled {};

/// Everything a wait needs to end early.
struct Watch {
    Waker&                      waker;
    std::stop_token             stop;
    std::function<bool()>       closing;

    enum class Woke : std::uint8_t { ready, timeout, called };

    /// Until something in `fds` is ready, the outbox calls, or the time is up.
    Woke wait(std::vector<pollfd>& fds, std::optional<Time> until) const {
        fds.push_back(sys::wants(waker.fd(), POLLIN));
        int ms = -1;
        if (until) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(*until - Clock::now());
            ms = static_cast<int>(std::clamp<long long>(left.count(), 0, 1'000'000));
        }
        const int n = sys::poll(fds.data(), fds.size(), ms);
        const bool called = n > 0 && fds.back().revents;
        fds.pop_back();
        if (called) {
            waker.drain();
            return Woke::called;
        }
        return n > 0 ? Woke::ready : n == 0 ? Woke::timeout : Woke::called;   // EINTR: look again
    }
    /// The same while there's nothing to send yet: false when the time is up.
    bool connecting(std::vector<pollfd>& fds, Time until) const {
        for (;;) {
            if (stop.stop_requested() || closing()) throw Cancelled{};
            switch (wait(fds, until)) {
                case Woke::ready:   return true;
                case Woke::timeout: return Clock::now() < until;
                case Woke::called:  break;
            }
        }
    }
    Result<> connecting(const Transport& t, Io::State wants, Time until) const {
        std::vector<pollfd> fds{sys::wants(t.fd(), wants == Io::State::wants_write ? POLLOUT : POLLIN)};
        if (connecting(fds, until)) return {};
        return std::unexpected("timed out"s);
    }
};

/// getaddrinfo() can't be interrupted, so it gets a thread we can walk away from.
Result<std::vector<Address>> look_up_on_a_thread(const Watch& watch, std::string host, std::uint16_t port, Time until) {
    struct Shared {
        std::mutex mutex;
        std::optional<Result<std::vector<Address>>> found;
        Waker done;
    };
    const auto shared = std::make_shared<Shared>();
    std::thread([shared, host = std::move(host), port] {
        auto found = look_up(host, port);
        {
            const std::lock_guard lock{shared->mutex};
            shared->found = std::move(found);
        }
        shared->done.wake();
    }).detach();
    std::vector<pollfd> fds{sys::wants(shared->done.fd(), POLLIN)};
    for (;;) {
        if (!watch.connecting(fds, until)) return std::unexpected("looking up the name timed out"s);
        const std::lock_guard lock{shared->mutex};
        if (shared->found) return std::move(*shared->found);
    }
}

/// The resolver's order, but the two kinds of address taking turns.
void take_turns(std::vector<Address>& all) {
    if (all.empty()) return;
    std::vector<Address> first, second;
    for (const auto& a : all) (a.family() == all.front().family() ? first : second).push_back(a);
    all.clear();
    for (std::size_t i = 0; i < std::max(first.size(), second.size()); ++i) {
        if (i < first.size()) all.push_back(first[i]);
        if (i < second.size()) all.push_back(second[i]);
    }
}

struct Reached {
    Fd          fd;
    std::string address;
};

/// The first address to answer. A dead one costs the others a head start.
/// `to` keeps those that haven't had their chance yet.
Result<Reached> race(const Watch& watch, const Emit& emit, std::vector<Address>& to,
                     const std::vector<Address>& from, Time until) {
    struct Attempt {
        Fd      fd;
        Address address;
    };
    std::vector<Attempt> running;
    std::string why = "no address";
    Time next_start = Clock::now();
    for (;;) {
        if (!to.empty() && (running.empty() || Clock::now() >= next_start)) {
            const Address address = to.front();
            to.erase(to.begin());
            const Address* bind_to = nullptr;
            if (!from.empty()) {
                const auto it = std::ranges::find(from, address.family(), &Address::family);
                if (it == from.end()) {
                    why = "can't reach " + address.text() + " from the address to bind to";
                    continue;
                }
                bind_to = &*it;
            }
            emit(Connecting{address.text()});
            if (auto fd = start_connect(address, bind_to)) running.push_back({std::move(*fd), address});
            else why = fd.error();
            next_start = Clock::now() + head_start;
            continue;
        }
        if (running.empty()) return std::unexpected(why);

        std::vector<pollfd> fds;
        for (const auto& a : running) fds.push_back(sys::wants(a.fd.get(), POLLOUT));
        const bool more = !to.empty();
        if (!watch.connecting(fds, more ? std::min(until, next_start) : until)) {
            if (Clock::now() >= until) return std::unexpected("timed out"s);
            continue;
        }
        for (std::size_t i = fds.size(); i-- > 0;) {
            if (!fds[i].revents) continue;
            const int error = connect_error(running[i].fd.get());
            if (!error) {
                for (std::size_t other = 0; other < running.size(); ++other)
                    if (other != i) to.push_back(running[other].address);
                return Reached{std::move(running[i].fd), running[i].address.text()};
            }
            why = system_error(error);
            running.erase(running.begin() + static_cast<std::ptrdiff_t>(i));
            next_start = Clock::now();
        }
    }
}

Result<> write_all(const Watch& watch, Transport& t, std::string_view bytes, Time until) {
    while (!bytes.empty()) {
        const Io io = t.write(bytes);
        if (io.state == Io::State::ok) bytes.remove_prefix(io.count);
        else if (io.state == Io::State::failed) return std::unexpected(io.error);
        else if (io.state == Io::State::closed) return std::unexpected("hung up"s);
        else if (auto r = watch.connecting(t, io.state, until); !r) return r;
    }
    return {};
}

/// Through the proxy; what the server said already comes back.
Result<std::string> ask_proxy(const Watch& watch, Transport& t, const LinkOptions& o, Time until) {
    ProxyHandshake shake{o.proxy, o.host, o.port};
    auto send = shake.start();
    for (std::array<char, 4096> buffer;;) {
        if (!send) return std::unexpected(send.error());
        if (auto r = write_all(watch, t, *send, until); !r) return std::unexpected("proxy: " + r.error());
        if (shake.done()) return shake.rest();
        const Io io = t.read(buffer);
        if (io.state == Io::State::ok) send = shake.feed({buffer.data(), io.count});
        else if (io.state == Io::State::closed) return std::unexpected("proxy: it hung up"s);
        else if (io.state == Io::State::failed) return std::unexpected("proxy: " + io.error);
        else if (auto r = watch.connecting(t, io.state, until); !r) return std::unexpected("proxy: " + r.error());
        else send = ""s;
    }
}

struct Hello {
    std::optional<TlsInfo> tls;
    std::string            early;   ///< the server's first words, if the proxy passed some on
};
struct Refusal {
    std::string why;
    bool        elsewhere;          ///< another of its addresses may do better
};

/// From a connected socket to a server we can talk to.
std::expected<Hello, Refusal> shake_hands(const Watch& watch, Transport& t, const LinkOptions& o, Time until) {
    Hello hello;
    if (o.proxy.kind != Proxy::Kind::none) {
        auto r = ask_proxy(watch, t, o, until);
        if (!r) return std::unexpected(Refusal{r.error(), false});
        hello.early = std::move(*r);
    }
    if (!o.tls) return hello;
    // a server waits for TLS's hello: this is somebody else's voice
    if (!hello.early.empty()) return std::unexpected(Refusal{"proxy: it sent something of its own", false});
    if (auto r = t.start_tls(o.host, o.tls_options); !r) return std::unexpected(Refusal{r.error(), false});
    for (Io io; (io = t.handshake()).state != Io::State::ok;) {
        if (io.state == Io::State::failed) return std::unexpected(Refusal{io.error, !t.untrusted()});
        if (auto r = watch.connecting(t, io.state, until); !r)
            return std::unexpected(Refusal{"TLS: " + r.error(), true});
    }
    hello.tls = t.info();
    return hello;
}

/// Bytes to lines. False: one was too long to be IRC.
bool split(std::string& pending, std::string_view bytes, std::vector<std::string>& out) {
    while (!bytes.empty()) {
        const auto end = bytes.find('\n');
        pending += bytes.substr(0, end);
        if (pending.size() > longest_line) return false;
        if (end == bytes.npos) return true;
        bytes.remove_prefix(end + 1);
        while (pending.ends_with('\r')) pending.pop_back();
        if (!pending.empty()) out.push_back(std::exchange(pending, {}));
    }
    return true;
}

}  // namespace

void run_link(const LinkOptions& o, const Outbox& outbox, std::stop_token stop, const Emit& emit) {
    sys::no_sigpipe();

    Outbox::State& box = *outbox.state_;
    const std::shared_ptr<Backlog> unread{outbox.state_, &box.unread};
    const auto closing = [&box] {
        const std::lock_guard lock{box.mutex};
        return box.closing;
    };
    const std::stop_callback wake_on_stop{stop, [&box] { box.waker.wake(); }};
    const Watch watch{box.waker, stop, closing};
    const auto closed = [&](std::string why) { emit(Closed{std::move(why)}); };

    std::optional<Transport> transport;
    Identified ours;
    std::string pending;
    std::vector<std::string> lines;
    const auto tell = [&] {
        if (lines.empty()) return;
        Unread these{unread, lines.size()};
        emit(Lines{std::exchange(lines, {}), std::move(these)});
    };
    try {
        const bool proxied = o.proxy.kind != Proxy::Kind::none;
        const std::string& host = proxied ? o.proxy.host : o.host;
        const Time until = Clock::now() + o.timeout;
        emit(LookingUp{host});
        auto to = look_up_on_a_thread(watch, host, proxied ? o.proxy.port : o.port, until);
        if (!to) return closed(host + ": " + to.error());
        take_turns(*to);
        std::vector<Address> from;
        if (!o.bind_host.empty()) {
            auto found = look_up_on_a_thread(watch, o.bind_host, 0, until);
            if (!found) return closed(o.bind_host + ": " + found.error());
            from = std::move(*found);
        }
        for (Time limit = until;; limit = Clock::now() + o.timeout) {
            auto reached = race(watch, emit, *to, from, limit);
            if (!reached) return closed(reached.error());
            transport.emplace(std::move(reached->fd));
            if (!proxied) ours = Identified{transport->fd(), o.ident};
            // some accept and then say nothing: don't spend all the time on one
            auto hello = shake_hands(watch, *transport, o, Clock::now() + (to->empty() ? o.timeout : o.timeout / 3));
            if (!hello) {
                if (hello.error().elsewhere && !to->empty()) continue;
                return closed(hello.error().why);
            }
            emit(Opened{std::move(reached->address), std::move(hello->tls)});
            (void)split(pending, hello->early, lines);
            break;
        }
        tell();
    } catch (const Cancelled&) {
        return closed("");
    } catch (const std::exception& e) {   // no thread, no pipe
        return closed(e.what());
    }

    std::vector<char> buffer(16 * 1024);
    std::string outgoing;
    std::size_t sent = 0;             // of `outgoing`
    std::vector<std::string> going;   // the lines in it
    bool said_goodbye = false;
    std::optional<Time> give_up;
    for (;;) {
        if (stop.stop_requested()) return closed("");
        const bool leaving = closing();
        if (leaving && !give_up) give_up = Clock::now() + goodbye;
        if (give_up && Clock::now() >= *give_up) return closed("");

        if (sent == outgoing.size()) {
            outgoing.clear();
            sent = 0;
            const std::lock_guard lock{box.mutex};
            while (outgoing.size() < buffer.size()) {
                auto line = box.queue.pop(Clock::now());
                if (!line) {
                    if (!leaving) break;
                    if (!box.last.empty()) {
                        (outgoing += box.last) += "\r\n";
                        going.push_back(std::exchange(box.last, {}));
                    }
                    box.queue.clear();
                    break;
                }
                (outgoing += *line) += "\r\n";
                going.push_back(std::move(*line));
            }
        }
        bool more = false;                // no waiting: there's more to do
        const bool reading = leaving || !unread->full();   // leaving, it has to see the other end hang up
        short events = reading ? POLLIN : 0;
        while (sent < outgoing.size()) {
            const Io io = transport->write(std::string_view{outgoing}.substr(sent));
            if (io.state == Io::State::ok) {
                sent += io.count;
                continue;
            }
            if (io.state == Io::State::wants_write) events |= POLLOUT;
            break;   // when it's gone, reading says why, after the last lines
        }
        if (!going.empty() && sent == outgoing.size()) emit(Sent{std::exchange(going, {})});
        if (leaving && !said_goodbye && sent == outgoing.size()) {
            const std::lock_guard lock{box.mutex};
            said_goodbye = box.queue.empty() && box.last.empty();
            if (said_goodbye) transport->finish_writing();
            else more = true;
        }

        // hanging up with lines unread would take back what we just sent
        std::optional<std::string> over;
        for (std::size_t total = 0; reading && !over;) {
            if (total >= read_at_once) {
                more = true;
                break;
            }
            const Io io = transport->read(buffer);
            if (io.state == Io::State::ok) {
                total += io.count;
                if (!split(pending, {buffer.data(), io.count}, lines)) over = "the server sent a line that is too long";
            } else if (io.state == Io::State::closed) over = "the server closed the connection";
            else if (io.state == Io::State::failed) over = io.error;
            else {
                if (io.state == Io::State::wants_write) events |= POLLOUT;
                break;
            }
        }
        tell();
        if (over) return closed(leaving ? "" : *over);
        if (more) continue;

        std::optional<Time> until = give_up;
        if (sent == outgoing.size()) {
            const std::lock_guard lock{box.mutex};
            if (const auto ready = box.queue.ready_at()) until = until ? std::min(*until, *ready) : *ready;
        }
        // with nothing to wait for on it, a socket that's hung up would still end every wait
        std::vector<pollfd> fds;
        if (events) fds.push_back(sys::wants(transport->fd(), events));
        (void)watch.wait(fds, until);
    }
}

}  // namespace nx::net
