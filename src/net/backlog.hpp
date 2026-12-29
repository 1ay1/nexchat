// SPDX-License-Identifier: MIT
#pragma once
// nx::net — what a thread has said and the program hasn't dealt with yet. A
// server can talk faster than we take it in: without an end to it, that would
// be all our memory, and a window that stands still until it's through.
//
//   if (backlog->full()) wait for the waker, and read nothing until then
//   emit(Lines{lines, Unread{backlog, lines.size()}});   // dealt with when it's gone

#include <atomic>
#include <cstddef>
#include <memory>

#include "socket.hpp"

namespace nx::net {

class Backlog {
public:
    /// `waker` gets the thread out of poll() once there's room again.
    explicit Backlog(Waker& waker) : waker_(waker) {}
    [[nodiscard]] bool full() const noexcept;

private:
    friend class Unread;
    void took(std::size_t n) noexcept;

    Waker&                   waker_;
    std::atomic<std::size_t> lines_ = 0;
};

/// Goes with the lines. The last copy to go says they're dealt with.
class Unread {
public:
    Unread() = default;
    Unread(std::shared_ptr<Backlog> of, std::size_t lines);

private:
    std::shared_ptr<void> until_gone_;
};

}  // namespace nx::net
