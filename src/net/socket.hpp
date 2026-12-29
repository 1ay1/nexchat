// SPDX-License-Identifier: MIT
#pragma once
// nx::net — the system's sockets, as little of them as link.cpp needs.

#include <expected>
#include <string>
#include <utility>
#include <vector>

#include "system.hpp"

namespace nx::net {

template <class T = void> using Result = std::expected<T, std::string>;

[[nodiscard]] std::string system_error(int code);

/// A file descriptor, closed when it goes.
class Fd {
public:
    Fd() = default;
    explicit Fd(int fd) noexcept : fd_(fd) {}
    Fd(Fd&& o) noexcept : fd_(std::exchange(o.fd_, -1)) {}
    Fd& operator=(Fd&& o) noexcept {
        std::swap(fd_, o.fd_);
        return *this;
    }
    ~Fd();

    [[nodiscard]] int get() const noexcept { return fd_; }
    explicit operator bool() const noexcept { return fd_ >= 0; }

private:
    int fd_ = -1;
};

/// Gets a thread out of poll(), from any other.
class Waker {
public:
    Waker();
    [[nodiscard]] int fd() const noexcept { return read_.get(); }
    void wake() noexcept;
    void drain() noexcept;

private:
    Fd read_, write_;
};

struct Address {
    sockaddr_storage storage{};
    socklen_t        length = 0;

    [[nodiscard]] int family() const noexcept { return storage.ss_family; }
    [[nodiscard]] std::string text() const;   ///< "192.0.2.1", "2001:db8::1"
};

/// Look a name up. Blocks for as long as the resolver likes.
[[nodiscard]] Result<std::vector<Address>> look_up(const std::string& host, unsigned short port);

/// A non-blocking socket that has started to connect, from `bind_to` if given.
[[nodiscard]] Result<Fd> start_connect(const Address& to, const Address* bind_to);
/// Once it's writable: did it work? 0, or the error.
[[nodiscard]] int connect_error(int fd) noexcept;

}  // namespace nx::net
