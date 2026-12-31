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
#include <limits>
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
    int free = 0;                        ///< so many of Lane::show neither wait nor count
    static constexpr int all = std::numeric_limits<int>::max();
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
            const auto lane = static_cast<Lane>(i / 2);
            if (now < next(lane)) continue;
            std::string line = std::move(lanes_[i].front());
            lanes_[i].pop_front();
            --size_;
            // as servers count: each line puts a clock ahead of the time
            if (free(lane)) --pace_.free;
            else clock_ = std::max(clock_, now) + pace_.each;
            return line;
        }
        return std::nullopt;
    }
    /// When pop() is worth calling again; nothing while it's empty.
    [[nodiscard]] std::optional<Time> ready_at() const {
        std::optional<Time> at;
        for (std::size_t i = 0; i < lanes_.size(); ++i)
            if (!lanes_[i].empty())
                if (const auto t = next(static_cast<Lane>(i / 2)); !at || t < *at) at = t;
        return at;
    }

private:
    [[nodiscard]] static constexpr std::size_t index(Lane l) noexcept { return static_cast<std::size_t>(l); }
    [[nodiscard]] bool free(Lane l) const noexcept { return l == Lane::show && pace_.free > 0; }
    /// When one of that lane may go. What nobody typed leaves room for two
    /// lines, so that one typed meanwhile goes at once.
    [[nodiscard]] Time next(Lane l) const noexcept {
        if (l == Lane::urgent || free(l)) return Time{};
        const int kept = l >= Lane::show && pace_.burst >= 5 ? 2 : 0;
        return clock_ - pace_.each * (pace_.burst - 1 - kept);
    }

    std::array<std::deque<std::string>, 12> lanes_;
    std::size_t size_ = 0;
    Pace pace_;
    Time clock_{};
};

}  // namespace nx::net
