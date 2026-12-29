// SPDX-License-Identifier: MIT
#pragma once
// nx::client::Encoding — for the networks that still don't write UTF-8. What
// comes in is taken for UTF-8 whenever it is that: most of it is, everywhere.

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace nx::client {

class Encoding {
public:
    /// UTF-8.
    Encoding() = default;
    /// By its usual name: "CP1251", "ISO-8859-2 (Central Europe)". Nothing if
    /// the system doesn't know it.
    [[nodiscard]] static std::optional<Encoding> named(std::string_view name);

    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] std::string decode(std::string_view bytes) const;
    /// What it has no letter for is "?".
    [[nodiscard]] std::string encode(std::string_view utf8) const;

private:
    struct Tables;
    std::string                   name_ = "UTF-8";
    std::shared_ptr<const Tables> tables_;          ///< none for UTF-8
};

}  // namespace nx::client
