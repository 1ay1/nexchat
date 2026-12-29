// SPDX-License-Identifier: MIT
#include "backlog.hpp"

#include <utility>

namespace nx::net {

// What the program takes in at once: some 30 ms' work. With less it would draw
// more often than it reads.
constexpr std::size_t most = 4000;

bool Backlog::full() const noexcept { return lines_ >= most; }

void Backlog::took(std::size_t n) noexcept {
    if (const auto before = lines_.fetch_sub(n); before >= most && before - n < most) waker_.wake();
}

Unread::Unread(std::shared_ptr<Backlog> of, std::size_t lines) {
    of->lines_ += lines;
    auto* const it = of.get();
    until_gone_ = {it, [of = std::move(of), lines](void*) { of->took(lines); }};
}

}  // namespace nx::net
