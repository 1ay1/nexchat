// SPDX-License-Identifier: MIT
#pragma once
// What's set for one channel or private chat only, over the preferences:
// /chanopt, and chanopt.conf.

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace nx::app {

class TabOptions {
public:
    enum Option : std::uint8_t { alert_balloon, alert_beep, alert_taskbar, alert_tray, hide_joins, logging, scrollback, strip, count };
    static constexpr std::array<std::string_view, count> names{"alert_balloon", "alert_beep", "alert_taskbar", "alert_tray",
                                                               "text_hidejoinpart", "text_logging", "text_scrollback", "text_strip"};

    void load(std::string_view text);
    [[nodiscard]] std::string text() const;

    /// Nothing: as the preferences have it.
    [[nodiscard]] std::optional<bool> get(std::string_view network, std::string_view tab, Option o) const;
    void set(std::string_view network, std::string_view tab, Option o, std::optional<bool> on);
    [[nodiscard]] bool any(std::string_view network, std::string_view tab) const { return tabs_.contains(key(network, tab)); }

private:
    struct Tab {
        std::string network, name;
        std::array<std::optional<bool>, count> on;
        std::map<std::string, std::string> unknown;
    };
    static std::pair<std::string, std::string> key(std::string_view network, std::string_view tab);
    std::map<std::pair<std::string, std::string>, Tab> tabs_;
};

}  // namespace nx::app
