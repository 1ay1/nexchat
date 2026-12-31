// SPDX-License-Identifier: MIT
// Windows, macOS, and a build without D-Bus.
#include "keyring.hpp"

namespace nx::keyring {

static constexpr const char* why = "this nexchat can't use a keyring";

std::expected<std::map<std::string, std::string>, std::string> find(std::span<const std::string>, std::stop_token, std::stop_token) { return std::unexpected(why); }
std::expected<void, std::string> keep(std::span<const Secret>, std::stop_token, std::stop_token) { return std::unexpected(why); }
void forget(std::span<const std::string>, std::stop_token) {}

}  // namespace nx::keyring
