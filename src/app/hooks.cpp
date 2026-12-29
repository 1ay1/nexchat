// SPDX-License-Identifier: MIT
#include "hooks.hpp"

#include <algorithm>

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

namespace nx::app {

#ifdef _WIN32

Alarm::Alarm() = default;
Alarm::~Alarm() = default;
void Alarm::wake() { changed_.notify_all(); }

// No poll() here for what isn't a socket: with descriptors to watch it rings
// twenty times a second, and the plugin looks for itself.
void Alarm::wait(std::stop_token stop, const std::function<void()>& ring) {
    std::unique_lock lock{mutex_};
    while (!stop.stop_requested()) {
        if (!set_) {
            changed_.wait(lock, stop, [&] { return set_; });
            continue;
        }
        const auto seen = version_;
        auto until = when_.value_or(Clock::time_point::max());
        if (!fds_.empty()) until = std::min(until, Clock::now() + std::chrono::milliseconds{50});
        const auto other = [&] { return version_ != seen; };
        if (until == Clock::time_point::max()) changed_.wait(lock, stop, other);
        else if (!changed_.wait_until(lock, stop, until, other) && !stop.stop_requested()) {
            set_ = false;
            lock.unlock();
            ring();
            lock.lock();
        }
    }
}

#else

Alarm::Alarm() {
    if (::pipe(pipe_) != 0) pipe_[0] = pipe_[1] = -1;
    for (const int fd : pipe_)
        if (fd >= 0) ::fcntl(fd, F_SETFD, FD_CLOEXEC), ::fcntl(fd, F_SETFL, O_NONBLOCK);
}
Alarm::~Alarm() {
    for (const int fd : pipe_)
        if (fd >= 0) ::close(fd);
}
void Alarm::wake() {
    changed_.notify_all();
    if (pipe_[1] >= 0) [[maybe_unused]] const auto n = ::write(pipe_[1], "", 1);
}

void Alarm::wait(std::stop_token stop, const std::function<void()>& ring) {
    const std::stop_callback on_stop{stop, [this] { wake(); }};
    std::unique_lock lock{mutex_};
    while (!stop.stop_requested()) {
        if (!set_) {   // it rang, and nobody has looked yet
            changed_.wait(lock, stop, [&] { return set_; });
            continue;
        }
        const auto seen = version_;
        const auto when = when_;
        std::vector<pollfd> all{{pipe_[0], POLLIN, 0}};
        for (const auto& f : fds_) all.push_back({f.fd, f.events, 0});
        lock.unlock();
        int ms = -1;
        if (when) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(*when - Clock::now()).count();
            ms = static_cast<int>(std::clamp<decltype(left)>(left, 0, 60'000));
        }
        const int ready = ::poll(all.data(), static_cast<nfds_t>(all.size()), ms);
        char junk[64];
        if (all[0].revents) while (::read(pipe_[0], junk, sizeof junk) > 0) {}
        const bool rings = (when && Clock::now() >= *when) || (ready > 0 && std::ranges::any_of(all.begin() + 1, all.end(), [](const pollfd& p) { return p.revents != 0; }));
        lock.lock();
        if (!rings || version_ != seen || stop.stop_requested()) continue;
        set_ = false;
        lock.unlock();
        ring();
        lock.lock();
    }
}

#endif

void Alarm::set(std::optional<Clock::time_point> when, std::vector<Fd> fds) {
    {
        const std::scoped_lock lock{mutex_};
        if (set_ && when == when_ && fds == fds_) return;
        when_ = when;
        fds_ = std::move(fds);
        set_ = true;
        ++version_;
    }
    wake();
}

}  // namespace nx::app
