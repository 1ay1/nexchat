// SPDX-License-Identifier: MIT
#include "tab_options.hpp"

#include <algorithm>

#include "../client/text.hpp"

namespace nx::app {

std::pair<std::string, std::string> TabOptions::key(std::string_view network, std::string_view tab) {
    return {irc::fold(network, irc::CaseMapping::ascii), irc::fold(tab, irc::CaseMapping::rfc1459)};
}

void TabOptions::load(std::string_view text) {
    std::string network;
    Tab* tab = nullptr;
    while (!text.empty()) {
        auto line = client::next_item(text, '\n');
        if (line.ends_with('\r')) line.remove_suffix(1);
        const auto eq = line.find(" = ");
        if (eq == line.npos) continue;
        const auto name = line.substr(0, eq), value = line.substr(eq + 3);
        if (name == "network") {
            network = value;
            tab = nullptr;
        } else if (name == "channel") {
            tab = &tabs_[key(network, value)];
            tab->network = network, tab->name = value;
        } else if (tab) {
            const auto it = std::ranges::find(names, name);
            if (it == names.end()) tab->unknown[std::string{name}] = value;
            else if (value == "0" || value == "1") tab->on[static_cast<std::size_t>(it - names.begin())] = value == "1";
        }
    }
}

std::string TabOptions::text() const {
    std::string out;
    for (const auto& [k, tab] : tabs_) {
        out += (out.empty() ? "" : "\n") + std::string{"network = "} + tab.network + "\nchannel = " + tab.name + "\n";
        for (std::size_t i = 0; i < count; ++i)
            if (tab.on[i]) out += std::string{names[i]} + (*tab.on[i] ? " = 1\n" : " = 0\n");
        for (const auto& [name, value] : tab.unknown) out += name + " = " + value + "\n";
    }
    return out;
}

std::optional<bool> TabOptions::get(std::string_view network, std::string_view tab, Option o) const {
    if (tabs_.empty()) return {};
    const auto it = tabs_.find(key(network, tab));
    return it == tabs_.end() ? std::nullopt : it->second.on[o];
}

void TabOptions::set(std::string_view network, std::string_view tab, Option o, std::optional<bool> on) {
    const auto k = key(network, tab);
    auto& t = tabs_[k];
    t.network = network, t.name = tab;
    t.on[o] = on;
    if (t.unknown.empty() && std::ranges::none_of(t.on, [](const auto& x) { return x.has_value(); })) tabs_.erase(k);
}

}  // namespace nx::app
