// SPDX-License-Identifier: MIT
#include "proxy.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <format>
#include <utility>

#include "system.hpp"

#include "scram.hpp"   // base64

namespace nx::net {
namespace {

using namespace std::string_literals;
using Bytes = std::expected<std::string, std::string>;

constexpr std::size_t http_limit = 16 * 1024;

char byte(std::size_t n) { return static_cast<char>(n & 0xff); }
unsigned at(std::string_view s, std::size_t i) { return static_cast<unsigned char>(s[i]); }
std::string port_bytes(std::uint16_t p) { return {byte(p >> 8u), byte(p)}; }

/// An address written out, as its bytes; "" for a name.
std::string literal(int family, const std::string& host) {
    std::string out(family == AF_INET ? 4 : 16, '\0');
    return inet_pton(family, host.c_str(), out.data()) == 1 ? out : std::string{};
}

std::string_view socks5_error(unsigned code) {
    switch (code) {
        case 1:  return "general failure";
        case 2:  return "not allowed by its rules";
        case 3:  return "network unreachable";
        case 4:  return "host unreachable";
        case 5:  return "connection refused";
        case 6:  return "timed out";
        case 7:  return "it can't make connections";
        case 8:  return "it can't reach this kind of address";
        default: return "unknown error";
    }
}

/// "p%40ss" as it's meant: "p@ss".
std::string plain(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        unsigned char code = 0;
        if (s[i] == '%' && i + 2 < s.size() && std::from_chars(s.data() + i + 1, s.data() + i + 3, code, 16).ptr == s.data() + i + 3) {
            out += static_cast<char>(code);
            i += 2;
        } else out += s[i];
    }
    return out;
}

}  // namespace

Proxy parse_proxy(std::string_view url) {
    Proxy p;
    std::string scheme{url.substr(0, url.find("://"))};
    if (scheme.size() == url.size()) scheme = "http";   // "host:port" is one for HTTP
    else url.remove_prefix(scheme.size() + 3);
    for (char& c : scheme) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    if (scheme.starts_with("socks5") || scheme == "socks") p.kind = Proxy::Kind::socks5;
    else if (scheme.starts_with("socks4")) p.kind = Proxy::Kind::socks4;
    else if (scheme == "http") p.kind = Proxy::Kind::http;
    else return {};
    p.port = p.kind == Proxy::Kind::http ? 8080 : 1080;
    url = url.substr(0, url.find('/'));
    if (const auto at = url.rfind('@'); at != url.npos) {
        const auto who = url.substr(0, at);
        p.user = plain(who.substr(0, who.find(':')));
        if (const auto colon = who.find(':'); colon != who.npos) p.password = plain(who.substr(colon + 1));
        url.remove_prefix(at + 1);
    }
    std::string_view port;
    if (url.starts_with('[') && url.contains(']')) {
        p.host = url.substr(1, url.find(']') - 1);
        port = url.substr(url.find(']') + 1);
    } else {
        p.host = url.substr(0, url.find(':'));
        port = url.substr(p.host.size());
    }
    if (port.size() > 1 && std::from_chars(port.data() + 1, port.data() + port.size(), p.port).ptr != port.data() + port.size()) return {};
    return p.host.empty() || p.port == 0 ? Proxy{} : p;
}

Proxy system_proxy(std::string_view host) {
    const auto env = [](std::initializer_list<const char*> names) -> std::string_view {
        for (const char* name : names)
            if (const char* value = std::getenv(name); value && *value) return value;
        return {};
    };
    for (auto rest = env({"no_proxy", "NO_PROXY"}); !rest.empty();) {
        auto item = rest.substr(0, rest.find(','));
        rest.remove_prefix(std::min(item.size() + 1, rest.size()));
        while (item.starts_with(' ')) item.remove_prefix(1);
        while (item.ends_with(' ')) item.remove_suffix(1);
        if (item == "*") return {};
        while (item.starts_with('.')) item.remove_prefix(1);
        if (!item.empty() && host.ends_with(item) && (host.size() == item.size() || host[host.size() - item.size() - 1] == '.')) return {};
    }
    const auto wanted = env({"all_proxy", "ALL_PROXY", "https_proxy", "HTTPS_PROXY", "http_proxy"});
    auto proxy = parse_proxy(wanted);
    // one we can't use isn't none: going without would show who we are. No name
    // is looked up for this one, and the error has it (never the password in it)
    if (proxy.kind == Proxy::Kind::none && !wanted.empty()) proxy = {Proxy::Kind::http, "unusable proxy setting.invalid", 0, {}, {}};
    return proxy;
}

ProxyHandshake::ProxyHandshake(Proxy proxy, std::string host, std::uint16_t port)
    : proxy_(std::move(proxy)), host_(std::move(host)), port_(port) {}

Bytes ProxyHandshake::start() {
    const auto breaks = [](std::string_view s) { return s.find_first_of("\r\n\0 "s) != s.npos; };
    if (host_.empty() || host_.size() > 255 || breaks(host_)) return std::unexpected("proxy: bad host name"s);

    switch (proxy_.kind) {
        case Proxy::Kind::none:
            state_ = State::done;
            return ""s;
        case Proxy::Kind::wingate:
            state_ = State::done;   // it says nothing back
            return std::format("{} {}\r\n", host_, port_);
        case Proxy::Kind::socks4: {
            if (proxy_.user.contains('\0')) return std::unexpected("proxy: bad user name"s);
            const std::string ip = literal(AF_INET, host_);
            std::string out = "\x04\x01"s + port_bytes(port_);
            out += ip.empty() ? "\0\0\0\1"s : ip;   // 0.0.0.x: a name follows (4a)
            out += proxy_.user + '\0';
            if (ip.empty()) out += host_ + '\0';
            return out;
        }
        case Proxy::Kind::socks5:
            if (proxy_.user.size() > 255 || proxy_.password.size() > 255)
                return std::unexpected("proxy: the user name or password is too long"s);
            state_ = State::method;
            return proxy_.user.empty() ? "\x05\x01\x00"s : "\x05\x02\x00\x02"s;
        case Proxy::Kind::http: {
            const std::string where = std::format("{}:{}", host_.contains(':') ? '[' + host_ + ']' : host_, port_);
            std::string out = std::format("CONNECT {0} HTTP/1.1\r\nHost: {0}\r\n", where);
            if (!proxy_.user.empty())
                out += "Proxy-Authorization: Basic " + irc::base64(proxy_.user + ':' + proxy_.password) + "\r\n";
            return out + "\r\n";
        }
    }
    return std::unexpected("proxy: unknown kind"s);
}

std::string ProxyHandshake::socks5_request() const {
    std::string out = "\x05\x01\x00"s;
    if (const auto v4 = literal(AF_INET, host_); !v4.empty()) out += '\x01' + v4;
    else if (const auto v6 = literal(AF_INET6, host_); !v6.empty()) out += '\x04' + v6;
    else out += '\x03' + std::string{byte(host_.size())} + host_;
    return out + port_bytes(port_);
}

Bytes ProxyHandshake::feed(std::string_view bytes) {
    in_ += bytes;
    if (state_ == State::done) return ""s;

    if (proxy_.kind == Proxy::Kind::http) {
        const auto end = in_.find("\r\n\r\n");
        if (end == in_.npos) {
            if (in_.size() > http_limit) return std::unexpected("proxy: not an HTTP proxy"s);
            return ""s;
        }
        const std::string status = in_.substr(0, in_.find("\r\n"));
        const auto code = status.find(' ');
        if (!status.starts_with("HTTP/1.") || code == status.npos)
            return std::unexpected("proxy: not an HTTP proxy"s);
        if (status.substr(code + 1, 1) != "2") return std::unexpected("proxy: " + status.substr(code + 1));
        in_.erase(0, end + 4);
        state_ = State::done;
        return ""s;
    }

    if (proxy_.kind == Proxy::Kind::socks4) {
        if (in_.size() < 8) return ""s;
        if (at(in_, 0) != 0) return std::unexpected("proxy: not a SOCKS4 proxy"s);
        switch (at(in_, 1)) {
            case 90: break;
            case 92: case 93: return std::unexpected("proxy: it doesn't accept the user name"s);
            default: return std::unexpected("proxy: it couldn't connect"s);
        }
        in_.erase(0, 8);
        state_ = State::done;
        return ""s;
    }

    // SOCKS5: which login, the login, then the answer
    if (state_ == State::method) {
        if (in_.size() < 2) return ""s;
        const auto version = at(in_, 0), method = at(in_, 1);
        in_.erase(0, 2);
        if (version != 5) return std::unexpected("proxy: not a SOCKS5 proxy"s);
        if (method == 0) {
            state_ = State::reply;
            return socks5_request();
        }
        if (method != 2 || proxy_.user.empty()) return std::unexpected("proxy: it wants a login"s);
        state_ = State::login;
        return '\x01' + std::string{byte(proxy_.user.size())} + proxy_.user
             + std::string{byte(proxy_.password.size())} + proxy_.password;
    }
    if (state_ == State::login) {
        if (in_.size() < 2) return ""s;
        const bool ok = at(in_, 1) == 0;
        in_.erase(0, 2);
        if (!ok) return std::unexpected("proxy: wrong user name or password"s);
        state_ = State::reply;
        return socks5_request();
    }
    if (in_.size() < 5) return ""s;
    if (at(in_, 0) != 5) return std::unexpected("proxy: not a SOCKS5 proxy"s);
    if (at(in_, 1) != 0) return std::unexpected("proxy: " + std::string{socks5_error(at(in_, 1))});
    std::size_t length = 0;
    switch (at(in_, 3)) {
        case 1:  length = 4 + 4 + 2; break;
        case 3:  length = 4 + 1 + at(in_, 4) + 2; break;
        case 4:  length = 4 + 16 + 2; break;
        default: return std::unexpected("proxy: malformed answer"s);
    }
    if (in_.size() < length) return ""s;
    in_.erase(0, length);
    state_ = State::done;
    return ""s;
}

}  // namespace nx::net
