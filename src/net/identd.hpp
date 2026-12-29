// SPDX-License-Identifier: MIT
#pragma once
// nx::net — an ident server (RFC 1413): some IRC servers ask the computer that
// connects whose connection it is. Only our own are told of.

#include <stop_token>
#include <string>

#include "socket.hpp"

namespace nx::net {

/// While it's there, the connection of `fd` is `user`'s.
class Identified {
public:
    Identified() = default;
    Identified(int fd, std::string user);
    ~Identified();
    Identified(Identified&& o) noexcept : number_(std::exchange(o.number_, 0)) {}
    Identified& operator=(Identified&& o) noexcept {
        std::swap(number_, o.number_);
        return *this;
    }

private:
    unsigned number_ = 0;
};
/// For a connection that isn't one of ours, from this port: for 30 seconds.
void identify(unsigned short local_port, std::string user);

/// "6193, 23" as it's asked, and the answer.
[[nodiscard]] std::string ident_answer(std::string_view question);

/// Answers until `stop`. An error if it can't listen there.
[[nodiscard]] Result<> run_identd(unsigned short port, const std::stop_token& stop);

}  // namespace nx::net
