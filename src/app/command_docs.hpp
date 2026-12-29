// SPDX-License-Identifier: MIT
#pragma once
// Every command there is, for the "/" list and completion: docs/commands.md,
// a line each.

#include <span>
#include <string_view>

namespace nx::app {

struct CommandDoc {
    std::string_view name, usage, what, example;
    bool             common = false;             ///< first in the list, before anything's typed
};

/// Sorted by name.
[[nodiscard]] std::span<const CommandDoc> command_docs();
[[nodiscard]] const CommandDoc* command_doc(std::string_view name);

}  // namespace nx::app
