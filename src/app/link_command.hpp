// SPDX-License-Identifier: MIT
#pragma once
// The programs in urlhandlers.conf: what to run for a link.

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace nx::app {

/// The program and its arguments, with `url` for each %s (last, if there's
/// none). Quotes and \ keep words together as in a shell, but there is none:
/// whatever is in the link, it's part of one argument. Else why not.
[[nodiscard]] std::expected<std::vector<std::string>, std::string> link_command(std::string_view command, std::string_view url);

}  // namespace nx::app
