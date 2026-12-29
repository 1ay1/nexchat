// SPDX-License-Identifier: MIT
#include "wire.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <expected>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <utility>

#include "../net/transport.hpp"
#include "file.hpp"
#include "request.hpp"

namespace nx::dcc {

namespace sys = net::sys;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;

// ── how fast ────────────────────────────────────────────────────────────

struct Throttle::State {
    std::mutex    mutex;
    std::uint64_t a_second = 0;
    double        left = 0;
    Time          filled{};
};

Throttle::Throttle(std::uint64_t a_second) : state_(std::make_shared<State>()) { state_->a_second = a_second; }

void Throttle::limit(std::uint64_t a_second) const {
    const std::lock_guard lock{state_->mutex};
    state_->a_second = a_second;
}
std::size_t Throttle::take(std::size_t want, Time now) const {
    const std::lock_guard lock{state_->mutex};
    auto& s = *state_;
    if (!s.a_second) return want;
    const auto rate = static_cast<double>(s.a_second);
    if (now > s.filled) {
        // a quarter of a second's worth at most: no bursts after a pause
        s.left = std::min(s.left + rate * std::chrono::duration<double>(now - s.filled).count(), std::max(1.0, rate / 4));
        s.filled = now;
    }
    const auto n = std::min(want, static_cast<std::size_t>(std::max(0.0, s.left)));
    s.left -= static_cast<double>(n);
    return n;
}
void Throttle::give_back(std::size_t unused) const {
    const std::lock_guard lock{state_->mutex};
    if (state_->a_second) state_->left += static_cast<double>(unused);
}

// ── what the program says to it ─────────────────────────────────────────

struct Control::State {
    std::mutex  mutex;
    net::Waker  waker;
    net::Backlog unread{waker};
    std::optional<std::pair<std::string, std::uint16_t>> to;
    std::optional<std::uint64_t> at;
    bool        begun = false;
    bool        late = false;                  // they went on from the middle, and we had begun from the start
    std::vector<std::string> lines;
};

Control::Control() : state_(std::make_shared<State>()) {}

void Control::go(std::string host, std::uint16_t port) const {
    {
        const std::lock_guard lock{state_->mutex};
        state_->to.emplace(std::move(host), port);
    }
    state_->waker.wake();
}
bool Control::start_at(std::uint64_t at) const {
    bool in_time;
    {
        const std::lock_guard lock{state_->mutex};
        in_time = !state_->begun;
        if (in_time) state_->at = at;
        else if (at > 0) state_->late = true;
    }
    state_->waker.wake();
    return in_time;
}
void Control::say(std::string line) const {
    {
        const std::lock_guard lock{state_->mutex};
        state_->lines.push_back(std::move(line));
    }
    state_->waker.wake();
}

std::string numbered(std::string_view name, int n) {
    auto dot = name.rfind('.');
    if (dot == name.npos || dot == 0) dot = name.size();
    return std::string{name.substr(0, dot)} + " (" + std::to_string(n) + ")" + std::string{name.substr(dot)};
}

// ── the work ────────────────────────────────────────────────────────────

namespace {

namespace fs = std::filesystem;
using Why = Failed::Why;
template <class T = void> using Result = std::expected<T, Failed>;

constexpr std::chrono::seconds connect_time = 30s;
constexpr auto agree_time = 30s;              // to a RESUME; then it's from the start
constexpr auto progress_every = 250ms;
constexpr auto throttled = 50ms;              // before asking the throttle again
constexpr std::size_t buffer_size = 64 * 1024;
constexpr std::size_t longest_line = 16 * 1024;

struct Cancelled {};

std::unexpected<Failed> failed(std::string text, Why why = Why::error) { return std::unexpected(Failed{why, std::move(text)}); }
std::unexpected<Failed> failed_file(const FileError& e) { return failed(e.text, Why::file); }

sockaddr* plain(sockaddr_storage& s) { return reinterpret_cast<sockaddr*>(&s); }
net::Fd   new_socket(int family, int type) { return net::Fd{static_cast<int>(::socket(family, type, 0))}; }

std::string text_of(net::Address a) { return read_address(a.text()).value_or(a.text()); }   // 192.0.2.1, not ::ffff:192.0.2.1

/// Our address on the way to `server`. A UDP socket's connect() only looks
/// the way up: nothing is sent.
std::string address_toward(const std::string& server) {
    const auto to = net::look_up(server.empty() ? "192.0.2.1" : server, 9);
    if (!to) return {};
    const auto fd = new_socket(to->front().family(), SOCK_DGRAM);
    if (!fd) return {};
    sys::prepare(fd.get());
    if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&to->front().storage), to->front().length) != 0) return {};
    net::Address own;
    own.length = sizeof own.storage;
    if (::getsockname(fd.get(), plain(own.storage), &own.length) != 0) return {};
    return text_of(own);
}

/// One port for both kinds of address, where the system has both.
Result<net::Fd> open_port(std::uint16_t first, std::uint16_t last, std::uint16_t& port) {
    if (last < first) last = first;
    int error = 0;
    for (const int family : {AF_INET6, AF_INET})
        for (unsigned p = first; p <= last; ++p) {
            auto fd = new_socket(family, SOCK_STREAM);
            if (!fd) {
                error = sys::last_error();
                break;
            }
            sys::prepare(fd.get());
#ifndef _WIN32   // where it means that others may take it from us
            sys::set_option(fd.get(), SOL_SOCKET, SO_REUSEADDR, 1);
#endif
            net::Address any;
            if (family == AF_INET6) {
                sys::set_option(fd.get(), IPPROTO_IPV6, IPV6_V6ONLY, 0);
                auto& a = reinterpret_cast<sockaddr_in6&>(any.storage);
                a.sin6_family = AF_INET6, a.sin6_port = htons(static_cast<std::uint16_t>(p)), any.length = sizeof a;
            } else {
                auto& a = reinterpret_cast<sockaddr_in&>(any.storage);
                a.sin_family = AF_INET, a.sin_port = htons(static_cast<std::uint16_t>(p)), any.length = sizeof a;
            }
            if (::bind(fd.get(), plain(any.storage), any.length) != 0 || ::listen(fd.get(), 1) != 0) {
                error = sys::last_error();
                continue;
            }
            any.length = sizeof any.storage;
            if (::getsockname(fd.get(), plain(any.storage), &any.length) != 0) return failed(net::system_error(sys::last_error()));
            port = ntohs(family == AF_INET6 ? reinterpret_cast<sockaddr_in6&>(any.storage).sin6_port
                                            : reinterpret_cast<sockaddr_in&>(any.storage).sin_port);
            return fd;
        }
    return failed("no port to listen on: " + net::system_error(error));
}

}  // namespace

class Wire {
public:
    Wire(const WireOptions& o, const Control& control, std::stop_token stop, const std::function<void(WireEvent)>& emit)
        : o_(o), control_(control.state_), box_(*control_), stop_(std::move(stop)), emit_(emit), limit_(o.timeout > 0s ? Clock::now() + o.timeout : Time::max()) {}

    void run() {
        auto r = work();
        if (part_ && !r) forget_empty();
        if (r) emit_(std::move(*r));
        else emit_(std::move(r.error()));
    }

private:
    using Job = WireOptions::Job;
    using Reach = WireOptions::Reach;

    Result<Finished> work() {
        if (o_.job == Job::send)
            if (auto r = open_ours(); !r) return std::unexpected(r.error());
        if (o_.job == Job::receive)
            if (auto r = open_part(); !r) return std::unexpected(r.error());
        if (auto r = reach(); !r) return std::unexpected(r.error());
        {
            const std::lock_guard lock{box_.mutex};
            box_.begun = true;
            at_ = std::min(box_.at.value_or(0), size_);
        }
        begun_ = moved_ = told_ = Clock::now();
        start_ = told_at_ = at_;
        switch (o_.job) {
            case Job::send:    return send();
            case Job::receive: return receive();
            case Job::chat:    return chat();
        }
        std::unreachable();
    }

    // ── waiting ─────────────────────────────────────────────────────────

    /// Until `fd` is ready, the program calls, or it's `until`: false then.
    /// -1 is no socket: only the other two.
    bool wait(int fd, int events, Time until) const {
        if (stop_.stop_requested()) throw Cancelled{};
        std::array fds{sys::wants(box_.waker.fd(), POLLIN), sys::wants(fd, events)};
        int ms = -1;
        if (until != Time::max()) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now());
            ms = static_cast<int>(std::clamp<long long>(left.count(), 0, 1'000'000));
        }
        (void)sys::poll(fds.data(), fd < 0 ? 1 : 2, ms);
        if (fds[0].revents) box_.waker.drain();
        if (stop_.stop_requested()) throw Cancelled{};
        return Clock::now() < until;
    }
    static short wanted(net::Io::State s) { return s == net::Io::State::wants_write ? POLLOUT : POLLIN; }
    Time stalls_at() const { return o_.stall > 0s ? moved_ + o_.stall : Time::max(); }

    // ── from nothing to a connection ────────────────────────────────────

    Result<> reach() {
        if (o_.reach == Reach::connect) return connect(o_.host, o_.port);
        if (o_.reach == Reach::answer) return be_answered();
        const auto own = own_address();
        if (o_.reach == Reach::either && (own.empty() || (is_private(own) && !is_private(o_.server)))) return be_answered();
        if (own.empty()) return failed("your address isn't known: set dcc_ip");
        std::uint16_t port = 0;
        const auto listener = open_port(o_.port_first, o_.port_last, port);
        if (!listener) return std::unexpected(listener.error());
        emit_(Ready{own, port, size_});
        for (;;) {
            if (!wait(listener->get(), POLLIN, limit_)) return failed("nobody came", Why::timeout);
            net::Address from;
            from.length = sizeof from.storage;
            net::Fd fd{static_cast<int>(::accept(listener->get(), plain(from.storage), &from.length))};
            if (!fd) continue;
            sys::prepare(fd.get());
            talk_.emplace(std::move(fd));
            emit_(Connected{text_of(from)});
            return {};
        }
    }

    Result<> be_answered() {
        emit_(Ready{{}, 0, size_});
        for (;;) {
            std::optional<std::pair<std::string, std::uint16_t>> to;
            {
                const std::lock_guard lock{box_.mutex};
                to = box_.to;
            }
            if (to) return connect(to->first, to->second);
            if (!wait(-1, 0, limit_)) return failed("nobody came", Why::timeout);
        }
    }

    /// What to tell them. A name may take the resolver long, and it can't be
    /// interrupted: it gets a thread we can walk away from.
    std::string own_address() const {
        struct Shared {
            std::mutex mutex;
            net::Waker done;
            std::optional<std::string> found;
        };
        const auto shared = std::make_shared<Shared>();
        std::thread([shared, name = o_.own_host, server = o_.server] {
            std::string found;
            if (!name.empty())
                if (const auto all = net::look_up(name, 0)) {
                    // IPv4 first: more programs understand it
                    const auto v4 = std::ranges::find(*all, AF_INET, &net::Address::family);
                    found = text_of(v4 == all->end() ? all->front() : *v4);
                }
            if (found.empty() || !can_connect(found)) found = address_toward(server);
            {
                const std::lock_guard lock{shared->mutex};
                shared->found = std::move(found);
            }
            shared->done.wake();
        }).detach();
        for (const auto until = Clock::now() + connect_time;;) {
            const bool time_left = wait(shared->done.fd(), POLLIN, until);
            const std::lock_guard lock{shared->mutex};
            if (shared->found) return *shared->found;
            if (!time_left) return {};
        }
    }

    Result<> connect(const std::string& host, std::uint16_t port) {
        // not what's left of limit_: that may have gone on waiting for their answer
        const Time until = Clock::now() + (o_.timeout > 0s ? std::min(o_.timeout, connect_time) : connect_time);
        const bool proxied = o_.proxy.kind != net::Proxy::Kind::none;
        const auto to = net::look_up(proxied ? o_.proxy.host : host, proxied ? o_.proxy.port : port);
        if (!to) return failed(to.error());
        std::string why;
        for (const auto& address : *to) {
            auto fd = net::start_connect(address, nullptr);
            if (!fd) {
                why = fd.error();
                continue;
            }
            for (auto p = sys::wants(fd->get(), POLLOUT); sys::poll(&p, 1, 0) == 0;)
                if (!wait(fd->get(), POLLOUT, until)) return failed("no answer", Why::timeout);
            if (const int error = net::connect_error(fd->get())) {
                why = net::system_error(error);
                continue;
            }
            talk_.emplace(std::move(*fd));
            if (proxied)
                if (auto r = ask_proxy(host, port, until); !r) return r;
            emit_(Connected{host});
            return {};
        }
        return failed(why);
    }

    Result<> ask_proxy(const std::string& host, std::uint16_t port, Time until) {
        net::ProxyHandshake shake{o_.proxy, host, port};
        auto say = shake.start();
        for (std::array<char, 4096> buffer;;) {
            if (!say) return failed("proxy: " + say.error());
            for (std::string_view rest = *say; !rest.empty();) {
                const auto io = talk_->write(rest);
                if (io.state == net::Io::State::ok) rest.remove_prefix(io.count);
                else if (io.state == net::Io::State::failed || io.state == net::Io::State::closed) return failed("proxy: it hung up");
                else if (!wait(talk_->fd(), POLLOUT, until)) return failed("proxy: no answer", Why::timeout);
            }
            if (shake.done()) {
                early_ = shake.rest();
                return {};
            }
            const auto io = talk_->read(buffer);
            if (io.state == net::Io::State::ok) say = shake.feed({buffer.data(), io.count});
            else if (io.state == net::Io::State::failed || io.state == net::Io::State::closed) return failed("proxy: it hung up");
            else if (!wait(talk_->fd(), POLLIN, until)) return failed("proxy: no answer", Why::timeout);
            else say = std::string{};
        }
    }

    // ── files ───────────────────────────────────────────────────────────

    Result<> open_ours() {
        auto file = File::open(to_path(o_.path));
        if (!file) return failed_file(file.error());
        const auto size = file->size();
        if (!size) return failed_file(size.error());
        file_ = std::move(*file);
        size_ = *size;
        return {};
    }

    /// It's name.size.part until it's whole: another file of that name has
    /// another size, and doesn't end up in this one.
    Result<> open_part() {
        size_ = o_.size;
        std::error_code ec;
        const auto folder = to_path(o_.path);
        fs::create_directories(folder, ec);
        for (int n = 1; n < 100; ++n) {
            part_path_ = folder / to_path(o_.name + "." + std::to_string(size_) + (n > 1 ? "." + std::to_string(n) : "") + ".part");
            auto part = File::open_part(part_path_);
            // busy: it's being received right now
            if (!part && (part.error().kind == FileError::Kind::busy || part.error().kind == FileError::Kind::not_a_file)) continue;
            if (!part) return failed_file(part.error());
            const auto size = part->size();
            if (!size) return failed_file(size.error());
            part_ = std::move(*part);
            const auto here = *size;
            if (!o_.resume || here == 0 || here >= size_) return {};
            emit_(Partial{here});
            asked_ = here;
            for (const auto until = std::min<Time>(Clock::now() + agree_time, limit_);;) {
                const bool time_left = wait(-1, 0, until);
                const std::lock_guard lock{box_.mutex};
                if (box_.at) box_.at = std::min(*box_.at, here);
                if (box_.at || !time_left) return {};
            }
        }
        return failed("too many files of that name", Why::file);
    }
    void forget_empty() const {
        if (part_.size() == 0) remove_file(part_path_);
    }

    /// The part gets its own name, and never another file's.
    Result<std::string> keep() {
        const auto folder = to_path(o_.done_folder.empty() ? o_.path : o_.done_folder);
        std::error_code ec;
        fs::create_directories(folder, ec);
        for (int n = 1; n < 10'000; ++n) {
            const auto to = folder / to_path(n > 1 ? numbered(o_.name, n) : o_.name);
            const auto moved = take_name(part_path_, to);
            if (moved && *moved) {
                part_.permissions(o_.permissions);
                return utf8(to);
            }
            const auto copy = moved ? File::create(to) : std::unexpected(moved.error());   // on another disk
            if (!copy && copy.error().kind == FileError::Kind::exists) continue;
            if (!copy) return failed_file(copy.error());
            Result<> copied;
            try {
                copied = copy_part(*copy);
            } catch (const Cancelled&) {   // not half a file by its real name
                remove_file(to);
                throw;
            }
            if (!copied) {
                remove_file(to);
                return std::unexpected(copied.error());
            }
            copy->permissions(o_.permissions);
            remove_file(part_path_);
            return utf8(to);
        }
        return failed("too many files of that name", Why::file);
    }
    Result<> copy_part(const File& to) const {
        std::vector<char> buffer(buffer_size);
        for (std::uint64_t at = 0;;) {
            if (stop_.stop_requested()) throw Cancelled{};
            const auto n = part_.read_at(buffer, at);
            if (!n) return failed_file(n.error());
            if (*n == 0) return {};
            if (auto r = to.write_at({buffer.data(), *n}, at); !r) return failed_file(r.error());
            at += *n;
        }
    }

    // ── bytes ───────────────────────────────────────────────────────────

    net::Io read(std::span<char> into) {
        if (early_.empty()) return talk_->read(into);
        const auto n = std::min(into.size(), early_.size());
        std::memcpy(into.data(), early_.data(), n);
        early_.erase(0, n);
        return {net::Io::State::ok, n, {}};
    }
    std::size_t allowed(std::size_t want) const {
        const auto now = Clock::now();
        const auto ours = o_.own_limit.take(want, now);
        const auto all = o_.all_limit.take(ours, now);
        o_.own_limit.give_back(ours - all);
        return all;
    }
    void unused(std::size_t n) const {
        o_.own_limit.give_back(n);
        o_.all_limit.give_back(n);
    }

    void progress(std::uint64_t at) {
        const auto now = Clock::now();
        const auto since = std::chrono::duration<double>(now - told_).count();
        if (now - told_ < progress_every) return;
        const double cps = static_cast<double>(at - told_at_) / since;
        cps_ = cps_ < 0 ? cps : cps_ * 0.8 + cps * 0.2;
        told_ = now;
        told_at_ = at;
        emit_(Progress{at, static_cast<std::uint64_t>(cps_)});
    }
    Finished finished(std::string path) const {
        const auto seconds = std::max(0.001, std::chrono::duration<double>(Clock::now() - begun_).count());
        return {std::move(path), static_cast<std::uint64_t>(static_cast<double>(size_ - start_) / seconds)};
    }

    Result<Finished> send() {
        std::vector<char> block(o_.fast ? buffer_size : std::clamp<std::size_t>(o_.block, 1, buffer_size));
        std::size_t have = 0, gone = 0;            // of the block
        std::uint64_t acked = at_;                 // at_: read from the file
        bool heard = false;                        // some never acknowledge
        bool rest_acked = false;                   // or count from where they went on: that's all of it, then
        std::array<char, 4> word{};
        std::size_t word_has = 0;
        while (acked != size_) {
            if (stop_.stop_requested()) throw Cancelled{};
            bool busy = false, held = false;
            short events = POLLIN;
            if (gone == have && at_ < size_ && (o_.fast || acked == at_)) {
                gone = have = 0;
                const auto want = allowed(static_cast<std::size_t>(std::min<std::uint64_t>(block.size(), size_ - at_)));
                held = want == 0;
                if (want) {
                    const auto n = file_.read_at({block.data(), want}, at_);
                    if (!n) return failed_file(n.error());
                    if (*n == 0) return failed("the file got shorter", Why::file);
                    unused(want - *n);
                    have = *n;
                    at_ += have;
                }
            }
            if (gone < have) {
                const auto io = talk_->write({block.data() + gone, have - gone});
                if (io.state == net::Io::State::ok) gone += io.count, moved_ = Clock::now(), busy = true;
                else if (io.state == net::Io::State::wants_write) events |= POLLOUT;
                else return failed(io.error.empty() ? "they closed the connection" : io.error);
            }
            const auto sent = at_ - (have - gone);
            const auto io = read(std::span{word}.subspan(word_has));
            if (io.state == net::Io::State::ok) {
                busy = true;
                if ((word_has += io.count) == word.size()) {
                    word_has = 0;
                    std::uint32_t ack;
                    std::memcpy(&ack, word.data(), sizeof ack);
                    ack = ntohl(ack);
                    rest_acked = ack == static_cast<std::uint32_t>(size_ - start_);
                    auto at = unwrap_ack(acked, ack);
                    // some count from where they went on, not from the start
                    if (at > sent || (!o_.fast && ack == static_cast<std::uint32_t>(sent - start_))) at = start_ + unwrap_ack(acked - start_, ack);
                    if (at <= sent) {
                        if (at > acked) moved_ = Clock::now();
                        acked = at, heard = true;
                    }
                }
            } else if (io.state == net::Io::State::closed) {
                if (sent == size_ && (!heard || rest_acked)) break;
                return failed("they closed the connection");
            } else if (io.state == net::Io::State::failed) {
                return failed(io.error);
            }
            progress(heard ? acked : sent);
            if (busy) continue;
            const auto now = Clock::now();
            if (now >= stalls_at()) {
                if (sent == size_ && rest_acked) break;
                return failed("nothing moved", Why::stalled);
            }
            (void)wait(talk_->fd(), events, std::min(stalls_at(), now + (held ? throttled : progress_every)));
        }
        return finished(o_.path);
    }

    /// Its end, written where its beginning belongs: worse than nothing.
    Result<Finished> misplaced() const {
        (void)part_.truncate(0);
        return failed("they went on from the middle too late: get it again");
    }
    [[nodiscard]] bool late() const {
        const std::lock_guard lock{box_.mutex};
        return box_.late;
    }

    Result<Finished> receive() {
        // from the start, or where they agreed to go on
        if (auto r = part_.truncate(at_); !r) return failed_file(r.error());
        std::vector<char> buffer(buffer_size);
        std::string ack;
        bool owed = size_ == at_;                  // an acknowledgement
        for (;;) {
            if (stop_.stop_requested()) throw Cancelled{};
            if (late()) return misplaced();
            bool busy = false, held = false;
            short events = 0;
            if (at_ < size_) {
                const auto want = allowed(static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), size_ - at_)));
                held = want == 0;
                if (want) {
                    const auto io = read({buffer.data(), want});
                    unused(want - (io.state == net::Io::State::ok ? io.count : 0));
                    if (io.state == net::Io::State::ok) {
                        if (auto r = part_.write_at({buffer.data(), io.count}, at_); !r) return failed_file(r.error());
                        at_ += io.count;
                        moved_ = Clock::now();
                        busy = owed = true;
                    } else if (io.state == net::Io::State::closed) {
                        // just what we lacked, and they never said so
                        if (asked_ && start_ == 0 && at_ == size_ - asked_) return misplaced();
                        return failed("they closed the connection");
                    } else if (io.state == net::Io::State::failed) {
                        return failed(io.error);
                    }
                    events |= POLLIN;
                }
            }
            if (ack.empty() && std::exchange(owed, false)) {
                const auto word = htonl(static_cast<std::uint32_t>(at_));
                ack.assign(reinterpret_cast<const char*>(&word), sizeof word);
            }
            if (!ack.empty()) {
                const auto io = talk_->write(ack);
                if (io.state == net::Io::State::ok) ack.erase(0, io.count), busy = true;
                else if (io.state == net::Io::State::wants_write) events |= POLLOUT;
                else ack.clear();                  // they're gone: reading says so, if it matters
            }
            if (at_ == size_ && ack.empty() && !owed) break;
            progress(at_);
            if (busy) continue;
            const auto now = Clock::now();
            if (now >= stalls_at()) return failed("nothing moved", Why::stalled);
            (void)wait(talk_->fd(), events, std::min(stalls_at(), now + (held ? throttled : progress_every)));
        }
        talk_->finish_writing();
        const auto done = finished({});
        auto path = keep();
        if (!path) return std::unexpected(path.error());
        return Finished{std::move(*path), done.cps};
    }

    Result<Finished> chat() {
        std::vector<char> buffer(buffer_size);
        std::string in, out;
        for (;;) {
            if (stop_.stop_requested()) throw Cancelled{};
            {
                const std::lock_guard lock{box_.mutex};
                for (const auto& line : std::exchange(box_.lines, {})) (out += line) += "\r\n";
            }
            const bool reading = !box_.unread.full();
            short events = reading ? POLLIN : 0;
            while (!out.empty()) {
                const auto io = talk_->write(out);
                if (io.state == net::Io::State::ok) {
                    out.erase(0, io.count);
                    continue;
                }
                if (io.state == net::Io::State::wants_write) events |= POLLOUT;
                break;                             // when it's gone, reading says why
            }
            const auto io = reading ? read(buffer) : net::Io{net::Io::State::wants_read, 0, {}};
            if (io.state == net::Io::State::closed) return finished({});
            if (io.state == net::Io::State::failed) return failed(io.error);
            if (io.state != net::Io::State::ok) {
                (void)wait(events ? talk_->fd() : -1, events, Time::max());
                continue;
            }
            in.append(buffer.data(), io.count);
            Heard heard;
            for (std::size_t end; (end = in.find('\n')) != in.npos; in.erase(0, end + 1)) {
                auto line = in.substr(0, end);
                std::erase_if(line, [](char c) { return c == '\r' || c == '\0'; });
                if (!line.empty() && line.size() <= longest_line) heard.lines.push_back(std::move(line));
            }
            if (in.size() > longest_line) return failed("they sent a line that is too long");
            if (!heard.lines.empty()) {
                heard.unread = {std::shared_ptr<net::Backlog>{control_, &box_.unread}, heard.lines.size()};
                emit_(std::move(heard));
            }
        }
    }

    const WireOptions& o_;
    const std::shared_ptr<Control::State> control_;
    Control::State&    box_;
    std::stop_token    stop_;
    const std::function<void(WireEvent)>& emit_;
    const Time         limit_;                     ///< for the other side to come

    std::optional<net::Transport> talk_;
    std::string   early_;                          ///< read already, by the proxy's handshake
    File          file_, part_;
    fs::path      part_path_;
    std::uint64_t size_ = 0, at_ = 0, start_ = 0;
    std::uint64_t asked_ = 0;                      ///< where we asked them to go on from
    Time          begun_, moved_, told_;
    std::uint64_t told_at_ = 0;
    double        cps_ = -1;

    friend void run_wire(const WireOptions&, const Control&, std::stop_token, const std::function<void(WireEvent)>&);
    static void start(const WireOptions& o, const Control& c, std::stop_token stop, const std::function<void(WireEvent)>& emit) {
        auto& box = *c.state_;
        const std::stop_callback wake{stop, [&box] { box.waker.wake(); }};
        Wire wire{o, c, stop, emit};
        try {
            wire.run();
        } catch (const Cancelled&) {
            if (wire.part_) wire.forget_empty();
        } catch (const std::exception& e) {        // no thread, no pipe, no memory
            emit(Failed{Why::error, e.what()});
        }
    }
};

void run_wire(const WireOptions& options, const Control& control, std::stop_token stop, const std::function<void(WireEvent)>& emit) {
    sys::no_sigpipe();
    Wire::start(options, control, std::move(stop), emit);
}

}  // namespace nx::dcc
