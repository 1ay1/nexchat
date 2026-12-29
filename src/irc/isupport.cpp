// SPDX-License-Identifier: MIT
#include "isupport.hpp"

#include <algorithm>
#include <charconv>

namespace nx::irc {
namespace {

int hex(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/// Values escape what a token can't hold as \xHH (NETWORK=My\x20Net).
std::string unescape(std::string_view v) {
    std::string out;
    out.reserve(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v.substr(i).starts_with("\\x") && i + 3 < v.size()) {
            const int hi = hex(v[i + 2]), lo = hex(v[i + 3]);
            if (hi >= 0 && lo >= 0) {
                out += static_cast<char>(hi * 16 + lo);
                i += 3;
                continue;
            }
        }
        out += v[i];
    }
    return out;
}

}  // namespace

std::string fold(std::string_view s, CaseMapping m) {
    std::string out{s};
    for (char& c : out) c = fold(c, m);
    return out;
}

bool same_name(std::string_view a, std::string_view b, CaseMapping m) noexcept {
    return std::ranges::equal(a, b, [m](char x, char y) { return fold(x, m) == fold(y, m); });
}

ISupport::ISupport() { derive(); }

std::optional<std::string_view> ISupport::get(std::string_view key) const {
    const auto it = tokens_.find(key);
    if (it == tokens_.end()) return std::nullopt;
    return it->second;
}

int ISupport::number(std::string_view key, int fallback) const {
    const auto v = get(key).value_or("");
    int n = 0;
    const auto [end, ec] = std::from_chars(v.data(), v.data() + v.size(), n);
    return ec == std::errc{} && end == v.data() + v.size() ? n : fallback;
}

void ISupport::apply(const Message& m) {
    const auto all = m.params();
    if (all.size() < 3) return;   // our nick, tokens, "are supported by this server"
    for (const auto token : all.subspan(1, all.size() - 2)) {
        if (token.starts_with('-')) {
            if (const auto it = tokens_.find(token.substr(1)); it != tokens_.end()) tokens_.erase(it);
            continue;
        }
        const auto eq = token.find('=');
        const auto key = token.substr(0, eq);
        if (key.empty() || (tokens_.size() >= 1000 && !tokens_.contains(key))) continue;   // no server has as many
        tokens_.insert_or_assign(std::string{key},
                                 eq == token.npos ? std::string{} : unescape(token.substr(eq + 1)));
    }
    derive();
}

void ISupport::derive() {
    const auto mapping = get("CASEMAPPING").value_or("rfc1459");
    casemapping_ = mapping == "ascii"            ? CaseMapping::ascii
                 : mapping == "rfc1459-strict"   ? CaseMapping::rfc1459_strict
                 : mapping == "strict-rfc1459"   ? CaseMapping::rfc1459_strict
                                                 : CaseMapping::rfc1459;
    chantypes_ = get("CHANTYPES").value_or("#&");

    // (ov)@+ ; there and empty means the server has no member prefixes
    const auto prefix = get("PREFIX").value_or("(ov)@+");
    const auto close = prefix.find(')');
    prefix_modes_.clear();
    prefix_symbols_.clear();
    if (prefix.starts_with('(') && close != prefix.npos && prefix.size() - close == close) {
        prefix_modes_ = prefix.substr(1, close - 1);
        prefix_symbols_ = prefix.substr(close + 1);
    }

    auto modes = get("CHANMODES").value_or("b,k,l,imnpst");
    for (auto& kind : chanmodes_) {
        kind = modes.substr(0, modes.find(','));
        modes.remove_prefix(std::min(kind.size() + 1, modes.size()));
    }
}

bool ISupport::takes_arg(char mode, bool adding) const noexcept {
    return prefix_modes_.contains(mode) || chanmodes_[0].contains(mode) || chanmodes_[1].contains(mode)
        || (adding && chanmodes_[2].contains(mode));
}

std::vector<ModeChange> ISupport::parse_modes(std::string_view modes,
                                              std::span<const std::string_view> args) const {
    std::vector<ModeChange> out;
    bool adding = true;
    for (const char c : modes) {
        if (c == '+' || c == '-') {
            adding = c == '+';
            continue;
        }
        ModeChange change{adding, c, {}};
        if (takes_arg(c, adding) && !args.empty()) {
            change.arg = args.front();
            args = args.subspan(1);
        }
        out.push_back(change);
    }
    return out;
}

}  // namespace nx::irc
