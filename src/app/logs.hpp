// SPDX-License-Identifier: MIT
#pragma once
// What was said, kept: logs to read, and scrollback, which a tab shows again
// when it's opened. docs/logging.md. Only paths, lines and jobs in here; a
// job is run in a task (Core), one batch after another.

#include <string>
#include <string_view>
#include <vector>

#include "../client/hub.hpp"
#include "prefs.hpp"

namespace nx::app {

/// Something a tab showed.
struct Shown {
    client::Tab  tab;
    client::Time at;
    std::string  text;                  ///< with colours, and a tab after the left column
    bool         fetched = false;       ///< from the server's history: the log may have it already
};

struct Old { client::Time at; std::string text; };

struct LogJob {
    std::string path, text;             ///< to add. With `recall` it's read instead:
    bool        recall = false;
    client::Tab tab{};
    std::size_t most = 0;               ///< lines to keep of it
};

/// As a file or folder is called: "Libera.Chat" is "libera.chat", "a/b" is "a_b".
[[nodiscard]] std::string file_name(std::string_view name);
/// Below the config folder: "scrollback/libera.chat/#nexchat.txt"
[[nodiscard]] std::string scrollback_path(std::string_view network, std::string_view tab);
/// From irc_logmask, today's.
[[nodiscard]] std::string log_path(std::string_view mask, std::string_view network, std::string_view server,
                                   std::string_view tab, client::Time now);

[[nodiscard]] std::string scrollback_line(const Shown& s);
[[nodiscard]] std::string log_line(const Shown& s, const Prefs& prefs);
/// strftime, here.
[[nodiscard]] std::string time_text(const std::string& format, client::Time t);

/// These touch the disk. "" or why it couldn't.
[[nodiscard]] std::string append(const std::string& path, std::string_view text);
/// The lines of a scrollback file. One that's too long is cut to `most`.
[[nodiscard]] std::vector<Old> recall(const std::string& path, std::size_t most);
/// When the last line in each scrollback file was, by its path below `dir`.
[[nodiscard]] client::ByName<client::Time> last_lines(const std::string& dir);

}  // namespace nx::app
