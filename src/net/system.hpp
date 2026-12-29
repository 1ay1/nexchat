// SPDX-License-Identifier: MIT
#pragma once
// nx::net::sys — where Windows's sockets aren't POSIX's. A SOCKET fits in an
// int there: only 32 bits of a handle are used.

#include <cstddef>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>

#include <arpa/inet.h>
#include <csignal>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace nx::net::sys {

#ifdef _WIN32

using Size = int;   ///< how recv() and send() count

inline int  last_error() noexcept { return ::WSAGetLastError(); }
inline void clear_error() noexcept { ::WSASetLastError(0); }
inline bool would_block(int error) noexcept { return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS || error == WSAEINTR; }
inline void close(int fd) noexcept { ::closesocket(static_cast<SOCKET>(fd)); }
inline int  poll(pollfd* fds, std::size_t n, int ms) noexcept { return ::WSAPoll(fds, static_cast<ULONG>(n), ms); }
inline void prepare(int fd) noexcept {
    u_long on = 1;
    ::ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &on);
    ::SetHandleInformation(reinterpret_cast<HANDLE>(static_cast<SOCKET>(fd)), HANDLE_FLAG_INHERIT, 0);
}
inline void no_sigpipe() noexcept {}
constexpr int stop_sending = SD_SEND;

#else

using Size = std::size_t;

inline int  last_error() noexcept { return errno; }
inline void clear_error() noexcept { errno = 0; }
inline bool would_block(int error) noexcept { return error == EAGAIN || error == EWOULDBLOCK || error == EINPROGRESS || error == EINTR; }
inline void close(int fd) noexcept { ::close(fd); }
inline int  poll(pollfd* fds, std::size_t n, int ms) noexcept { return ::poll(fds, static_cast<nfds_t>(n), ms); }
/// Never blocks, and isn't for the programs we start.
inline void prepare(int fd) noexcept {
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
}
/// In this thread: OpenSSL writes with write(), and a dead peer mustn't kill the program.
inline void no_sigpipe() noexcept {
    sigset_t pipe;
    sigemptyset(&pipe);
    sigaddset(&pipe, SIGPIPE);
    ::pthread_sigmask(SIG_BLOCK, &pipe, nullptr);
}
constexpr int stop_sending = SHUT_WR;

#endif

[[nodiscard]] inline pollfd wants(int fd, int events) noexcept {
    return {static_cast<decltype(pollfd::fd)>(fd), static_cast<short>(events), 0};
}
template <class T> int set_option(int fd, int level, int name, const T& value) noexcept {
    return ::setsockopt(fd, level, name, reinterpret_cast<const char*>(&value), static_cast<socklen_t>(sizeof value));
}

}  // namespace nx::net::sys
