// SPDX-License-Identifier: MIT
#include "fetch.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <optional>

#include "transport.hpp"

namespace nx::net {
namespace {

using Clock = std::chrono::steady_clock;

constexpr std::size_t most_head = 16 * 1024;
constexpr std::size_t most_line = 20 * 1024;   // before a chunk: more than one read brings

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
std::string lower(std::string_view s) {
    std::string out{s};
    std::ranges::transform(out, out.begin(), [](char c) { return lower(c); });
    return out;
}
std::string_view trimmed(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

/// One request's connection, and how long it may still take.
struct Session {
    const FetchOptions&    options;
    const std::stop_token& stop;
    Clock::time_point      until;
    Transport              wire{Fd{}};

    /// False when the time is up.
    bool wait(short events) const {
        for (;;) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now()).count();
            if (left <= 0 || stop.stop_requested()) return false;
            pollfd p = sys::wants(wire.fd(), events);
            // short, to notice that nobody wants it any more
            const int n = sys::poll(&p, 1, static_cast<int>(std::min<decltype(left)>(left, 200)));
            if (n > 0) return true;
            if (n < 0 && !sys::would_block(sys::last_error())) return false;
        }
    }
    [[nodiscard]] Result<> go_on(const Io& io) const {
        if (io.state == Io::State::failed) return std::unexpected(io.error);
        if (io.state == Io::State::closed) return std::unexpected("the site hung up");
        if (!wait(io.state == Io::State::wants_write ? POLLOUT : POLLIN)) return std::unexpected("it takes too long");
        return {};
    }

    Result<> connect(const std::vector<Address>& to) {
        std::string why = "no address";
        for (const auto& a : to) {
            auto fd = start_connect(a, nullptr);
            if (!fd) {
                why = fd.error();
                continue;
            }
            wire = Transport{std::move(*fd)};
            if (!wait(POLLOUT)) return std::unexpected("it takes too long");
            const int error = connect_error(wire.fd());
            if (error == 0) return {};
            why = system_error(error);
        }
        return std::unexpected(why);
    }
    Result<> say(std::string_view s) {
        while (!s.empty()) {
            const auto io = wire.write(s);
            if (io.state == Io::State::ok) s.remove_prefix(io.count);
            else if (const auto on = go_on(io); !on) return on;
        }
        return {};
    }
    /// Some more in `into`; false at the end.
    Result<bool> hear(std::string& into) {
        std::array<char, 16 * 1024> some;
        // here too: who keeps talking never makes us wait
        if (Clock::now() >= until || stop.stop_requested()) return std::unexpected("it takes too long");
        for (;;) {
            const auto io = wire.read(some);
            if (io.state == Io::State::ok) return into.append(some.data(), io.count), true;
            if (io.state == Io::State::closed) return false;
            if (const auto on = go_on(io); !on) return std::unexpected(on.error());
        }
    }

    Result<> open(const Url& url) {
        const bool proxied = options.proxy.kind != Proxy::Kind::none;
        if (proxied && !options.local) {
            // it looks the name up, where we can't see what it gets; an address we can
            std::string_view name = url.host;
            while (name.ends_with('.')) name.remove_suffix(1);      // "localhost." is it too
            const auto last = name.substr(name.rfind('.') + 1);
            const bool number = url.host.contains(':') || (!last.empty() && last.front() >= '0' && last.front() <= '9');
            if (number || lower(last) == "localhost") {
                const auto to = look_up(url.host, url.port);
                if (!to) return std::unexpected(to.error());
                if (!std::ranges::all_of(*to, is_public)) return std::unexpected("not a public address");
            }
        }
        auto to = proxied ? look_up(options.proxy.host, options.proxy.port) : look_up(url.host, url.port);
        if (!to) return std::unexpected(to.error());
        if (!proxied && !options.local) {
            std::erase_if(*to, [](const Address& a) { return !is_public(a); });
            if (to->empty()) return std::unexpected("not a public address");
        }
        if (const auto on = connect(*to); !on) return on;
        if (proxied) {
            ProxyHandshake proxy{options.proxy, url.host, url.port};
            auto words = proxy.start();
            while (words && !proxy.done()) {
                if (const auto on = say(*words); !on) return on;
                std::string in;
                const auto more = hear(in);
                if (!more) return std::unexpected(more.error());
                if (!*more) return std::unexpected("the proxy hung up");
                words = proxy.feed(in);
            }
            if (!words) return std::unexpected(words.error());
        }
        if (!url.tls) return {};
        if (const auto on = wire.start_tls(url.host, {}); !on) return on;
        for (;;) {
            const auto io = wire.handshake();
            if (io.state == Io::State::ok) return {};
            if (const auto on = go_on(io); !on) return on;
        }
    }
};

struct Head {
    int                        status = 0;
    std::string                type, location;
    std::optional<std::size_t> length;
    bool                       chunked = false;
};

Result<Head> parse_head(std::string_view s) {
    Head head;
    const auto first = s.substr(0, s.find('\n'));
    if (!first.starts_with("HTTP/1.") || first.size() < 12) return std::unexpected("not a web server");
    if (std::from_chars(first.data() + 9, first.data() + 12, head.status).ec != std::errc{}) return std::unexpected("not a web server");
    s.remove_prefix(std::min(first.size() + 1, s.size()));
    while (!s.empty()) {
        const auto line = s.substr(0, s.find('\n'));
        s.remove_prefix(std::min(line.size() + 1, s.size()));
        const auto colon = line.find(':');
        if (colon == line.npos) continue;
        const auto name = lower(line.substr(0, colon));
        const auto value = trimmed(line.substr(colon + 1));
        if (name == "content-type") head.type = lower(trimmed(value.substr(0, value.find(';'))));
        else if (name == "location") head.location = value;
        else if (name == "transfer-encoding") head.chunked = lower(value).contains("chunked");
        else if (name == "content-length") {
            std::size_t n = 0;
            if (std::from_chars(value.data(), value.data() + value.size(), n).ec != std::errc{}) return std::unexpected("not a web server");
            head.length = n;
        }
    }
    return head;
}

/// All the chunks, or how far it is: false.
Result<bool> unchunk(std::string& in, std::string& out, std::size_t most) {
    std::size_t at = 0;
    bool done = false;
    while (!done) {
        const auto end = in.find("\r\n", at);
        if (end == in.npos) {
            if (in.size() - at > most_line) return std::unexpected("a garbled answer");
            break;
        }
        std::size_t size = 0;
        const auto [stop, error] = std::from_chars(in.data() + at, in.data() + end, size, 16);
        if (error != std::errc{} || (stop != in.data() + end && *stop != ';' && *stop != ' ')) return std::unexpected("a garbled answer");
        if (size > most || out.size() + size > most) return std::unexpected("too big");
        if (size == 0) {
            done = true;
            break;
        }
        if (in.size() < end + 2 + size + 2) break;
        out.append(in, end + 2, size);
        at = end + 2 + size + 2;
    }
    in.erase(0, at);
    return done;
}

std::string host_of(const Url& u) {
    auto out = u.host.contains(':') ? "[" + u.host + "]" : u.host;
    if (u.port != (u.tls ? 443 : 80)) out += ":" + std::to_string(u.port);
    return out;
}

/// Where a Location points, from `from`.
std::string joined(const Url& from, std::string_view to) {
    if (const auto scheme = to.find("://"); scheme != to.npos && scheme < to.find_first_of("/?#")) return std::string{to};
    const auto base = std::string{from.tls ? "https" : "http"} + "://" + host_of(from);
    if (to.starts_with("//")) return (from.tls ? "https:" : "http:") + std::string{to};
    if (to.starts_with('/')) return base + std::string{to};
    const auto path = from.path.substr(0, from.path.find('?'));
    return base + path.substr(0, path.rfind('/') + 1) + std::string{to};
}

struct Answer { Head head; std::string body; };

Result<Answer> get(const Url& url, Session& session) {
    if (const auto on = session.open(url); !on) return std::unexpected(on.error());
    const auto request = "GET " + url.path + " HTTP/1.1\r\nHost: " + host_of(url) +
                         "\r\nUser-Agent: nexchat\r\nAccept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
    if (const auto on = session.say(request); !on) return std::unexpected(on.error());

    std::string in;
    std::size_t end;
    while ((end = in.find("\r\n\r\n")) == in.npos) {
        if (in.size() > most_head) return std::unexpected("a garbled answer");
        const auto more = session.hear(in);
        if (!more) return std::unexpected(more.error());
        if (!*more) return std::unexpected("the site hung up");
    }
    auto head = parse_head(std::string_view{in}.substr(0, end));
    if (!head) return std::unexpected(head.error());
    in.erase(0, end + 4);
    Answer answer{std::move(*head), {}};
    if (answer.head.status != 200) return answer;   // nobody reads the rest

    const auto most = session.options.most;
    if (answer.head.length && *answer.head.length > most) return std::unexpected("too big");
    for (;;) {
        if (answer.head.chunked) {
            const auto all = unchunk(in, answer.body, most);
            if (!all) return std::unexpected(all.error());
            if (*all) return answer;
        } else {
            if (answer.head.length && in.size() >= *answer.head.length) in.resize(*answer.head.length), answer.head.length = in.size();
            if (in.size() > most) return std::unexpected("too big");
            if (answer.head.length == in.size()) break;
        }
        const auto more = session.hear(in);
        if (!more) return std::unexpected(more.error());
        if (!*more) {
            if (answer.head.chunked || answer.head.length) return std::unexpected("the site hung up");
            break;
        }
    }
    answer.body = std::move(in);
    return answer;
}

}  // namespace

bool is_public(const Address& a) {
    std::array<unsigned char, 16> b{};
    bool four = a.family() == AF_INET;
    if (four) std::memcpy(b.data(), &reinterpret_cast<const sockaddr_in&>(a.storage).sin_addr, 4);
    else if (a.family() == AF_INET6) std::memcpy(b.data(), &reinterpret_cast<const sockaddr_in6&>(a.storage).sin6_addr, 16);
    else return false;
    if (!four) {
        constexpr std::array<unsigned char, 12> mapped{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff}, nat64{0, 0x64, 0xff, 0x9b};
        if (std::ranges::equal(std::span{b}.first(12), mapped) || std::ranges::equal(std::span{b}.first(12), nat64)) {
            std::copy_n(b.begin() + 12, 4, b.begin());   // the IPv4 address in it
            four = true;
        }
    }
    if (four)
        return !(b[0] == 0 || b[0] == 10 || b[0] == 127 || b[0] >= 224 || (b[0] == 100 && (b[1] & 0xc0) == 64) || (b[0] == 169 && b[1] == 254) ||
                 (b[0] == 172 && (b[1] & 0xf0) == 16) || (b[0] == 192 && b[1] == 168) || (b[0] == 192 && b[1] == 0 && b[2] == 0) ||
                 (b[0] == 198 && (b[1] & 0xfe) == 18));
    // 2000::/3 is what's given out; not 6to4 or Teredo, which have any IPv4 address in them
    return (b[0] & 0xe0) == 0x20 && !(b[0] == 0x20 && b[1] == 0x02) && !(b[0] == 0x20 && b[1] == 0x01 && b[2] == 0 && b[3] == 0);
}

Result<Url> parse_url(std::string_view s) {
    Url u;
    if (!s.contains("://")) return std::unexpected("not a web link");
    const auto scheme = lower(s.substr(0, s.find("://")));
    if (scheme == "http") u.tls = false, u.port = 80;
    else if (scheme != "https") return std::unexpected("not a web link");
    s.remove_prefix(scheme.size() + 3);
    s = s.substr(0, s.find('#'));
    const auto slash = std::min(s.find_first_of("/?"), s.size());
    auto host = s.substr(0, slash);
    const auto path = s.substr(slash);
    u.path = (path.starts_with('/') ? "" : "/") + std::string{path};
    if (host.contains('@')) return std::unexpected("a link with a name in it");
    std::string_view port;
    if (host.starts_with('[')) {
        const auto end = host.find(']');
        if (end == host.npos) return std::unexpected("not a web link");
        port = host.substr(end + 1);
        host = host.substr(1, end - 1);
    } else if (const auto colon = host.find(':'); colon != host.npos) {
        port = host.substr(colon);
        host = host.substr(0, colon);
    }
    if (port.size() > 1) {
        const auto [end, error] = std::from_chars(port.data() + 1, port.data() + port.size(), u.port);
        if (error != std::errc{} || end != port.data() + port.size() || u.port == 0) return std::unexpected("not a web link");
    }
    u.host = host;
    // it goes into a request: nothing that ends a line, or a word
    const auto bad = [](char c) { return static_cast<unsigned char>(c) <= ' ' || c == 0x7f; };
    if (u.host.empty() || std::ranges::any_of(u.host, bad) || std::ranges::any_of(u.path, bad)) return std::unexpected("not a web link");
    return u;
}

Result<Fetched> fetch(std::string link, const FetchOptions& options, const std::stop_token& stop) {
    sys::no_sigpipe();
    const auto until = Clock::now() + options.patience;
    for (int left = options.redirects;; --left) {
        const auto url = parse_url(link);
        if (!url) return std::unexpected(url.error());
        Session session{options, stop, until};
        auto answer = get(*url, session);
        if (!answer) return std::unexpected(answer.error());
        const auto& head = answer->head;
        if (head.status < 300 || head.status >= 400 || head.location.empty()) return Fetched{head.status, head.type, std::move(answer->body)};
        if (left <= 0) return std::unexpected("sent from page to page");
        link = joined(*url, head.location);
        if (url->tls && !lower(link).starts_with("https:")) return std::unexpected("it goes on without encryption");
    }
}

}  // namespace nx::net
