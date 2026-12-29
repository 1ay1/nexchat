// SPDX-License-Identifier: MIT
#include "process.hpp"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <thread>

#include "../client/text.hpp"

#ifndef _WIN32
#include <cerrno>
#include <csignal>

#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../net/socket.hpp"

extern char** environ;
#endif

namespace nx::bouncer {

#ifdef _WIN32

// soju doesn't run there
std::string find_program(std::string_view) { return {}; }
Ran run(const Argv&, std::string_view, milliseconds) { return {}; }
std::expected<void, std::string> start_apart(const Argv&, const std::filesystem::path&) { return std::unexpected("soju doesn't run on Windows."); }
void stop_running(const Argv&) {}
bool answers(int, milliseconds) { return false; }
int free_port(bool) { return 0; }
std::expected<void, std::string> talk_lines(const std::filesystem::path&, std::string_view, milliseconds, More, void*) {
    return std::unexpected("soju doesn't run on Windows.");
}

#else

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr std::size_t most_output = 4 * 1024 * 1024;

int left(Clock::time_point end) {
    const auto ms = std::chrono::ceil<milliseconds>(end - Clock::now()).count();
    return ms > 0 ? static_cast<int>(ms) : 0;
}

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

/// The pid, or -1 and errno.
pid_t spawn(const Argv& argv, int in, int out, int err, short flags) {
    std::vector<char*> words;
    for (const auto& a : argv) words.push_back(const_cast<char*>(a.c_str()));
    words.push_back(nullptr);
    posix_spawn_file_actions_t files;
    posix_spawnattr_t how;
    posix_spawn_file_actions_init(&files);
    posix_spawnattr_init(&how);
    posix_spawn_file_actions_adddup2(&files, in, 0);
    posix_spawn_file_actions_adddup2(&files, out, 1);
    posix_spawn_file_actions_adddup2(&files, err, 2);
    sigset_t none, usual;
    sigemptyset(&none), sigemptyset(&usual);
    for (const int s : {SIGPIPE, SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGCHLD}) sigaddset(&usual, s);
    posix_spawnattr_setsigmask(&how, &none);
    posix_spawnattr_setsigdefault(&how, &usual);
    posix_spawnattr_setflags(&how, static_cast<short>(flags | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF));
    pid_t pid = -1;
    const int error = ::posix_spawnp(&pid, words[0], &files, &how, words.data(), environ);
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&how);
    if (error) errno = error;
    return error ? -1 : pid;
}

net::Fd dial(const sockaddr* to, socklen_t size, int family, Clock::time_point end) {
    net::Fd fd{::socket(family, SOCK_STREAM, 0)};
    if (fd.get() < 0) return {};
    net::sys::prepare(fd.get());
    if (::connect(fd.get(), to, size) == 0) return fd;
    if (errno != EINPROGRESS) return {};
    pollfd p{fd.get(), POLLOUT, 0};
    int error = ETIMEDOUT;
    socklen_t n = sizeof error;
    if (::poll(&p, 1, left(end)) > 0) ::getsockopt(fd.get(), SOL_SOCKET, SO_ERROR, &error, &n);
    if (error) return errno = error, net::Fd{};
    return fd;
}

}  // namespace

std::string find_program(std::string_view name) {
    const auto env = [](const char* n) { const char* v = std::getenv(n); return std::string{v ? v : ""}; };
    const auto folders = env("PATH") + ":" + env("NEXCHAT_SOJU_DIR");
    for (std::string_view rest = folders; !rest.empty();) {
        const auto folder = client::next_item(rest, ':');
        const auto path = fs::path{folder} / name;
        std::error_code ec;
        if (!folder.empty() && ::access(path.c_str(), X_OK) == 0 && fs::is_regular_file(path, ec)) return path.string();
    }
    return {};
}

Ran run(const Argv& argv, std::string_view input, milliseconds wait) {
    Ran out;
    Pipe in, said, errors;
    if (argv.empty() || argv[0].empty() || !in.open() || !said.open() || !errors.open()) return out;
    net::sys::no_sigpipe();
    const pid_t pid = spawn(argv, in.read.get(), said.write.get(), errors.write.get(), 0);
    if (pid < 0) return out.errors = net::system_error(errno), out;
    in.read = {}, said.write = {}, errors.write = {};
    ::fcntl(in.write.get(), F_SETFL, O_NONBLOCK);

    const auto end = Clock::now() + wait;
    bool open[2] = {true, true};
    while ((open[0] || open[1]) && left(end)) {
        if (input.empty()) in.write = {};
        pollfd p[3] = {{open[0] ? said.read.get() : -1, POLLIN, 0}, {open[1] ? errors.read.get() : -1, POLLIN, 0},
                       {input.empty() ? -1 : in.write.get(), POLLOUT, 0}};
        if (::poll(p, 3, left(end)) < 0 && errno != EINTR) break;
        for (int i = 0; i < 2; ++i) {
            if (!p[i].revents) continue;
            char some[4096];
            const auto n = ::read(p[i].fd, some, sizeof some);
            auto& to = i ? out.errors : out.output;
            if (n > 0 && to.size() < most_output) to.append(some, static_cast<std::size_t>(n));
            else if (n <= 0) open[i] = false;
        }
        if (p[2].revents) {
            const auto n = ::write(in.write.get(), input.data(), input.size());
            if (n > 0) input.remove_prefix(static_cast<std::size_t>(n));
            else if (errno != EAGAIN) input = {};
        }
    }
    // it has closed its output, so it's ending; one that isn't gets no longer
    int status = 0;
    pid_t gone = 0;
    while ((gone = ::waitpid(pid, &status, WNOHANG)) == 0 && left(end)) ::poll(nullptr, 0, 5);
    if (gone == 0) {
        ::kill(pid, SIGKILL);
        ::waitpid(pid, &status, 0);
        out.errors = "it took too long";
    } else if (gone == pid && WIFEXITED(status)) {
        out.status = WEXITSTATUS(status);
    }
    return out;
}

std::expected<void, std::string> start_apart(const Argv& argv, const fs::path& log) {
    const net::Fd nothing{::open("/dev/null", O_RDONLY | O_CLOEXEC)};
    const net::Fd to{::open(log.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600)};
    if (nothing.get() < 0 || to.get() < 0) return std::unexpected("can't write " + log.string() + ": " + net::system_error(errno));
    const pid_t pid = spawn(argv, nothing.get(), to.get(), to.get(), POSIX_SPAWN_SETSID);
    if (pid < 0) return std::unexpected("can't run " + argv[0] + ": " + net::system_error(errno));
    // or it stays a zombie when it ends before we do
    std::thread{[pid] { ::waitpid(pid, nullptr, 0); }}.detach();
    return {};
}

void stop_running(const Argv& argv) {
#ifdef __linux__
    std::string rest;   // what follows the program's own name
    for (std::size_t i = 1; i < argv.size(); ++i) rest.append(1, '\0').append(argv[i]);
    rest += '\0';
    const auto name = fs::path{argv[0]}.filename().string();
    std::error_code ec;
    for (fs::directory_iterator it{"/proc", ec}, end; !ec && it != end; it.increment(ec)) {
        const auto folder = it->path().filename().string();
        if (folder.find_first_not_of("0123456789") != folder.npos) continue;
        std::ifstream file{it->path() / "cmdline", std::ios::binary};
        const std::string line{std::istreambuf_iterator<char>{file}, {}};
        // kill() only reaches our own user's
        if (line.ends_with(rest) && fs::path{line.substr(0, line.size() - rest.size())}.filename() == name)
            ::kill(static_cast<pid_t>(std::atol(folder.c_str())), SIGTERM);
    }
#else
    std::string line;   // as pkill's pattern: nothing in it may mean something else
    for (std::size_t i = 0; i < argv.size(); ++i) {
        if (i) line += ' ';
        for (const char c : i ? argv[i] : fs::path{argv[0]}.filename().string()) {
            if (std::string_view{".[]()*+?{}|^$\\"}.contains(c)) line += '\\';
            line += c;
        }
    }
    (void)run({"pkill", "-f", line + "$"});
#endif
}

bool answers(int port, milliseconds wait) {
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<std::uint16_t>(port));
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return port > 0 && dial(reinterpret_cast<const sockaddr*>(&to), sizeof to, AF_INET, Clock::now() + wait).get() >= 0;
}

int free_port(bool everywhere) {
    const net::Fd fd{::socket(AF_INET, SOCK_STREAM, 0)};
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(everywhere ? INADDR_ANY : INADDR_LOOPBACK);
    socklen_t size = sizeof at;
    if (fd.get() < 0 || ::bind(fd.get(), reinterpret_cast<const sockaddr*>(&at), size) != 0 ||
        ::getsockname(fd.get(), reinterpret_cast<sockaddr*>(&at), &size) != 0)
        return 0;
    return ntohs(at.sin_port);
}

std::expected<void, std::string> talk_lines(const fs::path& socket, std::string_view text, milliseconds wait, More more, void* self) {
    const auto end = Clock::now() + wait;
    const auto name = socket.string();
    sockaddr_un to{};
    to.sun_family = AF_UNIX;
    if (name.size() >= sizeof to.sun_path) return std::unexpected("the config folder's name is too long for soju's socket");
    name.copy(to.sun_path, name.size());
    const auto fd = dial(reinterpret_cast<const sockaddr*>(&to), sizeof to, AF_UNIX, end);
    if (fd.get() < 0) return std::unexpected("can't reach soju: " + net::system_error(errno));
    net::sys::no_sigpipe();
    std::string got;
    while (left(end)) {
        pollfd p{fd.get(), static_cast<short>(text.empty() ? POLLIN : POLLIN | POLLOUT), 0};
        if (::poll(&p, 1, left(end)) <= 0) continue;
        if (p.revents & POLLOUT)
            if (const auto n = ::write(fd.get(), text.data(), text.size()); n > 0) text.remove_prefix(static_cast<std::size_t>(n));
        if (!(p.revents & (POLLIN | POLLHUP | POLLERR))) continue;
        char some[4096];
        const auto n = ::read(fd.get(), some, sizeof some);
        if (n < 0 && net::sys::would_block(errno)) continue;
        if (n <= 0) return std::unexpected("soju hung up");
        got.append(some, static_cast<std::size_t>(n));
        for (std::size_t at; (at = got.find('\n')) != got.npos; got.erase(0, at + 1)) {
            auto line = std::string_view{got}.substr(0, at);
            if (line.ends_with('\r')) line.remove_suffix(1);
            if (more(self, line)) return {};
        }
        if (got.size() > most_output) return std::unexpected("soju said too much");
    }
    return std::unexpected("soju doesn't answer");
}

#endif

}  // namespace nx::bouncer
