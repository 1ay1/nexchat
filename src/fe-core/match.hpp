// SPDX-License-Identifier: MIT
#pragma once
// nx::match_score — how well a name answers a few letters typed, for the lists
// where you pick by typing: the terminal's (switcher.cpp) and the window's
// (goto.cpp).

#include <cctype>
#include <cstddef>
#include <string_view>

namespace nx {

/// 0: it doesn't. The letters come in order, not always together; a prefix
/// beats a word's start beats scattered.
[[nodiscard]] inline int match_score(std::string_view name, std::string_view query) {
    if (query.empty()) return 1;
    const auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    // Strip the channel sigils for matching: "nex" should find "#nexchat".
    std::size_t base = 0;
    while (base < name.size() && (name[base] == '#' || name[base] == '&')) ++base;
    if (query[0] == '#' || query[0] == '&') base = 0;

    int s = 0, run = 0;
    std::size_t qi = 0;
    for (std::size_t i = base; i < name.size() && qi < query.size(); ++i) {
        if (lower(name[i]) != lower(query[qi])) { run = 0; continue; }
        const bool word_start = i == base || !std::isalnum(static_cast<unsigned char>(name[i - 1]));
        s += 1 + run * 2 + (word_start ? 3 : 0) + (i == base + qi ? 4 : 0);   // contiguous prefix wins
        ++run;
        ++qi;
    }
    if (qi < query.size()) return 0;
    return s + (name.size() - base == query.size() ? 10 : 0);   // an exact name wins outright
}

}  // namespace nx
