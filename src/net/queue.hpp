// SPDX-License-Identifier: MIT
#pragma once
// nx::net — lines waiting to be sent.
//
// A server takes a few lines at once, then one every second or two, and drops
// whoever sends faster. So lines wait here, and what matters to the person
// typing goes first. Time comes in as an argument: no clock in here.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <utility>

namespace nx::net {

using Time = std::chrono::steady_clock::time_point;

/// What goes before what. PONG doesn't wait for the pace either.
enum class Lane : std::uint8_t {
    urgent,     ///< PONG: late is disconnected
    command,    ///< typed commands
    talk,       ///< typed messages
    chore,      ///< done for you: joining your channels
    show,       ///< asked to show you something: missed messages, read markers
    books,      ///< asked for our own records: who is in a channel, its modes
};

struct Pace {
    std::chrono::milliseconds each{0};   ///< a line every so often; 0: no limit
    int burst = 5;                       ///< and this many at once first
};

class SendQueue {
public:
    /// `focused`: about the tab in front, so before others in its lane.
    void push(Lane lane, std::string line, bool focused = false) {
        lanes_[index(lane) * 2 + (focused ? 0 : 1)].push_back(std::move(line));
        ++size_;
    }
    void pace(Pace p) noexcept { pace_ = p; }

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
    void clear() {
        for (auto& lane : lanes_) lane.clear();
        size_ = 0;
    }

    /// The next line, if one may go now.
    [[nodiscard]] std::optional<std::string> pop(Time now) {
        for (std::size_t i = 0; i < lanes_.size(); ++i) {
            if (lanes_[i].empty()) continue;
            if (i >= index(Lane::command) * 2 && now < next()) return std::nullopt;
            std::string line = std::move(lanes_[i].front());
            lanes_[i].pop_front();
            --size_;
            // as servers count: each line puts a clock ahead of the time
            clock_ = std::max(clock_, now) + pace_.each;
            return line;
        }
        return std::nullopt;
    }
    /// When pop() is worth calling again; nothing while it's empty.
    [[nodiscard]] std::optional<Time> ready_at() const {
        if (empty()) return std::nullopt;
        return next();
    }

private:
    [[nodiscard]] static constexpr std::size_t index(Lane l) noexcept { return static_cast<std::size_t>(l); }
    [[nodiscard]] Time next() const noexcept { return clock_ - pace_.each * (pace_.burst - 1); }

    std::array<std::deque<std::string>, 12> lanes_;
    std::size_t size_ = 0;
    Pace pace_;
    Time clock_{};
};

}  // namespace nx::net
