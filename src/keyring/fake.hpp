// SPDX-License-Identifier: MIT
#pragma once
// For tests: a session bus of our own with a keyring on it, which can be
// locked, whose person can say no, and which can lose what it's given.

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include <signal.h>

#include "../dbus/bus.hpp"

struct FakeKeyring {
    struct Item { std::string label, text; };

    std::string address, pid;
    std::atomic<bool> locked = false, refuses = false, loses = false, none_yet = false, ignores = false;
    std::atomic<int>  asked = 0;            ///< how often the person was

    FakeKeyring() {
        if (std::FILE* p = ::popen("dbus-daemon --config-file='" NX_BUS_CONF "' --fork --print-address=1 --print-pid=1 2>/dev/null", "r")) {
            char line[512];
            if (std::fgets(line, sizeof line, p)) address = line;
            if (std::fgets(line, sizeof line, p)) pid = line;
            ::pclose(p);
        }
        if (address.empty() || pid.empty()) {
            address.clear();
            return;
        }
        address.pop_back();
        bus.send(nx::dbus::request_name("org.freedesktop.secrets"));
        thread = std::jthread{[this](std::stop_token stop) {
            nx::dbus::run_bus(address, bus, stop, [this](nx::dbus::BusEvent e) {
                if (const auto* m = std::get_if<nx::dbus::Message>(&e)) {
                    if (m->type == nx::dbus::Message::Type::call) answer(*m);
                    else if (m->member == "NameAcquired" && m->text(0) == "org.freedesktop.secrets") up = true;
                }
            });
        }};
        for (int i = 0; i < 1000 && !up; ++i) std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    ~FakeKeyring() {
        thread = {};
        if (const int n = std::atoi(pid.c_str()); n > 1) ::kill(n, SIGTERM);
    }
    [[nodiscard]] bool there() const { return !address.empty(); }

    std::map<std::string, Item> items() {
        const std::scoped_lock hold{lock};
        return has;
    }

private:
    void answer(const nx::dbus::Message& m) {
        using namespace nx::dbus;
        const std::scoped_lock hold{lock};
        const auto say = [&](std::vector<Value> body) { bus.send(reply(m, std::move(body))); };
        const auto id_in = [](const Value& attributes) {
            const auto* id = attributes.find("id");
            return id ? id->text : "";
        };
        const auto item = m.path.starts_with("/item/") ? m.path.substr(6) : "";
        if (m.member == "OpenSession") say({variant(str("")), path("/session")});
        else if (m.member == "SearchItems") {
            std::vector<Value> found;
            if (const auto id = id_in(m.body.at(0)); has.contains(id)) found.push_back(path("/item/" + id));
            say({array("o", locked ? std::vector<Value>{} : found), array("o", locked ? found : std::vector<Value>{})});
        }
        else if (m.member == "Unlock") say({locked ? array("o") : m.body.at(0), path(locked ? "/prompt" : "/")});
        else if (m.member == "ReadAlias") say({path(none_yet ? "/" : "/collection")});
        else if (m.member == "CreateCollection") say({path("/"), path("/prompt")});
        else if (m.member == "Prompt") {
            ++asked;
            if (ignores) return say({});        // it's on the screen, and stays there
            const bool making = none_yet;
            if (!refuses) locked = none_yet = false;
            // before the answer to the call, as it may
            auto done = signal(m.path, "org.freedesktop.Secret.Prompt", "Completed", {boolean(refuses), variant(making ? path("/collection") : array("o"))});
            bus.send(std::move(done));
            say({});
        }
        else if (m.member == "CreateItem") {
            if (locked || none_yet) return (void)bus.send(failure(m, "org.freedesktop.Secret.Error.IsLocked", "locked"));
            const auto id = id_in(*m.body.at(0).find("org.freedesktop.Secret.Item.Attributes"));
            if (!loses) has[id] = {m.body.at(0).find("org.freedesktop.Secret.Item.Label")->text, m.body.at(1).items.at(2).text};
            say({path("/item/" + id), path("/")});
        }
        else if (m.member == "GetSecret" && has.contains(item) && !locked)
            say({structure({path("/session"), bytes(""), bytes(has[item].text), str("text/plain")})});
        else if (m.member == "Delete") has.erase(item), say({path("/")});
        else bus.send(unknown(m));
    }

    nx::dbus::Bus               bus;
    std::mutex                  lock;
    std::map<std::string, Item> has;
    std::atomic<bool>           up = false;
    std::jthread                thread;
};
