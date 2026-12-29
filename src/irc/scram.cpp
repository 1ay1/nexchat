// SPDX-License-Identifier: MIT
#include "scram.hpp"

#include <charconv>
#include <utility>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>

namespace nx::irc {
namespace {

const unsigned char* bytes(std::string_view s) { return reinterpret_cast<const unsigned char*>(s.data()); }
unsigned char* bytes(std::string& s) { return reinterpret_cast<unsigned char*>(s.data()); }

const EVP_MD* evp(ScramHash h) {
    return h == ScramHash::sha1 ? EVP_sha1() : h == ScramHash::sha256 ? EVP_sha256() : EVP_sha512();
}
std::size_t size_of(const EVP_MD* md) { return static_cast<std::size_t>(EVP_MD_get_size(md)); }

std::string hmac(const EVP_MD* md, std::string_view key, std::string_view text) {
    std::string out(size_of(md), '\0');
    unsigned int len = 0;
    if (!HMAC(md, key.data(), static_cast<int>(key.size()), bytes(text), text.size(), bytes(out), &len))
        return {};
    return out;
}

std::string digest(const EVP_MD* md, std::string_view text) {
    std::string out(size_of(md), '\0');
    if (!EVP_Digest(text.data(), text.size(), bytes(out), nullptr, md, nullptr)) return {};
    return out;
}

/// "x=value" off the front of a comma-separated message; nothing if the next
/// one isn't x.
std::string_view attribute(std::string_view& rest, char name) {
    if (rest.size() < 2 || rest[0] != name || rest[1] != '=') return {};
    const auto field = rest.substr(0, rest.find(','));
    rest.remove_prefix(field.size() == rest.size() ? field.size() : field.size() + 1);
    return field.substr(2);
}

std::string hex(std::string_view s) {
    std::string out;
    for (const char c : s) {
        const auto b = static_cast<unsigned char>(c);
        out += "0123456789abcdef"[b >> 4], out += "0123456789abcdef"[b & 15];
    }
    return out;
}

}  // namespace

std::string challenge_answer(std::string_view account, std::string_view password, std::string_view challenge) {
    std::string name{account};
    for (char& c : name) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c == '[' ? '{' : c == ']' ? '}' : c == '\\' ? '|' : c;
    const auto* md = EVP_sha256();
    // Q keeps the first ten characters of a password
    const auto key = hex(digest(md, name + ":" + hex(digest(md, password.substr(0, 10)))));
    return hex(hmac(md, key, challenge)) + " HMAC-SHA-256";
}

std::string base64(std::string_view in) {
    std::string out((in.size() + 2) / 3 * 4 + 1, '\0');   // and EVP's NUL
    const int n = EVP_EncodeBlock(bytes(out), bytes(in), static_cast<int>(in.size()));
    out.resize(static_cast<std::size_t>(n));
    return out;
}

std::expected<std::string, std::string_view> unbase64(std::string_view text) {
    constexpr std::string_view bad = "malformed base64";
    if (text.size() % 4) return std::unexpected(bad);
    const std::size_t padding = text.ends_with("==") ? 2 : text.ends_with('=') ? 1 : 0;
    // EVP takes blanks at the ends, and '=' anywhere
    if (text.substr(0, text.size() - padding).find_first_of("= \t\r\n") != text.npos) return std::unexpected(bad);
    std::string out(text.size() / 4 * 3, '\0');
    if (EVP_DecodeBlock(bytes(out), bytes(text), static_cast<int>(text.size())) < 0) return std::unexpected(bad);
    out.resize(out.size() - padding);
    return out;
}

Scram::Scram(ScramHash hash, std::string_view user, std::string password, std::string nonce)
    : hash_(hash), password_(std::move(password)), nonce_(std::move(nonce)), first_bare_("n=") {
    for (const char c : user) {
        if (c == '=') first_bare_ += "=3D";
        else if (c == ',') first_bare_ += "=2C";
        else first_bare_ += c;
    }
    first_bare_ += ",r=" + nonce_;
}

std::expected<std::string, std::string_view> Scram::answer(std::string_view challenge) {
    if (!server_signature_.empty()) return std::unexpected("a second challenge");
    std::string_view rest = challenge;
    const auto nonce = attribute(rest, 'r');
    const auto salt = unbase64(attribute(rest, 's'));
    const auto count = attribute(rest, 'i');
    if (!nonce.starts_with(nonce_) || nonce.size() == nonce_.size())
        return std::unexpected("the server didn't answer our nonce");
    if (!salt || salt->empty()) return std::unexpected("malformed salt");
    int iterations = 0;
    const auto [end, ec] = std::from_chars(count.data(), count.data() + count.size(), iterations);
    if (ec != std::errc{} || end != count.data() + count.size() || iterations < 1)
        return std::unexpected("malformed iteration count");
    if (iterations > max_iterations) return std::unexpected("the server asks for too much work");

    const EVP_MD* md = evp(hash_);
    std::string salted(size_of(md), '\0');
    if (!PKCS5_PBKDF2_HMAC(password_.data(), static_cast<int>(password_.size()), bytes(*salt),
                           static_cast<int>(salt->size()), iterations, md,
                           static_cast<int>(salted.size()), bytes(salted)))
        return std::unexpected("PBKDF2 failed");

    std::string reply = "c=biws,r=" + std::string{nonce};   // biws: "n,,"
    const std::string auth = first_bare_ + ',' + std::string{challenge} + ',' + reply;
    std::string proof = hmac(md, salted, "Client Key");
    const std::string signature = hmac(md, digest(md, proof), auth);
    server_signature_ = hmac(md, hmac(md, salted, "Server Key"), auth);
    OPENSSL_cleanse(salted.data(), salted.size());
    OPENSSL_cleanse(password_.data(), password_.size());
    if (proof.empty() || signature.empty() || server_signature_.empty()) return std::unexpected("HMAC failed");
    for (std::size_t i = 0; i < proof.size(); ++i) proof[i] ^= signature[i];
    return reply + ",p=" + base64(proof);
}

bool Scram::verify(std::string_view final) {
    const auto theirs = unbase64(attribute(final, 'v'));
    verified_ = !server_signature_.empty() && theirs && theirs->size() == server_signature_.size()
             && CRYPTO_memcmp(theirs->data(), server_signature_.data(), theirs->size()) == 0;
    return verified_;
}

}  // namespace nx::irc
