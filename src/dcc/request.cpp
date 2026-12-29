// SPDX-License-Identifier: MIT
#include "request.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>

#include "../client/text.hpp"
#include "../net/system.hpp"

namespace nx::dcc {
namespace {

using client::next_word;

constexpr std::size_t longest_name = 200;   // a number and ".part" still fit in 255

struct Letter {
    char32_t    code = 0xfffd;
    std::size_t length = 1;
};
Letter first_letter(std::string_view s) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(s[i]); };
    const auto lead = byte(0);
    if (lead < 0x80) return {lead, 1};
    const std::size_t n = lead >= 0xf0 && lead < 0xf5 ? 4 : lead >= 0xe0 && lead < 0xf0 ? 3 : lead >= 0xc2 && lead < 0xe0 ? 2 : 0;
    if (!n || s.size() < n) return {};
    char32_t code = lead & (0x7f >> n);
    for (std::size_t i = 1; i < n; ++i) {
        if ((byte(i) & 0xc0) != 0x80) return {};
        code = code << 6 | (byte(i) & 0x3f);
    }
    return {code, n};
}
/// Controls, and what turns the text around: "photo[RLO]gpj.exe".
bool unseen(char32_t c) {
    return c < 0x20 || (c >= 0x7f && c < 0xa0) || (c >= 0x200b && c <= 0x200f) || (c >= 0x2028 && c <= 0x202e)
        || (c >= 0x2060 && c <= 0x206f) || c == 0xfeff;
}

/// "a.txt:b" is hidden in a.txt on Windows, and CON.txt is the console.
[[maybe_unused]] void for_windows(std::string& name) {
    std::ranges::replace_if(name, [](char c) { return std::string_view{"<>:\"|?*"}.contains(c); }, '_');
    name.erase(name.find_last_not_of(". ") + 1);
    auto device = irc::fold(name.substr(0, name.find('.')), irc::CaseMapping::ascii);
    device.erase(device.find_last_not_of(' ') + 1);
    static constexpr std::string_view devices[] = {"con", "prn", "aux", "nul", "conin$", "conout$"};
    const bool port = (device.starts_with("com") || device.starts_with("lpt")) && device.size() > 3 && device.size() < 6;   // com¹ too
    if (port || std::ranges::contains(devices, device)) name.insert(0, 1, '_');
}

struct Parsed {
    int      family = AF_UNSPEC;
    in_addr  v4{};
    in6_addr v6{};

    [[nodiscard]] std::uint32_t number() const { return ntohl(v4.s_addr); }
};
Parsed parse_address(const std::string& s) {
    Parsed p;
    if (inet_pton(AF_INET, s.c_str(), &p.v4) == 1) {
        p.family = AF_INET;
    } else if (inet_pton(AF_INET6, s.c_str(), &p.v6) == 1) {
        p.family = AF_INET6;
        if (IN6_IS_ADDR_V4MAPPED(&p.v6)) {   // ::ffff:192.0.2.1 is 192.0.2.1
            p.family = AF_INET;
            std::memcpy(&p.v4, p.v6.s6_addr + 12, 4);
        }
    }
    return p;
}

template <class T> std::optional<T> number(std::string_view word) {
    T n{};
    const auto [end, ec] = std::from_chars(word.data(), word.data() + word.size(), n);
    if (word.empty() || ec != std::errc{} || end != word.data() + word.size()) return std::nullopt;
    return n;
}

/// "a name" or name.
std::string_view take_name(std::string_view& rest) {
    if (!rest.starts_with('"')) return next_word(rest);
    const auto end = rest.find('"', 1);
    if (end == rest.npos) return {};
    const auto name = rest.substr(1, end - 1);
    rest.remove_prefix(end + 1);
    while (rest.starts_with(' ')) rest.remove_prefix(1);
    return name;
}

}  // namespace

std::string safe_name(std::string_view offered) {
    if (const auto slash = offered.find_last_of("/\\"); slash != offered.npos) offered.remove_prefix(slash + 1);
    std::string out;
    while (!offered.empty()) {
        const auto [code, length] = first_letter(offered);
        if (code == 0xfffd) out += '_';
        else if (!unseen(code)) out += offered.substr(0, length);
        offered.remove_prefix(length);
    }
    out.erase(0, std::min(out.find_first_not_of(". "), out.size()));
    out.erase(out.find_last_not_of(' ') + 1);
#ifdef _WIN32
    for_windows(out);
#endif
    if (out.size() > longest_name) {
        const auto dot = out.rfind('.');
        const auto end = dot != out.npos && out.size() - dot <= 16 ? out.substr(dot) : std::string{};
        auto cut = longest_name - end.size();
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xc0) == 0x80) --cut;
        out = out.substr(0, cut) + end;
    }
    return out.empty() ? "file" : out;
}

std::optional<std::string> read_address(std::string_view word) {
    Parsed p;
    if (const auto n = number<std::uint32_t>(word)) p.family = AF_INET, p.v4.s_addr = htonl(*n);
    else p = parse_address(std::string{word});
    if (p.family == AF_UNSPEC) return std::nullopt;
    char text[INET6_ADDRSTRLEN];
    const void* from = p.family == AF_INET ? static_cast<const void*>(&p.v4) : &p.v6;
    return inet_ntop(p.family, from, text, sizeof text);
}

std::string write_address(const std::string& address) {
    const auto p = parse_address(address);
    return p.family == AF_INET ? std::to_string(p.number()) : address;
}

bool is_private(const std::string& address) {
    const auto p = parse_address(address);
    if (p.family == AF_INET6)
        return IN6_IS_ADDR_LOOPBACK(&p.v6) || IN6_IS_ADDR_UNSPECIFIED(&p.v6) || IN6_IS_ADDR_LINKLOCAL(&p.v6) || (p.v6.s6_addr[0] & 0xfe) == 0xfc;
    if (p.family != AF_INET) return false;
    struct Net { std::uint32_t address; int bits; };
    static constexpr std::array nets{Net{0x00000000, 8},  Net{0x0a000000, 8},  Net{0x64400000, 10}, Net{0x7f000000, 8},
                                     Net{0xa9fe0000, 16}, Net{0xac100000, 12}, Net{0xc0a80000, 16}};
    return std::ranges::any_of(nets, [&](Net n) { return (p.number() ^ n.address) >> (32 - n.bits) == 0; });
}

bool can_connect(const std::string& address) {
    const auto p = parse_address(address);
    if (p.family == AF_INET6) return !IN6_IS_ADDR_UNSPECIFIED(&p.v6) && !IN6_IS_ADDR_MULTICAST(&p.v6);
    return p.family == AF_INET && p.number() >> 24 != 0 && p.number() >> 28 < 0xe;
}

std::optional<Request> parse_request(std::string_view words) {
    using Type = Request::Type;
    const auto type = irc::fold(next_word(words), irc::CaseMapping::ascii);
    Request r;
    if (type == "send") r.type = Type::send;
    else if (type == "resume") r.type = Type::resume;
    else if (type == "accept") r.type = Type::accept;
    else if (type == "chat") r.type = Type::chat;
    else return std::nullopt;

    r.name = take_name(words);
    if (r.name.empty()) return std::nullopt;
    const bool offer = r.type == Type::send || r.type == Type::chat;
    if (offer) {
        auto address = read_address(next_word(words));
        if (!address) return std::nullopt;
        r.address = std::move(*address);
    }
    const auto port = number<std::uint16_t>(next_word(words));
    if (!port) return std::nullopt;
    r.port = *port;
    if (r.type != Type::chat) {
        const auto size = number<std::uint64_t>(next_word(words));
        if (!size || *size > INT64_MAX) return std::nullopt;   // a file can't be longer
        r.size = *size;
    }
    if (const auto token = next_word(words); number<std::uint64_t>(token)) r.token = token;
    if (r.port == 0 ? r.token.empty() : offer && !can_connect(r.address)) return std::nullopt;
    return r;
}

std::string write_request(const Request& r) {
    using Type = Request::Type;
    static constexpr std::string_view types[] = {"SEND", "RESUME", "ACCEPT", "CHAT"};
    std::string out = "DCC " + std::string{types[static_cast<int>(r.type)]} + " ";
    auto name = r.name;
    std::ranges::replace(name, '"', '_');
    out += name.contains(' ') ? "\"" + name + "\"" : name;
    if (r.type == Type::send || r.type == Type::chat) out += " " + write_address(r.address);
    out += " " + std::to_string(r.port);
    if (r.type != Type::chat) out += " " + std::to_string(r.size);
    if (!r.token.empty()) out += " " + r.token;
    return out;
}

}  // namespace nx::dcc
