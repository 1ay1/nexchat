// SPDX-License-Identifier: MIT
#include "socket.hpp"

#include <cstring>
#include <system_error>

namespace nx::net {

#ifdef _WIN32
namespace {
const struct Started {
    Started() { WSADATA unused; ::WSAStartup(MAKEWORD(2, 2), &unused); }
} started;
}  // namespace

std::string system_error(int code) { return std::system_category().message(code); }
#else
std::string system_error(int code) { return std::generic_category().message(code); }
#endif

Fd::~Fd() {
    if (fd_ >= 0) sys::close(fd_);
}

#ifdef _WIN32

// A socket that's connected to itself: poll() takes nothing but sockets.
Waker::Waker() : read_(static_cast<int>(::socket(AF_INET, SOCK_DGRAM, 0))) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof a;
    auto* address = reinterpret_cast<sockaddr*>(&a);
    if (!read_ || ::bind(read_.get(), address, length) != 0 || ::getsockname(read_.get(), address, &length) != 0 || ::connect(read_.get(), address, length) != 0)
        throw std::system_error(sys::last_error(), std::system_category(), "waker");
    sys::prepare(read_.get());
}
void Waker::wake() noexcept { ::send(read_.get(), "", 1, 0); }
void Waker::drain() noexcept {
    char buffer[64];
    while (::recv(read_.get(), buffer, sizeof buffer, 0) > 0) {}
}

#else

Waker::Waker() {
    int ends[2];
    if (::pipe(ends) != 0) throw std::system_error(errno, std::generic_category(), "pipe");
    read_ = Fd{ends[0]};
    write_ = Fd{ends[1]};
    sys::prepare(ends[0]);
    sys::prepare(ends[1]);
}

void Waker::wake() noexcept {
    const char c = 0;
    // a full pipe wakes as well as one more byte would
    [[maybe_unused]] const auto n = ::write(write_.get(), &c, 1);
}

void Waker::drain() noexcept {
    char buffer[64];
    while (::read(read_.get(), buffer, sizeof buffer) > 0) {}
}

#endif

std::string Address::text() const {
    char host[NI_MAXHOST];
    if (getnameinfo(reinterpret_cast<const sockaddr*>(&storage), length, host, sizeof host, nullptr, 0,
                    NI_NUMERICHOST) != 0)
        return "?";
    return host;
}

Result<std::vector<Address>> look_up(const std::string& host, unsigned short port) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* list = nullptr;
    const std::string service = std::to_string(port);
    if (const int rc = getaddrinfo(host.c_str(), service.c_str(), &hints, &list); rc != 0)
#ifdef EAI_SYSTEM
        return std::unexpected(rc == EAI_SYSTEM ? system_error(errno) : std::string{gai_strerror(rc)});
#else
        return std::unexpected(system_error(rc));
#endif
    std::vector<Address> out;
    for (const addrinfo* a = list; a; a = a->ai_next) {
        if (a->ai_addrlen > sizeof(sockaddr_storage)) continue;
        Address address;
        std::memcpy(&address.storage, a->ai_addr, a->ai_addrlen);
        address.length = static_cast<socklen_t>(a->ai_addrlen);
        out.push_back(address);
    }
    freeaddrinfo(list);
    if (out.empty()) return std::unexpected(std::string{"no address"});
    return out;
}

Result<Fd> start_connect(const Address& to, const Address* bind_to) {
    Fd fd{static_cast<int>(::socket(to.family(), SOCK_STREAM, 0))};
    if (!fd) return std::unexpected(system_error(sys::last_error()));
    sys::prepare(fd.get());
    const int on = 1;
    sys::set_option(fd.get(), IPPROTO_TCP, TCP_NODELAY, on);
    sys::set_option(fd.get(), SOL_SOCKET, SO_KEEPALIVE, on);
#ifdef SO_NOSIGPIPE
    sys::set_option(fd.get(), SOL_SOCKET, SO_NOSIGPIPE, on);
#endif
    if (bind_to && ::bind(fd.get(), reinterpret_cast<const sockaddr*>(&bind_to->storage), bind_to->length) != 0)
        return std::unexpected("bind: " + system_error(sys::last_error()));
    if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&to.storage), to.length) != 0 && !sys::would_block(sys::last_error()))
        return std::unexpected(system_error(sys::last_error()));
    return fd;
}

int connect_error(int fd) noexcept {
    int error = 0;
    socklen_t length = sizeof error;
    if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length) != 0) return sys::last_error();
    return error;
}

}  // namespace nx::net
