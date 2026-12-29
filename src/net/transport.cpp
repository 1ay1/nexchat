// SPDX-License-Identifier: MIT
#include "transport.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <format>

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

namespace nx::net {
namespace {

using namespace std::string_literals;

std::string openssl_error(std::string_view otherwise) {
    const auto code = ERR_get_error();
    ERR_clear_error();
    const char* reason = code ? ERR_reason_error_string(code) : nullptr;
    return reason ? reason : std::string{otherwise};
}

bool is_address(const std::string& host) {
    unsigned char out[16];
    return inet_pton(AF_INET, host.c_str(), out) == 1 || inet_pton(AF_INET6, host.c_str(), out) == 1;
}

template <class Name> std::string name_text(Name* name) {
    const std::unique_ptr<BIO, decltype(&BIO_free)> out{BIO_new(BIO_s_mem()), BIO_free};
    if (!out || !name) return {};
    // UTF-8 as it is, control characters escaped
    X509_NAME_print_ex(out.get(), name, 0, XN_FLAG_ONELINE & ~static_cast<unsigned long>(ASN1_STRFLGS_ESC_MSB));
    char* text = nullptr;
    const long length = BIO_get_mem_data(out.get(), &text);
    return length > 0 ? std::string(text, static_cast<std::size_t>(length)) : std::string{};
}

std::chrono::sys_seconds time_of(const ASN1_TIME* t) {
    using namespace std::chrono;
    std::tm tm{};
    if (!t || !ASN1_TIME_to_tm(t, &tm)) return {};
    return sys_days{year{tm.tm_year + 1900} / (tm.tm_mon + 1) / tm.tm_mday}
         + hours{tm.tm_hour} + minutes{tm.tm_min} + seconds{tm.tm_sec};
}

Io would_block_or(int error, Io::State waits_for) {
    if (sys::would_block(error)) return {waits_for, 0, {}};
    return {Io::State::failed, 0, system_error(error)};
}

}  // namespace

void Transport::Free::operator()(ssl_ctx_st* p) const noexcept { SSL_CTX_free(p); }
void Transport::Free::operator()(ssl_st* p) const noexcept { SSL_free(p); }

Result<> Transport::start_tls(const std::string& host, const TlsOptions& options) {
    ERR_clear_error();
    ctx_.reset(SSL_CTX_new(TLS_client_method()));
    if (!ctx_) return std::unexpected("TLS: " + openssl_error("no memory"));
    SSL_CTX* ctx = ctx_.get();
    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
    SSL_CTX_set_mode(ctx, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    SSL_CTX_set_default_verify_paths(ctx);
#ifdef _WIN32
    SSL_CTX_load_verify_store(ctx, "org.openssl.winstore://");
#elif defined NX_PORTABLE
    // our own OpenSSL looks in /etc/ssl; Fedora, RHEL and NixOS have theirs in one of these
    if (!std::getenv("SSL_CERT_FILE"))
        for (const char* file : {"/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/certs/ca-certificates.crt", "/etc/ssl/ca-bundle.pem"})
            if (SSL_CTX_load_verify_locations(ctx, file, nullptr)) break;
    ERR_clear_error();
#endif
    if (!options.ca_file.empty() && !SSL_CTX_load_verify_locations(ctx, options.ca_file.c_str(), nullptr))
        return std::unexpected("TLS: " + options.ca_file + ": " + openssl_error("can't read it"));
    if (!options.client_cert.empty()) {
        // never ask for a passphrase on the terminal we may be drawing in
        SSL_CTX_set_default_passwd_cb(ctx, [](char*, int, int, void*) { return -1; });
        const char* file = options.client_cert.c_str();
        if (!SSL_CTX_use_certificate_chain_file(ctx, file) || !SSL_CTX_use_PrivateKey_file(ctx, file, SSL_FILETYPE_PEM)
            || !SSL_CTX_check_private_key(ctx))
            return std::unexpected("client certificate " + options.client_cert + ": " + openssl_error("can't use it"));
    }

    ssl_.reset(SSL_new(ctx));
    if (!ssl_) return std::unexpected("TLS: " + openssl_error("no memory"));
    SSL* ssl = ssl_.get();
    auto* verify = SSL_get0_param(ssl);
    X509_VERIFY_PARAM_set_hostflags(verify, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
    const bool named = is_address(host) ? X509_VERIFY_PARAM_set1_ip_asc(verify, host.c_str()) == 1
                                        : X509_VERIFY_PARAM_set1_host(verify, host.c_str(), 0) == 1
                                              && SSL_set_tlsext_host_name(ssl, host.c_str()) == 1;
    if (!named) return std::unexpected("TLS: bad host name"s);
    // checked either way (info().problem); this is whether that ends it
    SSL_set_verify(ssl, options.accept_invalid ? SSL_VERIFY_NONE : SSL_VERIFY_PEER, nullptr);
    if (!SSL_set_fd(ssl, fd_.get())) return std::unexpected("TLS: " + openssl_error("no memory"));
    SSL_set_connect_state(ssl);
    return {};
}

Io Transport::tls_state(int rc) const {
    const int saved = sys::last_error();
    switch (SSL_get_error(ssl_.get(), rc)) {
        case SSL_ERROR_WANT_READ:   return {Io::State::wants_read, 0, {}};
        case SSL_ERROR_WANT_WRITE:  return {Io::State::wants_write, 0, {}};
        case SSL_ERROR_ZERO_RETURN: return {Io::State::closed, 0, {}};
        case SSL_ERROR_SYSCALL:
            ERR_clear_error();
            if (!saved) return {Io::State::closed, 0, {}};
            return {Io::State::failed, 0, system_error(saved)};
        default:
            // hung up without TLS's goodbye, as many servers do
            if (ERR_GET_REASON(ERR_peek_error()) == SSL_R_UNEXPECTED_EOF_WHILE_READING) {
                ERR_clear_error();
                return {Io::State::closed, 0, {}};
            }
            return {Io::State::failed, 0, "TLS: " + openssl_error("failed")};
    }
}

Io Transport::handshake() {
    ERR_clear_error();
    sys::clear_error();
    const int rc = SSL_do_handshake(ssl_.get());
    if (rc == 1) return {};
    Io io = tls_state(rc);
    if (io.state == Io::State::closed) return {Io::State::failed, 0, "TLS: the server hung up"};
    if (io.state == Io::State::failed)
        if (const long why = SSL_get_verify_result(ssl_.get()); why != X509_V_OK)
            io.error = "certificate: "s + X509_verify_cert_error_string(why);
    return io;
}

bool Transport::untrusted() const { return SSL_get_verify_result(ssl_.get()) != X509_V_OK; }

TlsInfo Transport::info() const {
    TlsInfo out;
    out.version = SSL_get_version(ssl_.get());
    out.cipher = SSL_get_cipher_name(ssl_.get());
    if (const long why = SSL_get_verify_result(ssl_.get()); why != X509_V_OK)
        out.problem = X509_verify_cert_error_string(why);
    const X509* cert = SSL_get0_peer_certificate(ssl_.get());
    if (!cert) {
        out.problem = "the server sent no certificate";
        return out;
    }
    out.subject = name_text(X509_get_subject_name(cert));
    out.issuer = name_text(X509_get_issuer_name(cert));
    out.not_before = time_of(X509_get0_notBefore(cert));
    out.not_after = time_of(X509_get0_notAfter(cert));
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned length = 0;
    if (X509_digest(cert, EVP_sha256(), digest, &length))
        for (unsigned i = 0; i < length; ++i) out.sha256 += std::format("{:02x}", digest[i]);
    return out;
}

Io Transport::read(std::span<char> into) {
    if (ssl_) {
        ERR_clear_error();
        sys::clear_error();
        std::size_t n = 0;
        const int rc = SSL_read_ex(ssl_.get(), into.data(), into.size(), &n);
        return rc == 1 ? Io{Io::State::ok, n, {}} : tls_state(rc);
    }
    const auto n = ::recv(fd_.get(), into.data(), static_cast<sys::Size>(into.size()), 0);
    if (n > 0) return {Io::State::ok, static_cast<std::size_t>(n), {}};
    if (n == 0) return {Io::State::closed, 0, {}};
    return would_block_or(sys::last_error(), Io::State::wants_read);
}

Io Transport::write(std::string_view from) {
    if (ssl_) {
        ERR_clear_error();
        sys::clear_error();
        std::size_t n = 0;
        const int rc = SSL_write_ex(ssl_.get(), from.data(), from.size(), &n);
        return rc == 1 ? Io{Io::State::ok, n, {}} : tls_state(rc);
    }
    const auto n = ::send(fd_.get(), from.data(), static_cast<sys::Size>(from.size()), 0);
    if (n >= 0) return {Io::State::ok, static_cast<std::size_t>(n), {}};
    return would_block_or(sys::last_error(), Io::State::wants_write);
}

void Transport::finish_writing() {
    if (ssl_) {
        ERR_clear_error();
        SSL_shutdown(ssl_.get());
        ERR_clear_error();
        // no shutdown() under it: in TLS 1.3 reading may still have to write
        return;
    }
    ::shutdown(fd_.get(), sys::stop_sending);
}

}  // namespace nx::net
