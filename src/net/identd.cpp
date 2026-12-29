// SPDX-License-Identifier: MIT
#include "identd.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <mutex>

namespace nx::net {
namespace {

using Clock = std::chrono::steady_clock;

struct Known {
    unsigned          number;
    unsigned short    local, remote;               ///< 0: any
    std::string       user;
    Clock::time_point until = Clock::time_point::max();
};
struct Table {
    std::mutex         mutex;
    std::vector<Known> all;
    unsigned           last = 0;

    unsigned add(unsigned short local, unsigned short remote, std::string user, Clock::time_point until) {
        std::erase_if(user, [](char c) { return static_cast<unsigned char>(c) < ' ' || c == ':'; });
        const std::scoped_lock lock{mutex};
        std::erase_if(all, [](const Known& k) { return k.until < Clock::now(); });
        all.push_back({++last, local, remote, user.substr(0, 64), until});
        return last;
    }
};
Table& table() {
    static Table t;
    return t;
}

unsigned short port_of(int fd, decltype(&::getsockname) which) {
    sockaddr_storage a{};
    socklen_t length = sizeof a;
    if (which(fd, reinterpret_cast<sockaddr*>(&a), &length) != 0) return 0;
    if (a.ss_family == AF_INET) return ntohs(reinterpret_cast<const sockaddr_in&>(a).sin_port);
    if (a.ss_family == AF_INET6) return ntohs(reinterpret_cast<const sockaddr_in6&>(a).sin6_port);
    return 0;
}

Result<Fd> listen_on(unsigned short port) {
    sockaddr_in6 six{};
    six.sin6_family = AF_INET6;
    six.sin6_port = htons(port);
    sockaddr_in four{};
    four.sin_family = AF_INET;
    four.sin_port = htons(port);
    int error = 0;
    for (const int family : {AF_INET6, AF_INET}) {
        Fd fd{static_cast<int>(::socket(family, SOCK_STREAM, 0))};
        if (!fd) {
            error = sys::last_error();
            continue;
        }
        sys::prepare(fd.get());
#ifndef _WIN32   // where it means that others may take it from us
        sys::set_option(fd.get(), SOL_SOCKET, SO_REUSEADDR, 1);
#endif
        if (family == AF_INET6) sys::set_option(fd.get(), IPPROTO_IPV6, IPV6_V6ONLY, 0);   // IPv4 too
        const auto* where = family == AF_INET6 ? reinterpret_cast<const sockaddr*>(&six) : reinterpret_cast<const sockaddr*>(&four);
        if (::bind(fd.get(), where, family == AF_INET6 ? sizeof six : sizeof four) == 0 && ::listen(fd.get(), 8) == 0) return fd;
        error = sys::last_error();
    }
    return std::unexpected(system_error(error));
}

}  // namespace

Identified::Identified(int fd, std::string user) {
    if (!user.empty()) number_ = table().add(port_of(fd, &::getsockname), port_of(fd, &::getpeername), std::move(user), Clock::time_point::max());
}
Identified::~Identified() {
    if (!number_) return;
    const std::scoped_lock lock{table().mutex};
    std::erase_if(table().all, [&](const Known& k) { return k.number == number_; });
}
void identify(unsigned short local_port, std::string user) { table().add(local_port, 0, std::move(user), Clock::now() + std::chrono::seconds{30}); }

std::string ident_answer(std::string_view question) {
    unsigned short ports[2]{};
    for (auto& port : ports) {
        while (question.starts_with(' ') || question.starts_with(',')) question.remove_prefix(1);
        const auto [end, error] = std::from_chars(question.data(), question.data() + question.size(), port);
        if (error != std::errc{} || port == 0) return "0, 0 : ERROR : INVALID-PORT\r\n";
        question.remove_prefix(static_cast<std::size_t>(end - question.data()));
    }
    const auto both = std::to_string(ports[0]) + ", " + std::to_string(ports[1]) + " : ";
    const std::scoped_lock lock{table().mutex};
    const auto it = std::ranges::find_if(table().all, [&](const Known& k) {
        return k.local == ports[0] && (k.remote == 0 || k.remote == ports[1]) && k.until >= Clock::now();
    });
    return both + (it == table().all.end() ? "ERROR : NO-USER\r\n" : "USERID : UNIX : " + it->user + "\r\n");
}

Result<> run_identd(unsigned short port, const std::stop_token& stop) {
    auto listener = listen_on(port);
    if (!listener) return std::unexpected(listener.error());
    sys::no_sigpipe();
    struct Asker { Fd fd; std::string question; Clock::time_point until; };
    std::vector<Asker> askers;
    Waker waker;
    const std::stop_callback wake{stop, [&] { waker.wake(); }};
    while (!stop.stop_requested()) {
        std::vector<pollfd> fds{sys::wants(waker.fd(), POLLIN), sys::wants(listener->get(), POLLIN)};
        for (const auto& a : askers) fds.push_back(sys::wants(a.fd.get(), POLLIN));
        if (sys::poll(fds.data(), fds.size(), askers.empty() ? -1 : 1000) < 0 && !sys::would_block(sys::last_error())) return std::unexpected(system_error(sys::last_error()));
        for (std::size_t i = askers.size(); i-- > 0;) {
            auto& a = askers[i];
            char some[256];
            const auto n = fds[i + 2].revents ? ::recv(a.fd.get(), some, sizeof some, 0) : -1;
            if (n > 0) a.question.append(some, static_cast<std::size_t>(n));
            const auto end = a.question.find('\n');
            if (end != std::string::npos) {
                const auto answer = ident_answer(std::string_view{a.question}.substr(0, end));
                [[maybe_unused]] const auto sent = ::send(a.fd.get(), answer.data(), static_cast<sys::Size>(answer.size()), 0);   // it fits, or nobody's there
            }
            if (end != std::string::npos || n == 0 || a.question.size() > 1000 || Clock::now() > a.until) askers.erase(askers.begin() + static_cast<std::ptrdiff_t>(i));
        }
        if (!(fds[1].revents & POLLIN)) continue;
        Fd fd{static_cast<int>(::accept(listener->get(), nullptr, nullptr))};
        if (!fd || askers.size() >= 32) continue;
        sys::prepare(fd.get());
        askers.push_back({std::move(fd), {}, Clock::now() + std::chrono::seconds{15}});
    }
    return {};
}

}  // namespace nx::net
