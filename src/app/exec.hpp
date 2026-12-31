// SPDX-License-Identifier: MIT
#pragma once
// /exec: a program of the person's, its output in the tab it was started in.
// One at a time in each tab, as a jaal stream for as long as it runs.

#include <map>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <vector>

#include <jaal/jaal.hpp>

#include "../client/hub.hpp"
#include "../net/stream.hpp"

namespace nx::app {

/// The program, from any thread. It and what it starts are a process group.
class Program {
public:
    struct Output { std::vector<std::string> lines; bool ended = false; net::Unread unread = {}; };

    /// Runs it to its end, or until `stop`. Blocks.
    void run(const std::string& command, std::stop_token stop, const std::function<void(Output)>& say);
    void write(std::string text);                   ///< to its input
    void signal(int number);                        ///< nothing if it isn't running

private:
    std::mutex  mutex_;
    [[maybe_unused]] int  pid_ = 0;                 // these four aren't used on Windows
    [[maybe_unused]] bool started_ = false;
    [[maybe_unused]] int  ending_ = 0;              ///< the signal it was told to end with
    std::vector<int> signals_;                      ///< from before it was up
    [[maybe_unused]] int input_ = -1;
    std::string unsent_;                            ///< written before it was up, or faster than it reads
    struct Ahead { net::Waker room; net::Backlog lines{room}; };
    std::shared_ptr<Ahead> ahead_ = std::make_shared<Ahead>();
    void send_some();
};

struct Running {
    int                      number;
    std::string              command;
    bool                     to_channel;            ///< -o: said there, not shown
    std::shared_ptr<Program> program;
};
using Programs = std::map<client::Tab, Running>;

/// The command `name` is one of these: the answer is what to tell, if anything.
struct ExecAnswer { std::string text; };
[[nodiscard]] std::optional<ExecAnswer> exec_command(Programs& all, client::Tab tab, std::string_view name, std::string_view args);

}  // namespace nx::app

/// Its state is behind a mutex.
template <> inline constexpr bool jaal::sendable_opt_in<std::shared_ptr<nx::app::Program>> = true;
