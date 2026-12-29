// SPDX-License-Identifier: MIT
#pragma once
// What a system without a bus tells us (macOS): it calls, on a thread of its
// choice or in the middle of our own update. What's to be done about it waits
// here, and is done as a message of the program.

#include <condition_variable>
#include <functional>
#include <mutex>
#include <stop_token>
#include <utility>
#include <vector>

#include <jaal/jaal.hpp>

namespace nx::next {

class Inbox {
public:
    using Work = std::function<void()>;

    /// From any thread.
    void put(Work work) {
        {
            const std::lock_guard lock{mutex_};
            work_.push_back(std::move(work));
            rung_ = false;
        }
        changed_.notify_one();
    }
    /// On the program's thread.
    [[nodiscard]] std::vector<Work> take() {
        const std::lock_guard lock{mutex_};
        return std::exchange(work_, {});
    }
    /// Rings when there's something to take, until it's stopped.
    void wait(std::stop_token stop, const std::function<void()>& ring) {
        // a subscription that starts again finds what the last one left
        std::unique_lock lock{mutex_};
        rung_ = false;
        while (changed_.wait(lock, stop, [&] { return !work_.empty() && !rung_; })) {
            rung_ = true;
            lock.unlock();
            ring();
            lock.lock();
        }
    }

private:
    std::mutex                  mutex_;
    std::condition_variable_any changed_;
    std::vector<Work>           work_;
    bool                        rung_ = false;
};

/// The one there is.
inline Inbox& inbox() {
    static Inbox box;
    return box;
}

/// `Event{}` as a message whenever there's something in it.
template <auto wrap, class Event, class Sub, class Msg>
[[nodiscard]] Sub inbox_stream(std::string key) {
    return Sub::stream(std::move(key), [](jaal::Sink<Msg> out, std::stop_token stop) { inbox().wait(stop, [&] { out.send(wrap(Event{})); }); });
}

}  // namespace nx::next
