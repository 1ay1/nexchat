// SPDX-License-Identifier: MIT
#pragma once
// Who may step in before Core does something: the plugins (../plugin). They
// run on the program's thread, in the middle of its update, so what one does
// has happened when the next line of it runs.

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#include "core.hpp"

namespace nx::app {

/// Waits, on a thread of its own, for what the plugins are waiting for: a
/// moment, or something to read.
class Alarm {
public:
    using Clock = std::chrono::steady_clock;
    struct Fd { int fd; short events; bool operator==(const Fd&) const = default; };

    Alarm();
    ~Alarm();
    Alarm(const Alarm&) = delete;
    Alarm& operator=(const Alarm&) = delete;

    /// What to wait for now; it rings once, and again after the next set().
    void set(std::optional<Clock::time_point> when, std::vector<Fd> fds);
    void wait(std::stop_token stop, const std::function<void()>& ring);

private:
    void wake();
    std::mutex                       mutex_;
    std::condition_variable_any      changed_;
    std::optional<Clock::time_point> when_;
    std::vector<Fd>                  fds_;
    bool                             set_ = false;
    unsigned                         version_ = 0;
    [[maybe_unused]] int             pipe_[2] = {-1, -1};   // not used on Windows
};

struct Hooks {
    virtual ~Hooks() = default;
    /// Is there anyone to ask about lines? If not they needn't come one by one.
    [[nodiscard]] virtual bool listening() const = 0;
    /// A line from the server. True: it was eaten, and never came.
    virtual bool line(Core::Model& m, client::NetId net, const std::string& raw) = 0;
    /// A line for /recv. If it's the one they're being asked about in other
    /// words (decrypted, say), it keeps that one's tags.
    [[nodiscard]] virtual std::string said_again(std::string_view line) const = 0;
    /// Something typed, or a command. True: it's dealt with.
    virtual bool typed(Core::Model& m, client::Tab tab, const std::string& text) = 0;
    /// The alarm rang.
    virtual void due(Core::Model& m) = 0;
    /// Nothing when there's nothing to wait for.
    [[nodiscard]] virtual std::shared_ptr<Alarm> alarm() const = 0;
};

}  // namespace nx::app

/// Its state is behind a mutex.
template <> inline constexpr bool jaal::sendable_opt_in<std::shared_ptr<nx::app::Alarm>> = true;
