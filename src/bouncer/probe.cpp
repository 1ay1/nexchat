// SPDX-License-Identifier: MIT
#include "probe.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <future>

#include "../client/text.hpp"
#include "../net/transport.hpp"
#include "process.hpp"

namespace nx::bouncer {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using net::Io;

constexpr std::size_t longest_line = 16 * 1024;
constexpr const char* too_late = "No answer within 15 seconds.";
constexpr const char* hung_up = "The connection was closed without an answer.";

std::string why_not_trusted(std::string_view problem) {
    if (problem.empty()) return {};
    if (problem.contains("mismatch")) return "its certificate is for a different name than this address";
    if (problem.contains("expired") || problem.contains("not yet valid")) return "its certificate has expired";
    return "its certificate is self-signed or from an authority your system doesn't know";
}

/// One connection: CAP LS, the login, and what comes of it.
struct Session {
    const Where&      at;
    Clock::time_point until = Clock::now() + 15s;
    net::Transport    wire{net::Fd{}};
    Probed            out{};
    bool              done = false;
    bool              look_only = false;   ///< a certificate nobody vouched for: no login
    bool              soju = false, znc = false, persist = false;

    void finish(std::string kind, std::string error) {
        if (std::exchange(done, true)) return;
        out.kind = std::move(kind), out.error = std::move(error);
    }
    [[nodiscard]] std::string kind() const { return soju ? "soju" : znc ? "znc" : persist ? "persist" : ""; }

    bool wait(short events) const {
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now()).count();
        if (left <= 0) return false;
        pollfd p = net::sys::wants(wire.fd(), events);
        return net::sys::poll(&p, 1, static_cast<int>(left)) > 0;
    }
    /// It can go on; false when it's over, and why is said.
    bool go_on(const Io& io, const char* closed) {
        if (io.state == Io::State::closed) return finish("", closed), false;
        if (io.state == Io::State::failed) {
            const std::string_view e = io.error;
            const bool plain = e.contains("wrong version number") || e.contains("packet length too long") || e.contains("http request");
            finish("", plain ? "It doesn't speak TLS on that port. Write irc:// in front of the address for a plain-text connection." : io.error);
            return false;
        }
        if (!wait(io.state == Io::State::wants_write ? POLLOUT : POLLIN)) return finish("", too_late), false;
        return true;
    }

    bool connect() {
        const auto to = net::look_up(at.host, static_cast<unsigned short>(at.port));
        if (!to) return finish("", to.error()), false;
        std::string why = "no address";
        for (const auto& a : *to) {
            auto fd = net::start_connect(a, nullptr);
            if (!fd) { why = fd.error(); continue; }
            wire = net::Transport{std::move(*fd)};
            if (!wait(POLLOUT)) return finish("", too_late), false;
            const int error = net::connect_error(wire.fd());
            if (!error) return true;
            why = net::system_error(error);
        }
        return finish("", "Couldn't connect: " + why), false;
    }
    bool encrypt() {
        net::TlsOptions any;
        any.accept_invalid = true;   // looked at, and judged below
        if (const auto on = wire.start_tls(at.host, any); !on) return finish("", on.error()), false;
        for (;;) {
            const auto io = wire.handshake();
            if (io.state == Io::State::ok) break;
            if (!go_on(io, "The connection was closed during the TLS handshake.")) return false;
        }
        out.cert_why = why_not_trusted(wire.info().problem);
        return true;
    }
    void say(std::string line) {
        line += "\r\n";
        for (std::string_view rest = line; !rest.empty() && !done;) {
            const auto io = wire.write(rest);
            if (io.state == Io::State::ok) rest.remove_prefix(io.count);
            else if (!go_on(io, hung_up)) return;
        }
    }

    /// CAP LS is all we get. A bouncer waits for the person's word on its
    /// certificate; anything else can be told without logging in.
    void looked() {
        say("QUIT");
        done = false;   // as below
        out.need_trust = soju || znc;
        finish(out.need_trust ? "" : persist ? "persist" : "plain", "");
    }
    void heard(std::string_view line) {
        if (line.starts_with('@')) (void)client::next_word(line);
        const auto all = line;
        const auto from = client::next_word(line);
        if (from == "ERROR") return finish("", std::string{all.substr(all.contains(':') ? all.find(':') + 1 : 0)});
        if (from == "PING") return say("PONG " + std::string{line});
        const auto verb = client::next_word(line);
        if (verb == "CAP") {
            (void)client::next_word(line);
            // ZNC answers CAP itself; the others say it in the list
            if (irc::same_name(from, ":irc.znc.in", irc::CaseMapping::ascii)) znc = true;
            if (line.contains("soju.im/bouncer-networks")) soju = true;
            if (line.contains("draft/persistence")) persist = true;
            if (look_only && !line.starts_with("LS * ")) looked();   // that one has more lines coming
        } else if (look_only && (verb == "421" || verb == "451")) {
            looked();   // it doesn't know CAP: no bouncer we can tell
        } else if (verb == "001") {
            say("QUIT");
            done = false;   // the goodbye may fail: we know what we came for
            finish(kind().empty() ? "plain" : kind(), "");
        } else if (verb == "464" || verb == "904") {
            finish("", "The user name or password is wrong.");
        }
    }

    Probed run() {
        if (connect() && (!at.tls || encrypt())) {
            look_only = !out.cert_why.empty() && !at.trust && !at.password.empty();
            say("CAP LS 302");
            if (!look_only) {
                if (!at.password.empty()) say("PASS " + at.password);
                say("NICK nxcheck");
                say("USER " + (at.user.empty() ? "nexchat" : at.user) + " 0 * :nexchat");
                say("CAP END");
            }
        }
        std::string got;
        std::array<char, 4096> some;
        while (!done) {
            const auto io = wire.read(some);
            if (io.state != Io::State::ok) {
                if (go_on(io, hung_up)) continue;
                break;
            }
            got.append(some.data(), io.count);
            for (std::size_t end; !done && (end = got.find('\n')) != got.npos; got.erase(0, end + 1)) {
                auto line = got.substr(0, end);
                if (line.ends_with('\r')) line.pop_back();
                heard(client::to_utf8(line));
            }
            if (got.size() > longest_line) finish("", "That isn't an IRC server.");
            if (Clock::now() > until) finish("", too_late);   // it may never stop talking
        }
        out.seen = kind();
        return std::move(out);
    }
};

// ── what this computer has ──────────────────────────────────────────────

std::string trimmed(std::string s) {
    s.erase(s.find_last_not_of(" \t\r\n") + 1);
    return s;
}
std::string says(Argv argv) {
    argv[0] = find_program(argv[0]);
    return argv[0].empty() ? "" : trimmed(run(argv, {}, 5s).output);
}

/// The package's, from whatever package manager there is.
std::string version_of(const std::string& package) {
    std::string v;
    if (!find_program("pacman").empty()) {
        v = says({"pacman", "-Q", package});
        v = v.contains(' ') ? v.substr(v.find(' ') + 1) : "";
    } else if (!find_program("dpkg-query").empty()) {
        v = says({"dpkg-query", "-W", "-f=${Version}", package});
    } else if (!find_program("rpm").empty()) {
        v = says({"rpm", "-q", "--qf", "%{VERSION}", package});
    }
    if (v.contains("not installed") || v.contains("was not found")) return {};
    return v.substr(0, v.rfind('-'));   // "0.11.1-1": without the package's own number
}

/// Why the system's own service stopped: the last line that's soju's, not systemd's.
std::string why_failed(const std::string& unit) {
    if (!says({"systemctl", "show", unit, "-p", "LoadState,ActiveState"}).contains("ActiveState=failed")) return {};
    const auto log = says({"journalctl", "-u", unit, "-n", "20", "--no-pager", "-o", "cat"});
    std::string why;
    for (std::string_view rest = log; !rest.empty();) {
        auto line = client::next_item(rest, '\n');
        static constexpr std::string_view systemd[] = {"Scheduled restart", "Start request repeated", "Failed to start", "Main process exited",
                                                       "Failed with result", "Started ", "warning:"};
        if (line.empty() || line.starts_with(unit) || std::ranges::any_of(systemd, [&](auto s) { return line.contains(s); })) continue;
        if (line.size() > 20 && line[4] == '/' && line[7] == '/') line.remove_prefix(20);   // "2026/10/19 03:38:49 "
        why = line;
    }
    return why.empty() ? "see journalctl -u soju" : why;
}

}  // namespace

Probed probe(const Where& at) {
    net::sys::no_sigpipe();
    if ((at.user + at.password).find_first_of("\r\n") != std::string::npos) {
        Probed no;
        no.error = "The user name and the password are one line each.";
        return no;
    }
    return Session{at}.run();
}

Found detect(const Soju& ours) {
    // the usual ports; 6698 is ZNC's habit
    std::vector<std::pair<int, bool>> ports{{6697, true}, {6667, false}, {6698, true}, {1025, false}};
    if (const char* more = std::getenv("NEXCHAT_DETECT_PORTS"))   // the tests'
        for (std::string_view rest = more; !rest.empty();) {
            auto p = client::next_item(rest, ',');
            const bool tls = p.starts_with('+');
            if (tls) p.remove_prefix(1);
            int port = 0;
            std::from_chars(p.data(), p.data() + p.size(), port);
            if (port > 0 && port < 65536) ports.emplace_back(port, tls);
        }
    std::vector<std::future<Probed>> asked;
    for (const auto& [port, tls] : ports)
        asked.push_back(std::async(std::launch::async, [port, tls] {
            // no such login, but what it is comes before that
            return answers(port) ? probe({"127.0.0.1", port, tls, false, "nexchat-detect", "x"}) : Probed{};
        }));

    Found out;
    out.soju = !Soju::path().empty();
    out.znc = !find_program("znc").empty();
    if (out.soju) out.soju_version = version_of("soju"), out.soju_failed = why_failed("soju.service");
    for (std::size_t i = 0; i < ports.size(); ++i) {
        const auto [port, tls] = ports[i];
        const auto p = asked[i].get();
        const bool own = port == ours.port() || (ours.remote() && port == ours.remote_port());
        if (!p.seen.empty() && !own) out.answering.push_back({p.seen, port, tls});
    }
    return out;
}

}  // namespace nx::bouncer
