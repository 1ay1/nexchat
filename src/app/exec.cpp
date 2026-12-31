// SPDX-License-Identifier: MIT
#include "exec.hpp"

#include "../client/text.hpp"

#ifndef _WIN32
#include <cerrno>
#include <csignal>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../net/socket.hpp"

extern char** environ;
#endif

namespace nx::app {

#ifdef _WIN32

// the exec plugin has /exec there (plugins/exec)
void Program::run(const std::string&, std::stop_token, const std::function<void(Output)>&) {}
void Program::write(std::string) {}
void Program::signal(int) {}
void Program::send_some() {}
std::optional<ExecAnswer> exec_command(Programs&, client::Tab, std::string_view, std::string_view) { return {}; }

#else

namespace {

constexpr std::size_t longest_line = 4096;

struct Pipe {
    net::Fd read, write;
    bool open() {
        int ends[2];
        if (::pipe(ends) != 0) return false;
        for (const int fd : ends) ::fcntl(fd, F_SETFD, FD_CLOEXEC);
        read = net::Fd{ends[0]}, write = net::Fd{ends[1]};
        return true;
    }
};

pid_t start(const std::string& command, int input, int output) {
    posix_spawn_file_actions_t files;
    posix_spawnattr_t how;
    posix_spawn_file_actions_init(&files);
    posix_spawnattr_init(&how);
    posix_spawn_file_actions_adddup2(&files, input, 0);
    posix_spawn_file_actions_adddup2(&files, output, 1);
    posix_spawn_file_actions_adddup2(&files, output, 2);
    sigset_t none, usual;
    sigemptyset(&none), sigemptyset(&usual);
    for (const int s : {SIGPIPE, SIGINT, SIGQUIT, SIGTERM, SIGCHLD}) sigaddset(&usual, s);
    posix_spawnattr_setsigmask(&how, &none);
    posix_spawnattr_setsigdefault(&how, &usual);
    posix_spawnattr_setflags(&how, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    const char* argv[] = {"sh", "-c", command.c_str(), nullptr};
    pid_t pid = 0;
    const int error = ::posix_spawn(&pid, "/bin/sh", &files, &how, const_cast<char**>(argv), environ);
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&how);
    if (error) errno = error;
    return error ? -1 : pid;
}

}  // namespace

void Program::run(const std::string& command, std::stop_token stop, const std::function<void(Output)>& say) {
    Pipe in, out;
    if (!in.open() || !out.open()) return say({{"Can't run it: " + net::system_error(errno)}, true});
    ::fcntl(in.write.get(), F_SETFL, O_NONBLOCK);
    ::fcntl(out.read.get(), F_SETFL, O_NONBLOCK);
    const pid_t pid = start(command, in.read.get(), out.write.get());
    if (pid < 0) return say({{"Can't run it: " + net::system_error(errno)}, true});
    in.read = {}, out.write = {};
    {
        const std::scoped_lock lock{mutex_};
        pid_ = pid;
        input_ = in.write.get();
        started_ = true;
        for (const int number : std::exchange(signals_, {})) ::kill(-pid, number);
        send_some();
    }

    std::string rest;
    int status = 0;
    bool over = false;
    while (!over && !stop.stop_requested()) {
        // too much of it isn't shown yet: it waits, with its pipe full
        const bool ahead = ahead_->lines.full();
        pollfd p{ahead ? ahead_->room.fd() : out.read.get(), POLLIN, 0};
        (void)::poll(&p, 1, 100);   // no longer: it may end while a program it started has its output
        if (ahead) {
            ahead_->room.drain();
            const std::scoped_lock lock{mutex_};
            send_some();
            continue;
        }
        Output output;
        char some[16 * 1024];
        ssize_t n = 0;
        for (int i = 0; i < 16 && (n = ::read(out.read.get(), some, sizeof some)) > 0; ++i) {
            rest.append(some, static_cast<std::size_t>(n));
            std::size_t end;
            while ((end = rest.find('\n')) != rest.npos || rest.size() > longest_line) {
                auto line = rest.substr(0, std::min(end, longest_line));
                rest.erase(0, std::min(line.size() + (end <= longest_line), rest.size()));
                if (line.ends_with('\r')) line.pop_back();
                output.lines.push_back(client::to_utf8(line));
            }
        }
        {
            const std::scoped_lock lock{mutex_};
            send_some();
            // under the lock: signal() mustn't hit another that has its number by now
            siginfo_t gone{};
            if (n <= 0 && ::waitid(P_PID, static_cast<id_t>(pid), &gone, WEXITED | WNOHANG | WNOWAIT) == 0 && gone.si_pid == pid) {
                // one it was just starting can have missed the signal: bash holds
                // SIGTERM back as it forks. The group is there until sh is waited for
                if (ending_) ::kill(-pid, ending_);
                ::waitpid(pid, &status, 0);
                over = true, pid_ = 0;
            }
        }
        if (over && !rest.empty()) output.lines.push_back(client::to_utf8(rest));
        output.ended = over;
        output.unread = {std::shared_ptr<net::Backlog>{ahead_, &ahead_->lines}, output.lines.size()};
        if (over || !output.lines.empty()) say(std::move(output));
    }
    const std::scoped_lock lock{mutex_};
    input_ = -1;
    if (std::exchange(pid_, 0) != 0) {
        ::kill(-pid, SIGKILL);
        ::waitpid(pid, &status, 0);
    }
}

void Program::send_some() {
    while (input_ >= 0 && !unsent_.empty()) {
        const auto n = ::write(input_, unsent_.data(), unsent_.size());
        if (n <= 0) break;
        unsent_.erase(0, static_cast<std::size_t>(n));
    }
}

void Program::write(std::string text) {
    const std::scoped_lock lock{mutex_};
    if (unsent_.size() < 1024 * 1024) unsent_ += text;
    send_some();
}

void Program::signal(int number) {
    const std::scoped_lock lock{mutex_};
    if (number == SIGTERM || number == SIGKILL) ending_ = number;
    if (!started_) signals_.push_back(number);
    else if (pid_ > 0) ::kill(-pid_, number);
}

std::optional<ExecAnswer> exec_command(Programs& all, client::Tab tab, std::string_view name, std::string_view args) {
    if (!name.starts_with("exec")) return {};
    const auto it = all.find(tab);
    if (name == "exec") {
        bool to_channel = false;
        while (args.starts_with('-')) {
            const auto flag = client::next_word(args);
            if (flag == "-o") to_channel = true;
            if (flag == "--") break;
        }
        if (args.empty()) return ExecAnswer{"Usage: /exec [-o] <command>"};
        if (it != all.end()) return ExecAnswer{"\"" + it->second.command + "\" still runs here: /execkill stops it"};
        static int number = 0;
        all[tab] = {++number, std::string{args}, to_channel, std::make_shared<Program>()};
        return ExecAnswer{};
    }
    if (name != "execkill" && name != "execstop" && name != "execcont" && name != "execwrite") return {};
    if (it == all.end()) return ExecAnswer{"Nothing runs here: /exec starts something"};
    auto& program = *it->second.program;
    if (name == "execkill") program.signal(SIGCONT), program.signal(args == "-9" ? SIGKILL : SIGTERM);
    if (name == "execstop") program.signal(SIGSTOP);
    if (name == "execcont") program.signal(SIGCONT);
    if (name != "execwrite") return ExecAnswer{};
    bool quiet = false;
    while (args.starts_with('-')) {
        auto rest = args;
        const auto flag = client::next_word(rest);
        if (flag != "-q" && flag != "--") break;
        quiet |= flag == "-q";
        args = rest;
        if (flag == "--") break;
    }
    program.write(std::string{args} + "\n");
    return ExecAnswer{quiet ? "" : std::string{args}};
}

#endif

}  // namespace nx::app
