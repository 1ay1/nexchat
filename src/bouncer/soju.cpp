// SPDX-License-Identifier: MIT
// Our own soju: made, started and stopped, and its settings. They're small
// files in <config>/bouncer; soju's own config is written from them.
#include "soju.hpp"

#include <charconv>
#include <cstdlib>
#include <random>
#include <thread>

#include "../client/text.hpp"
#include "process.hpp"

namespace nx::bouncer {
namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

constexpr const char* unit = "nexchat-bouncer.service";

std::string trimmed(std::string s) {
    s.erase(s.find_last_not_of(" \t\r\n") + 1);
    return s;
}
std::string last_line(std::string s) {
    s = trimmed(std::move(s));
    return s.substr(s.rfind('\n') + 1);
}
int number(std::string_view s) {
    int n = 0;
    std::from_chars(s.data(), s.data() + s.size(), n);
    return n;
}

/// One word for soju's config, and for its service's commands.
std::string in_quotes(std::string_view word) {
    std::string out = "\"";
    for (const char c : word) {
        if (c == '"' || c == '\\') out += '\\';
        out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    }
    return out + "\"";
}

std::string random_password() {
    static constexpr std::string_view letters = "abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    std::random_device dice;
    std::uniform_int_distribution<std::size_t> any{0, letters.size() - 1};
    std::string out;
    while (out.size() < 24) out += letters[any(dice)];
    return out;
}

fs::path unit_file() {
    const char* config = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    return (config && *config ? fs::path{config} : fs::path{home ? home : "."} / ".config") / "systemd" / "user" / unit;
}

Done systemctl(Argv words) {
    const auto what = words.front();
    words.insert(words.begin(), {find_program("systemctl"), "--user"});
    const auto ran = run(words);
    if (ran.ok()) return {};
    return std::unexpected("systemctl --user " + what + " failed: " + trimmed(ran.errors));
}

/// The password goes in through stdin: arguments are for everyone to see.
Ran sojudb(const std::string& config, const std::string& action, const std::string& password) {
    Argv argv{find_program("sojudb"), "-config", config, action, Soju::user};
    if (action == "create-user") argv.push_back("-admin");
    return run(argv, password + "\n");
}

}  // namespace

Soju::Soju(const fs::path& config_dir) : dir_{fs::absolute(config_dir) / "bouncer"} {}

std::optional<std::string> Soju::read(std::string_view name) const {
    std::error_code ec;
    if (!fs::exists(file(name), ec)) return {};
    auto text = store::read_file(file(name));
    if (!text) return {};
    text->erase(text->find_last_not_of("\r\n") + 1);   // a space can be a password's
    return std::move(*text);
}
Done Soju::write(std::string_view name, std::string_view text) const { return store::write_file(file(name), text); }

std::string Soju::path() { return find_program("soju"); }

Soju::State Soju::state() const {
    if (path().empty() || find_program("sojudb").empty()) return State::none;
    return port() ? State::set_up : State::available;
}

bool Soju::running() const { return answers(port()); }
std::string Soju::kept_by() const { return read("kept-by").value_or("nexchat"); }
int Soju::port() const { return number(read("port").value_or("")); }
std::string Soju::password() const { return read("password").value_or(""); }
bool Soju::remote() const { return read("remote") == "1"; }
int Soju::remote_port() const { return number(read("remote-port").value_or("")); }
bool Soju::logs_as_files() const { return read("logs-as-files") == "1"; }
std::string Soju::title() const { return read("title").value_or(""); }

/// Loopback always; with remote access a TLS port on every address too.
Done Soju::write_config() const {
    const auto at = [&](std::string_view name) { return in_quotes(file(name).string()); };
    std::string text = "# made by nexchat (Server > Bouncer): changed there, not here\n";
    text += "listen irc+insecure://127.0.0.1:" + std::to_string(port()) + "\n";
    text += "listen " + in_quotes("unix+admin://" + file("admin.sock").string()) + "\n";
    if (remote() && remote_port())
        text += "listen ircs://:" + std::to_string(remote_port()) + "\ntls " + at("cert.pem") + " " + at("key.pem") + "\n";
    text += "hostname localhost\n";
    if (const auto name = title(); !name.empty()) text += "title " + in_quotes(name) + "\n";
    text += "db sqlite3 " + at("soju.db") + "\n";
    text += logs_as_files() ? "message-store fs " + at("logs") + "\n" : "message-store db\n";
    return write("config", text);
}

std::string Soju::unit_text() const {
    const auto word = [](const std::string& s) {   // % and $ mean something to systemd
        std::string out;
        for (const char c : in_quotes(s)) out.append(c == '%' || c == '$' ? 2 : 1, c);
        return out;
    };
    return "[Unit]\n"
           "Description=soju IRC bouncer for nexchat (stays in your channels)\n"
           "After=network-online.target\n\n"
           "[Service]\n"
           "ExecStart=" + word(path()) + " -config " + word(file("config").string()) + "\n"
           "Restart=on-failure\n"
           "RestartSec=10\n\n"
           "[Install]\n"
           "WantedBy=default.target\n";
}

// ── made, started, stopped ──────────────────────────────────────────────

bool Soju::can_systemd() {
    const auto systemctl = find_program("systemctl");
    if (systemctl.empty() || std::getenv("NEXCHAT_BOUNCER_NO_SYSTEMD")) return false;
    // it exits with 1 when degraded, which is up all the same
    const auto said = trimmed(run({systemctl, "--user", "is-system-running"}, {}, 3s).output);
    return said == "running" || said == "degraded";
}

Done Soju::setup() const {
    if (state() == State::none)
        return std::unexpected("soju isn't installed. Install it from your system's packages (it's called soju) and try again.");
    if (state() == State::set_up) return start();
    std::error_code ec;
    fs::create_directories(dir_, ec);
    if (ec) return std::unexpected("can't make " + dir_.string() + ": " + ec.message());
    fs::permissions(dir_, fs::perms::owner_all, ec);

    const auto pass = random_password();
    const auto account = [&]() -> Done {
        if (auto done = write("port", std::to_string(free_port(false))); !done) return done;
        if (auto done = write_config(); !done) return done;
        // it's there already when it was set up before
        auto made = sojudb(file("config").string(), "create-user", pass);
        if (!made.ok() && made.errors.contains("UNIQUE")) made = sojudb(file("config").string(), "change-password", pass);
        if (!made.ok()) return std::unexpected("Couldn't make an account on soju: " + last_line(made.errors));
        return write("password", pass);
    }();
    if (!account) {
        fs::remove(file("port"), ec);   // that file is what says it's set up
        return account;
    }
    // by systemd when there is one, so that it's there after a restart too
    if (can_systemd()) return set_systemd(true);
    if (auto done = write("kept-by", "nexchat"); !done) return done;
    return start();
}

Done Soju::start() const {
    if (state() != State::set_up) return std::unexpected("Your bouncer isn't set up.");
    if (!running()) {
        auto done = kept_by() == "systemd" ? systemctl({"start", unit})
                                           : start_apart({path(), "-config", file("config").string()}, file("soju.log"));
        if (!done) return done;
    }
    // its ports are open before it knows its users: until then it refuses what's asked for ours
    for (const auto end = std::chrono::steady_clock::now() + 5s; std::chrono::steady_clock::now() < end;) {
        if (running() && admin({"network", "status"}, 1s)) return {};
        std::this_thread::sleep_for(100ms);
    }
    if (running()) return {};
    return std::unexpected("soju didn't start. Its log says: " + last_line(log_tail(1)));
}

void Soju::stop() const {
    if (kept_by() == "systemd") (void)systemctl({"stop", unit});
    else if (const auto soju = path(); !soju.empty()) stop_running({soju, "-config", file("config").string()});
    for (int i = 0; i < 50 && running(); ++i) std::this_thread::sleep_for(100ms);
}

void Soju::remove() const {
    stop();
    std::error_code ec;
    if (kept_by() == "systemd") {
        (void)systemctl({"disable", unit});
        fs::remove(unit_file(), ec);
        (void)systemctl({"daemon-reload"});
    }
    fs::remove(file("port"), ec);
}

/// Stopped, it uses the new config when it's started.
Done Soju::restart() const {
    if (!running()) return {};
    stop();
    return start();
}

Done Soju::set_systemd(bool on) const {
    stop();
    std::error_code ec;
    Done done;
    if (on) {
        fs::create_directories(unit_file().parent_path(), ec);
        done = store::write_file(unit_file(), unit_text());
        if (done) done = systemctl({"daemon-reload"});
        if (done) done = systemctl({"enable", unit});
    }
    if ((!on || !done) && fs::exists(unit_file(), ec)) {
        (void)systemctl({"disable", unit});
        fs::remove(unit_file(), ec);
        (void)systemctl({"daemon-reload"});
    }
    if (auto kept = write("kept-by", on && done ? "systemd" : "nexchat"); !kept) return kept;
    auto up = start();
    return done ? up : done;
}

// ── its settings ────────────────────────────────────────────────────────

Done Soju::set_password(const std::string& pw) const {
    if (pw.size() < 8) return std::unexpected("At least 8 characters, please.");
    if (auto done = tell({"user", "update", "-password", pw}); !done) return done;
    return write("password", pw);
}

Done Soju::make_cert() const {
    std::error_code ec;
    if (fs::exists(file("cert.pem"), ec)) return {};
    const auto openssl = find_program("openssl");
    if (openssl.empty()) return std::unexpected("Making a certificate needs openssl, which isn't installed.");
    const auto ran = run({openssl, "req", "-x509", "-newkey", "rsa:3072", "-nodes", "-days", "3650", "-subj", "/CN=nexchat bouncer",
                          "-keyout", file("key.pem").string(), "-out", file("cert.pem").string()}, {}, 60s);
    if (!ran.ok()) {
        fs::remove(file("cert.pem"), ec);
        return std::unexpected("Couldn't make a certificate: " + last_line(ran.errors));
    }
    fs::permissions(file("key.pem"), fs::perms::owner_read | fs::perms::owner_write, ec);
    return {};
}

Done Soju::set_remote(bool on) const {
    if (on)
        if (auto made = make_cert(); !made) return made;
    if (on && !remote_port())
        if (auto done = write("remote-port", "6697"); !done) return done;
    if (auto done = write("remote", on ? "1" : "0"); !done) return done;
    if (auto done = write_config(); !done) return done;
    const bool was_up = running();
    auto up = restart();
    if (up || !on || !was_up) return up;
    // somebody has 6697: another port
    if (auto done = write("remote-port", std::to_string(free_port(true))); !done) return done;
    if (auto done = write_config(); !done) return done;
    return start();
}

std::string Soju::remote_certfp() const {
    std::error_code ec;
    if (!fs::exists(file("cert.pem"), ec)) return {};
    const auto said = run({find_program("openssl"), "x509", "-noout", "-fingerprint", "-sha256", "-in", file("cert.pem").string()}).output;
    const auto eq = said.find('=');
    return eq == said.npos ? "" : trimmed(said.substr(eq + 1));
}

Done Soju::set_logs_as_files(bool on) const {
    if (auto done = write("logs-as-files", on ? "1" : "0"); !done) return done;
    if (auto done = write_config(); !done) return done;
    return restart();
}
Done Soju::set_title(std::string_view title) const {
    if (auto done = write("title", title); !done) return done;
    if (auto done = write_config(); !done) return done;
    return restart();
}

std::string Soju::log_tail(int lines) const {
    if (kept_by() == "systemd") {
        const auto journalctl = find_program("journalctl");
        return journalctl.empty() ? "" : run({journalctl, "--user", "-u", unit, "-n", std::to_string(lines), "--no-pager", "-o", "cat"}).output;
    }
    const auto all = read("soju.log").value_or("");
    auto at = all.size();
    while (lines-- > 0 && at && at != all.npos) at = all.rfind('\n', at - 1);
    return at == all.npos || !at ? all : all.substr(at + 1);
}

// ── its admin socket ────────────────────────────────────────────────────

std::expected<std::string, std::string> Soju::admin(Words words, std::chrono::milliseconds wait) const {
    std::string line = "BOUNCERSERV :" + in_quotes("user") + " " + in_quotes("run") + " " + in_quotes(user);
    for (const auto& w : words) {
        if (w.find_first_of("\r\n") != w.npos) return std::unexpected("That has to be one line.");
        line += " " + in_quotes(w);
    }
    std::string out, trouble;
    // "PRIVMSG … :text" for each line it prints, then "BOUNCERSERV OK" or an error
    const auto done = talk(file("admin.sock"), line + "\r\n", wait, [&](std::string_view l) {
        const auto colon = l.find(" :", l.starts_with(':') ? 1 : 0);
        const auto text = colon == l.npos ? l : l.substr(colon + 2);
        auto rest = l;
        auto verb = client::next_word(rest);
        if (verb.starts_with(':')) verb = client::next_word(rest);
        if (verb == "PRIVMSG") return out.append(text).append("\n"), false;
        if (verb != "BOUNCERSERV" || !rest.starts_with("OK")) trouble = text.empty() ? "soju refused." : text;
        return true;
    });
    if (!done) return std::unexpected(done.error());
    if (!trouble.empty()) return std::unexpected(trouble);
    return out;
}
Done Soju::tell(Words words) const {
    if (auto said = admin(std::move(words)); !said) return std::unexpected(said.error());
    return {};
}

}  // namespace nx::bouncer
