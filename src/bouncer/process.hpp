// SPDX-License-Identifier: MIT
#pragma once
// nx::bouncer — programs run and asked, with an end to the waiting.

#include <chrono>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace nx::bouncer {

using Argv = std::vector<std::string>;
using std::chrono::milliseconds;

/// On PATH, or in $NEXCHAT_SOJU_DIR (the tests'); "" if it's nowhere.
[[nodiscard]] std::string find_program(std::string_view name);

struct Ran {
    int         status = -1;     ///< -1: not started, killed, or out of time
    std::string output, errors;
    [[nodiscard]] bool ok() const noexcept { return status == 0; }
};
[[nodiscard]] Ran run(const Argv& argv, std::string_view input = {}, milliseconds wait = std::chrono::seconds{20});

/// In a session of its own, so it stays when we end; what it says goes to `log`.
[[nodiscard]] std::expected<void, std::string> start_apart(const Argv& argv, const std::filesystem::path& log);
/// The ones of ours running with exactly these arguments (whatever the program's folder).
void stop_running(const Argv& argv);

/// Something answers on this port of this computer.
[[nodiscard]] bool answers(int port, milliseconds wait = std::chrono::seconds{1});
/// One nobody has: on loopback, or on every address.
[[nodiscard]] int free_port(bool everywhere);

/// A connection to a unix socket: `text` sent, then lines read until `line`
/// says that was the last (true). Why not, if it didn't get there.
template <class F>
[[nodiscard]] std::expected<void, std::string> talk(const std::filesystem::path& socket, std::string_view text, milliseconds wait, F line);

/// How talk() does it: everything read so far is passed on, true ends it.
using More = bool (*)(void* self, std::string_view line);
[[nodiscard]] std::expected<void, std::string> talk_lines(const std::filesystem::path& socket, std::string_view text, milliseconds wait, More more, void* self);

template <class F>
std::expected<void, std::string> talk(const std::filesystem::path& socket, std::string_view text, milliseconds wait, F line) {
    return talk_lines(socket, text, wait, [](void* self, std::string_view l) { return (*static_cast<F*>(self))(l); }, &line);
}

}  // namespace nx::bouncer
