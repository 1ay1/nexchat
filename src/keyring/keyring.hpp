// SPDX-License-Identifier: MIT
#pragma once
// nx::keyring — passwords where the system keeps them: GNOME Keyring, KWallet,
// KeePassXC, whatever answers to org.freedesktop.secrets on the session bus.
// All of it waits, for the person too (a keyring that's locked asks for its
// password): call it from a task. Once `leaving` is asked to stop nobody is
// asked anything any more, but a keyring that's open still does what it's told.
// A system without one says so in the error.

#include <expected>
#include <map>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

namespace nx::keyring {

struct Secret {
    std::string id;                 ///< new_id()'s
    std::string label;              ///< for the person, in the keyring's own window
    std::string text;
};

/// Nobody else's, ever.
[[nodiscard]] std::string new_id();

/// What it has of `ids`: id -> text. One it doesn't have isn't in there.
[[nodiscard]] std::expected<std::map<std::string, std::string>, std::string> find(std::span<const std::string> ids, std::stop_token stop,
                                                                                  std::stop_token leaving = {});
/// All of them, and read back to be sure; in place of what those ids had.
[[nodiscard]] std::expected<void, std::string> keep(std::span<const Secret> secrets, std::stop_token stop, std::stop_token leaving = {});
void forget(std::span<const std::string> ids, std::stop_token stop);

}  // namespace nx::keyring
