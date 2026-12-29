// SPDX-License-Identifier: MIT
#pragma once
// nx::bouncer::Soju — a soju of our own: set up in the config folder, kept
// running by systemd or by us, with our networks on it. Everything it knows is
// in files, so a copy can go to another thread. Most of it runs programs and
// waits for them.

#include <chrono>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../store/store.hpp"

namespace nx::bouncer {

using Done = std::expected<void, std::string>;   ///< or a sentence for the person

class Soju {
public:
    enum class State { none, available, set_up };
    static constexpr const char* user = "me";     ///< who we are on it

    explicit Soju(const std::filesystem::path& config_dir);

    // ── soju.cpp ──
    [[nodiscard]] State       state() const;
    [[nodiscard]] static std::string path();      ///< of the program, or ""
    [[nodiscard]] bool        running() const;
    [[nodiscard]] std::string kept_by() const;    ///< "systemd" or "nexchat"
    [[nodiscard]] Done setup() const;
    [[nodiscard]] Done start() const;
    void               stop() const;
    void               remove() const;            ///< the networks go back first: go_direct()

    [[nodiscard]] int         port() const;
    [[nodiscard]] std::string password() const;
    [[nodiscard]] Done        set_password(const std::string& pw) const;
    [[nodiscard]] bool        remote() const;
    [[nodiscard]] int         remote_port() const;
    [[nodiscard]] std::string remote_certfp() const;
    [[nodiscard]] Done        set_remote(bool on) const;
    [[nodiscard]] static bool can_systemd();
    [[nodiscard]] Done        set_systemd(bool on) const;
    [[nodiscard]] bool        logs_as_files() const;
    [[nodiscard]] Done        set_logs_as_files(bool on) const;
    [[nodiscard]] std::string title() const;
    [[nodiscard]] Done        set_title(std::string_view title) const;
    [[nodiscard]] std::string log_tail(int lines) const;

    // ── networks.cpp ──
    using Net = store::NetEntry;
    [[nodiscard]] bool owns(const Net& e) const;
    /// soju gets its address, login and channels, and connects. Then the
    /// entry is changed with go_through().
    [[nodiscard]] Done adopt(const Net& e, const std::string& nick) const;
    [[nodiscard]] Done go_through(Net& e, const std::string& nick) const;
    [[nodiscard]] Done release(const Net& e) const;
    /// As it was before go_through(); false when that isn't known any more.
    bool               go_direct(Net& e) const;

    /// "name\tconnected as dee\t#a, #b" for each network; nothing when it isn't running.
    [[nodiscard]] std::optional<std::string> status() const;

    struct Identity { std::string nick, nick_from, login; std::optional<std::string> account; };
    [[nodiscard]] Identity    identity(const Net& e, const std::string& nick) const;
    [[nodiscard]] std::string own_password(const Net& e) const;
    /// No account: as a guest.
    [[nodiscard]] Done        set_login(const Net& e, const std::string& account, const std::string& password) const;
    [[nodiscard]] std::optional<std::string> setting(const Net& e, std::string_view key) const;
    /// Told to soju if it isn't what we last set; it can't tell us these back.
    [[nodiscard]] Done        change(const Net& e, const std::string& key, const std::string& value, std::string_view usual = "") const;
    /// Of its client certificate; "" when it has none.
    [[nodiscard]] std::expected<std::string, std::string> certfp(const Net& e, bool make) const;

    [[nodiscard]] std::string channels(const Net& e) const;   ///< "name\tstatus" lines
    [[nodiscard]] Done add_channel(const Net& e, const std::string& name) const;
    [[nodiscard]] Done delete_channel(const Net& e, const std::string& name) const;
    [[nodiscard]] Done detach_channel(const Net& e, const std::string& name, bool detached) const;

    /// "My Net" is My-Net there, and stays that when the entry is renamed.
    [[nodiscard]] static std::string name_on_it(const Net& e);

private:
    std::filesystem::path dir_;

    using Words = std::vector<std::string>;
    [[nodiscard]] std::filesystem::path file(std::string_view name) const { return dir_ / name; }
    [[nodiscard]] std::optional<std::string> read(std::string_view name) const;
    [[nodiscard]] Done write(std::string_view name, std::string_view text) const;
    [[nodiscard]] Done write_config() const;
    [[nodiscard]] Done restart() const;
    [[nodiscard]] Done make_cert() const;
    [[nodiscard]] std::string unit_text() const;
    /// Something for soju's own service, as us: what it says, or why not.
    [[nodiscard]] std::expected<std::string, std::string> admin(Words words, std::chrono::milliseconds wait = std::chrono::seconds{10}) const;
    [[nodiscard]] Done tell(Words words) const;

    struct Direct;
    [[nodiscard]] std::vector<Direct> directs() const;
    [[nodiscard]] std::optional<Direct> direct(const Net& e) const;
    [[nodiscard]] Done keep_password(std::string_view name, const std::string& pw) const;   ///< "": none
    [[nodiscard]] Done forget_settings(const std::string& name) const;
    [[nodiscard]] Done write_directs(const std::vector<Direct>& all) const;
};

}  // namespace nx::bouncer
