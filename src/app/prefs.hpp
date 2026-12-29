// SPDX-License-Identifier: MIT
#pragma once
// The preferences: what there is, and what each is until the person says
// otherwise. Only values in here: Core reads and writes the file.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "../store/store.hpp"

namespace nx::app {

struct Setting {
    enum class Kind : std::uint8_t { yes_no, number, text };
    std::string_view name;
    Kind             kind;
    int              number;                    ///< until it's set
    std::string_view text;
};

/// Sorted by name.
[[nodiscard]] std::span<const Setting> settings();
[[nodiscard]] const Setting* find_setting(std::string_view name);

class Prefs {
public:
    Prefs() = default;
    /// `user`: the login name, to be known by until a nick is chosen.
    Prefs(store::Conf conf, std::string_view user, std::string_view home);

    [[nodiscard]] int         number(std::string_view name) const;
    [[nodiscard]] bool        on(std::string_view name) const { return number(name) != 0; }
    [[nodiscard]] std::string text(std::string_view name) const;
    /// false when there's no such setting, or it can't be that.
    bool set(std::string_view name, std::string_view value);

    /// hexchat.conf: what was set, and what we don't know in it.
    [[nodiscard]] const store::Conf& conf() const noexcept { return conf_; }

private:
    store::Conf conf_;
};

}  // namespace nx::app
