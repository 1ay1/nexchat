// SPDX-License-Identifier: MIT
// https://specifications.freedesktop.org/secret-service/latest/
#include "keyring.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

#include <poll.h>

#include "../dbus/bus.hpp"

namespace nx::keyring {
namespace {

using namespace std::chrono_literals;
using namespace nx::dbus;
using Clock = std::chrono::steady_clock;

constexpr const char* service = "org.freedesktop.secrets";
constexpr const char* service_path = "/org/freedesktop/secrets";
constexpr const char* service_iface = "org.freedesktop.Secret.Service";
constexpr const char* item_iface = "org.freedesktop.Secret.Item";
constexpr const char* collection_iface = "org.freedesktop.Secret.Collection";
constexpr const char* prompt_iface = "org.freedesktop.Secret.Prompt";
constexpr auto patience = 15s;          // it may have to be started first
constexpr auto persons_patience = 3min;
constexpr std::uint32_t prompt_serial = 1u << 30;   // above any of Connection::call's

Value attributes(const std::string& id) {
    const auto pair = [](std::string_view key, std::string_view value) { return Value{.type = "{ss}", .items = {str(key), str(value)}}; };
    return array("{ss}", {pair("xdg:schema", "io.github.nexchat.Password"), pair("id", id)});
}

/// An object's path, or "" for "/": there's none.
std::string object(const Value* v) { return v && v->text != "/" ? v->text : ""; }

class Service {
public:
    static Result<Service> open(std::stop_token stop, std::stop_token leaving = {}) {
        auto bus = Connection::open(session_address(), stop);
        if (!bus) return std::unexpected(bus.error());
        Service s{std::move(*bus), std::move(stop), std::move(leaving)};
        // plain: who can listen to our own bus can ask the keyring as well
        const auto opened = s.ask(service_path, service_iface, "OpenSession", {str("plain"), variant(str(""))});
        if (!opened) return std::unexpected(opened.error());
        s.session_ = object(opened->arg(1, "o"));
        s.owner_ = opened->sender;
        if (s.session_.empty()) return std::unexpected("the keyring's answer makes no sense");
        return s;
    }

    Result<Message> ask(const std::string& at, const char* interface, const char* member, std::vector<Value> body = {},
                        std::chrono::milliseconds wait = patience) {
        auto answer = bus_.call(call(service, at, interface, member, std::move(body)), wait, stop_);
        if (!answer && (answer.error().contains("ServiceUnknown") || answer.error().contains("NameHasNoOwner")))
            return std::unexpected("no keyring runs here");
        return answer;
    }

    struct Items { std::vector<Value> open, locked; };
    Result<Items> search(std::span<const std::string> ids) {
        Items all;
        for (const auto& id : ids) {
            const auto found = ask(service_path, service_iface, "SearchItems", {attributes(id)});
            if (!found) return std::unexpected(found.error());
            if (const auto* v = found->arg(0, "ao")) std::ranges::copy(v->items, std::back_inserter(all.open));
            if (const auto* v = found->arg(1, "ao")) std::ranges::copy(v->items, std::back_inserter(all.locked));
        }
        return all;
    }

    Result<> unlock(std::vector<Value> objects) {
        const auto answer = ask(service_path, service_iface, "Unlock", {array("o", std::move(objects))});
        if (!answer) return std::unexpected(answer.error());
        if (const auto prompt = object(answer->arg(1, "o")); !prompt.empty())
            if (const auto done = ask_person(prompt); !done) return std::unexpected(done.error());
        return {};
    }

    /// Waits until they've answered; what came of it.
    Result<Value> ask_person(const std::string& prompt) {
        const auto over = [&] { return stop_.stop_requested() || leaving_.stop_requested(); };
        if (over()) return std::unexpected("nexchat was closed");
        // not with call(): the answer to the prompt may come before the one to this
        auto listen = add_match(std::string{"type='signal',interface='"} + prompt_iface + "',member='Completed',path='" + prompt + "'");
        listen.serial = prompt_serial - 1;
        auto show = call(service, prompt, prompt_iface, "Prompt", {str("")});
        show.serial = prompt_serial;
        for (const auto* m : {&listen, &show}) {
            const auto bytes = write_message(*m);
            if (!bytes) return std::unexpected(bytes.error());
            bus_.queue(*bytes);
        }
        std::vector<Message> got;
        for (const auto until = Clock::now() + persons_patience; Clock::now() < until;) {
            if (over()) return std::unexpected("nexchat was closed");
            if (const auto sent = bus_.flush(); !sent) return std::unexpected(sent.error());
            pollfd p{bus_.fd(), static_cast<short>(bus_.sending() ? POLLIN | POLLOUT : POLLIN), 0};
            if (::poll(&p, 1, 100) <= 0) continue;
            if (const auto read = bus_.receive(got); !read) return std::unexpected(read.error());
            for (auto& m : std::exchange(got, {})) {
                if (m.type == Message::Type::error && m.reply_to == prompt_serial) return std::unexpected(std::string{m.text(0)});
                if (m.type != Message::Type::signal || m.member != "Completed" || m.path != prompt || m.sender != owner_) continue;
                if (const auto* dismissed = m.arg(0, "b"); !dismissed || dismissed->number) return std::unexpected("the keyring stayed locked");
                const auto* result = m.arg(1, "v");
                return result ? result->bare() : Value{};
            }
        }
        return std::unexpected("nobody unlocked the keyring");
    }

    /// Where new ones go: open, and made if there's none yet.
    Result<std::string> collection() {
        const auto known = ask(service_path, service_iface, "ReadAlias", {str("default")});
        if (!known) return std::unexpected(known.error());
        if (const auto there = object(known->arg(0, "o")); !there.empty()) {
            if (const auto open = unlock({path(there)}); !open) return std::unexpected(open.error());
            return there;
        }
        const auto made = ask(service_path, service_iface, "CreateCollection",
                              {dict({{"org.freedesktop.Secret.Collection.Label", str("Default")}}), str("default")});
        if (!made) return std::unexpected(made.error());
        if (const auto prompt = object(made->arg(1, "o")); !prompt.empty()) {
            const auto answer = ask_person(prompt);
            if (!answer) return std::unexpected(answer.error());
            if (const auto fresh = object(&*answer); !fresh.empty()) return fresh;
        } else if (const auto fresh = object(made->arg(0, "o")); !fresh.empty()) return fresh;
        return std::unexpected("there's no keyring to put them in");
    }

    Result<> create(const std::string& in, const Secret& s) {
        const auto made = ask(in, collection_iface, "CreateItem", {
            dict({{"org.freedesktop.Secret.Item.Label", str(s.label)}, {"org.freedesktop.Secret.Item.Attributes", attributes(s.id)}}),
            structure({path(session_), bytes(""), bytes(s.text), str("text/plain")}), boolean(true)});
        if (!made) return std::unexpected(made.error());
        if (const auto prompt = object(made->arg(1, "o")); !prompt.empty())
            if (const auto done = ask_person(prompt); !done) return std::unexpected(done.error());
        return {};
    }

    /// "" when it isn't there.
    Result<std::string> read(const std::string& id) {
        const auto items = search({&id, 1});
        if (!items) return std::unexpected(items.error());
        if (items->open.empty()) return items->locked.empty() ? Result<std::string>{""} : std::unexpected("the keyring stayed locked");
        // KeePassXC may ask whether we can have it before it answers
        const auto secret = ask(items->open.front().text, item_iface, "GetSecret", {path(session_)}, persons_patience);
        if (!secret) return std::unexpected(secret.error());
        const auto* v = secret->arg(0, "(oayays)");
        return v && v->items.size() == 4 ? v->items[2].text : "";
    }

private:
    Service(Connection bus, std::stop_token stop, std::stop_token leaving) : bus_(std::move(bus)), stop_(std::move(stop)), leaving_(std::move(leaving)) {}

    Connection      bus_;
    std::stop_token stop_, leaving_;
    std::string     session_, owner_;
};

}  // namespace

std::expected<std::map<std::string, std::string>, std::string> find(std::span<const std::string> ids, std::stop_token stop, std::stop_token leaving) {
    std::map<std::string, std::string> out;
    auto s = Service::open(std::move(stop), std::move(leaving));
    if (!s) return std::unexpected(s.error());
    auto items = s->search(ids);
    if (!items) return std::unexpected(items.error());
    if (!items->locked.empty())
        if (const auto open = s->unlock(std::move(items->locked)); !open) return std::unexpected(open.error());
    for (const auto& id : ids) {
        auto text = s->read(id);
        if (!text) return std::unexpected(text.error());
        if (!text->empty()) out.emplace(id, std::move(*text));
    }
    return out;
}

std::expected<void, std::string> keep(std::span<const Secret> secrets, std::stop_token stop, std::stop_token leaving) {
    auto s = Service::open(std::move(stop), std::move(leaving));
    if (!s) return std::unexpected(s.error());
    const auto in = s->collection();
    if (!in) return std::unexpected(in.error());
    for (const auto& secret : secrets) {
        if (const auto made = s->create(*in, secret); !made) return made;
        const auto back = s->read(secret.id);
        if (!back) return std::unexpected(back.error());
        if (*back != secret.text) return std::unexpected("the keyring didn't keep what it was given");
    }
    return {};
}

void forget(std::span<const std::string> ids, std::stop_token stop) {
    if (ids.empty()) return;
    auto s = Service::open(std::move(stop));
    if (!s) return;
    const auto items = s->search(ids);
    if (!items) return;
    for (const auto* some : {&items->open, &items->locked})
        for (const auto& item : *some) (void)s->ask(item.text, item_iface, "Delete");
}

}  // namespace nx::keyring
