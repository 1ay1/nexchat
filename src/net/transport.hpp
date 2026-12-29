// SPDX-License-Identifier: MIT
#pragma once
// nx::net — a connected socket, with or without TLS over it. Never blocks:
// an operation that can't go on says what it waits for.

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "socket.hpp"

struct ssl_ctx_st;
struct ssl_st;

namespace nx::net {

struct TlsOptions {
    bool        accept_invalid = false;   ///< go on, whatever is wrong with the certificate
    std::string client_cert;              ///< a PEM file with ours and its key; "" for none
    std::string ca_file;                  ///< trust these too; "" for the system's only
};

struct TlsInfo {
    std::string version, cipher;
    std::string subject, issuer, sha256;   ///< the server's certificate
    std::chrono::sys_seconds not_before, not_after;
    std::string problem;                   ///< why it can't be trusted; "" when it can
};

struct Io {
    enum class State : std::uint8_t { ok, wants_read, wants_write, closed, failed } state = State::ok;
    std::size_t count = 0;
    std::string error;
};

class Transport {
public:
    explicit Transport(Fd fd) noexcept : fd_(std::move(fd)) {}

    [[nodiscard]] int fd() const noexcept { return fd_.get(); }

    /// Put TLS on it; then handshake() until it's ok.
    [[nodiscard]] Result<> start_tls(const std::string& host, const TlsOptions& options);
    [[nodiscard]] Io handshake();
    [[nodiscard]] bool untrusted() const;   ///< something is wrong with the certificate
    [[nodiscard]] TlsInfo info() const;

    [[nodiscard]] Io read(std::span<char> into);
    [[nodiscard]] Io write(std::string_view from);
    /// We've said everything; the other end may still talk.
    void finish_writing();

private:
    struct Free {
        void operator()(ssl_ctx_st* p) const noexcept;
        void operator()(ssl_st* p) const noexcept;
    };
    [[nodiscard]] Io tls_state(int rc) const;

    Fd fd_;
    std::unique_ptr<ssl_ctx_st, Free> ctx_;
    std::unique_ptr<ssl_st, Free>     ssl_;
};

}  // namespace nx::net
