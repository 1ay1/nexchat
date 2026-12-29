// SPDX-License-Identifier: MIT
// The window on a desktop that's played from here: what shows notifications,
// the portal and the panel, over a real bus (tests/desktop-bus.sh starts it).
#include <condition_variable>
#include <cstdio>
#include <future>
#include <mutex>
#include <thread>

#include <unistd.h>

#include "tray.h"
#include "window.hpp"

namespace nx::next {
namespace {

using namespace dbus;
using namespace std::chrono_literals;

constexpr const char* notify = "org.freedesktop.Notifications";
constexpr const char* notify_path = "/org/freedesktop/Notifications";
constexpr const char* portal = "org.freedesktop.portal.Desktop";
constexpr const char* portal_path = "/org/freedesktop/portal/desktop";
constexpr const char* watcher = "org.kde.StatusNotifierWatcher";

class Desktop {
public:
    Desktop() {
        std::uint32_t last = 0;
        for (const char* name : {notify, portal, watcher}) last = bus_.send(request_name(name));
        thread_ = std::jthread{[this](std::stop_token stop) { run_bus(session_address(), bus_, stop, [this](BusEvent e) { heard(std::move(e)); }); }};
        // a desktop is there before its programs
        std::unique_lock hold{lock_};
        came_.wait_for(hold, 10s, [&] { return std::ranges::any_of(all_, [&](const Message& m) { return m.type == Message::Type::reply && m.reply_to == last; }); });
    }
    std::uint32_t send(Message m) const { return bus_.send(std::move(m)); }

    /// The n-th call of `member` it got, or the reply to `serial`.
    std::optional<Message> got(std::string_view member, std::size_t n = 0) const {
        const std::scoped_lock hold{lock_};
        for (const auto& m : all_) if (m.type == Message::Type::call && m.member == member && n-- == 0) return m;
        return {};
    }
    std::optional<Message> reply_to(std::uint32_t serial) const {
        const std::scoped_lock hold{lock_};
        for (const auto& m : all_) if (m.type != Message::Type::call && m.reply_to == serial) return m;
        return {};
    }
    std::optional<Message> last_signal(std::string_view member) const {
        const std::scoped_lock hold{lock_};
        std::optional<Message> last;
        for (const auto& m : all_) if (m.type == Message::Type::signal && m.member == member) last = m;
        return last;
    }

private:
    void heard(BusEvent e) {
        auto* m = std::get_if<Message>(&e);
        if (!m) return;
        if (m->type == Message::Type::call) {
            if (m->member == "GetCapabilities") bus_.send(reply(*m, {strings({"body", "body-markup", "inline-reply"})}));
            else if (m->member == "Notify") bus_.send(reply(*m, {u32(++notes_)}));
            else if (m->member == "Read") bus_.send(reply(*m, {variant(variant(u32(1)))}));     // dark
            else if (m->member == "Get") bus_.send(reply(*m, {variant(u32(4))}));               // the chooser's version
            else if (m->member == "OpenFile") bus_.send(reply(*m, {path(request(*m))}));
            else bus_.send(reply(*m));
        }
        const std::scoped_lock hold{lock_};
        all_.push_back(std::move(*m));
        came_.notify_all();
    }

public:
    /// Where the answer to a question of the portal's goes.
    static std::string request(const Message& m) {
        auto who = m.sender.substr(1);
        std::ranges::replace(who, '.', '_');
        const auto* token = m.body[2].find("handle_token");
        return std::string{portal_path} + "/request/" + who + "/" + (token ? token->text : "none");
    }

private:
    mutable std::mutex   lock_;
    std::condition_variable came_;
    std::vector<Message> all_;
    std::uint32_t        notes_ = 0;
    Bus                  bus_;
    std::jthread         thread_;
};

/// The id of the item with this label, wherever it is in the menu; -1 if there's none.
std::int64_t labelled(const Value& layout, std::string_view label) {
    if (const auto* l = layout.items[1].find("label"); l && l->text == label) return layout.items[0].number;
    for (const auto& under : layout.items[2].items)
        if (const auto id = labelled(under.bare(), label); id >= 0) return id;
    return -1;
}

}  // namespace

int desktop_test(mayag::AppConfig cfg) {
    const Desktop desktop;
    return mayag::run_headless<Window>(std::move(cfg), [&](auto& app) {
        int fails = 0;
        const auto ok = [&](bool c, const char* what) {
            std::printf("%s %s\n", c ? "ok  " : "FAIL", what);
            std::fflush(stdout);
            fails += !c;
        };
        const auto until = [&](auto&& f) {
            app.send(gui::msg::Line{});
            return app.settle([&](const auto&) { return f(); }, 10s);
        };
        /// Until the desktop has it; then it.
        const auto wait = [&](auto&& f) {
            std::optional<Message> m;
            (void)until([&] { return (m = f()).has_value(); });
            return m.value_or(Message{.body = {}});
        };
        const auto wait_call = [&](std::string_view member, std::size_t n = 0) { return wait([&] { return desktop.got(member, n); }); };
        const auto ask = [&](Message m) {
            const auto serial = desktop.send(std::move(m));
            return wait([&] { return desktop.reply_to(serial); });
        };
        auto& ui = gui::state();

        // ── notifications ──
        app.send(gui::msg::Focus{false});
        const auto note = wait_call("Notify");
        ok(note.signature() == "susssasa{sv}i" && note.text(0) == "nexchat", "a mention is told of");
        if (fails) return fails;
        ok(note.text(4).contains("&lt;b&gt;hi&lt;/b&gt;"), "what's said is never markup");
        ok(std::ranges::any_of(note.body[5].items, [](const Value& v) { return v.text == "inline-reply"; }), "it can be answered there");
        const auto about = [&](std::string member, std::vector<Value> args) {
            auto m = signal(notify_path, notify, std::move(member), std::move(args));
            desktop.send(std::move(m));
        };
        // to somebody else's: not ours to answer
        about("NotificationReplied", {u32(99), str("not for us")});
        about("NotificationReplied", {u32(1), str("/quit answered there")});
        const auto closed = wait_call("CloseNotification");
        ok(closed.arg(0, "u") && closed.body[0].number == 1, "answered, it goes");

        const auto channel = ui.cur;
        nx_ui_notify("again", "x", (app::network_name(app::tab_of(channel).net) + "\t#nexchat").c_str());
        (void)wait_call("Notify", 1);
        for (const auto k : ui.sorted()) if (k != channel) { ui.show(k, true); break; }
        ok(ui.cur != channel, "another tab is in front");
        about("ActionInvoked", {u32(2), str("default")});
        ok(until([&] { return ui.cur == channel; }), "a click on one shows its tab");
        app.send(gui::msg::Focus{true});
        const auto read = wait_call("CloseNotification", 1);
        ok(read.arg(0, "u") && read.body[0].number == 2, "looked at, it's withdrawn");

        // ── light or dark ──
        ok(ui.system_dark, "dark, as the desktop is");
        desktop.send(signal(portal_path, "org.freedesktop.portal.Settings", "SettingChanged",
                            {str("org.freedesktop.appearance"), str("color-scheme"), variant(u32(2))}));
        ok(until([&] { return !ui.system_dark; }), "light, as soon as it is");

        // ── a file ──
        struct Chosen { std::vector<std::string> paths; bool over = false; } chosen;
        const auto done = +[](void* ud, const char* p) {
            auto& c = *static_cast<Chosen*>(ud);
            if (p) c.paths.emplace_back(p);
            else c.over = true;
        };
        ok(nx_ui_choose_file("Send:", "/tmp/", NX_FILE_MULTI, done, &chosen) == 1, "the desktop's file chooser");
        const auto open = wait_call("OpenFile");
        ok(open.signature() == "ssa{sv}" && open.text(1) == "Send" && open.body[2].find("multiple") && open.body[2].find("current_folder"), "is asked properly");
        if (open.body.size() == 3)
            desktop.send(signal(Desktop::request(open), "org.freedesktop.portal.Request", "Response",
                                {u32(0), dict({{"uris", strings({"file:///tmp/a%20b", "https://no/", "file:///tmp/c"})}})}));
        ok(until([&] { return chosen.over; }) && chosen.paths == std::vector<std::string>{"/tmp/a b", "/tmp/c"}, "gives the files");
        chosen = {};
        (void)nx_ui_choose_file("Save:", "/tmp/x.txt", NX_FILE_SAVE, done, &chosen);
        const auto save = wait_call("SaveFile");
        ok(save.body.size() == 3 && save.body[2].find("current_name") && save.body[2].find("current_name")->text == "x.txt", "saving has a name");
        if (save.body.size() == 3)
            desktop.send(signal(Desktop::request(save), "org.freedesktop.portal.Request", "Response", {u32(1), dict({})}));
        ok(until([&] { return chosen.over; }) && chosen.paths.empty(), "or none, when it's closed");

        // ── scripts from outside, and a second nexchat ──
        constexpr const char* service = "io.github.nexchat.service";
        constexpr const char* remote = "org.hexchat.plugin";
        const auto made = ask(call(service, "/org/hexchat/Remote", "org.hexchat.connection", "Connect", {str("test.py"), str("test"), str("a test"), str("1")}));
        const auto object = std::string{made.text(0)};
        ok(object.starts_with("/org/hexchat/"), "a script has an object of its own");
        if (object.empty()) return fails;
        const auto script = [&](std::string member, std::vector<Value> args) { return ask(call(service, object, remote, std::move(member), std::move(args))); };
        const auto context = script("FindContext", {str(""), str("#nexchat")});
        ok(context.arg(0, "u") && context.body[0].number > 0, "it finds a channel");
        const auto set = script("SetContext", {context.body.empty() ? u32(0) : context.body[0]});
        ok(set.arg(0, "b") && set.body[0].number == 1, "and works there");
        ok(script("GetInfo", {str("channel")}).text(0) == "#nexchat", "and is told of it");
        const auto none = script("SetContext", {u32(9999)});
        ok(none.arg(0, "b") && none.body[0].number == 0, "there's no such context");
        const auto hook = script("HookCommand", {str("fromoutside"), i32(0), str(""), i32(3)});
        (void)script("Command", {str("fromoutside one two")});
        const auto told = wait([&] { return desktop.last_signal("CommandSignal"); });
        ok(told.signature() == "asasuu" && told.body[0].items.size() == 3 && told.body[0].items[2].text == "two" && told.body[1].items[1].text == "one two" &&
           hook.arg(0, "u") && told.body[2].number == hook.body[0].number, "a command of its own");
        const auto users = script("ListGet", {str("users")});
        const auto next = script("ListNext", {users.body.empty() ? u32(0) : users.body[0]});
        ok(next.arg(0, "b") && next.body[0].number == 1 && !script("ListStr", {users.body[0], str("nick")}).text(0).empty(), "who's in the channel");
        ok(script("ListNext", {u32(9999)}).type == Message::Type::error, "no such list");
        ok(script("Command", {u32(1)}).type == Message::Type::error, "arguments of another type are an error");
        (void)script("Command", {str("say from outside")});
        auto second = std::async(std::launch::async, [command = "/proc/" + std::to_string(::getpid()) + "/exe --existing -d '" + Window::options.dir + "' -c 'say handed over'"] {
            return std::system(command.c_str());
        });
        ok(until([&] { return second.wait_for(0s) == std::future_status::ready; }) && second.get() == 0, "a second nexchat gives it the command");
        // they leave at a pace, and quitting doesn't wait for them
        const auto left = [&](std::string_view t) {
            return std::ranges::any_of(ui.raw, [&](const auto& log) { return std::ranges::any_of(log.second, [&](const auto& r) { return r.out && r.text.contains(t); }); });
        };
        ok(until([&] { return left("handed over"); }), "and it's said");

        // ── the icon ──
        const auto item = std::string{wait_call("RegisterStatusNotifierItem").text(0)};
        ok(item.starts_with("org.kde.StatusNotifierItem-"), "an icon in the panel");
        const auto look = ask(call(item, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "GetAll", {str("org.kde.StatusNotifierItem")}));
        const auto* all = look.arg(0, "a{sv}");
        const auto* icon = all ? all->find("IconPixmap") : nullptr;
        ok(icon && icon->items.size() == 1 && icon->items[0].items[2].text.size() == 48u * 48 * 4, "with a picture");
        ok(all && all->find("ToolTip") && all->find("ToolTip")->items[2].text.contains("nexchat"), "and what it says");
        const auto menu = [&] { return ask(call(item, "/MenuBar", "com.canonical.dbusmenu", "GetLayout", {i32(0), i32(-1), array("s")})); };
        const auto pick = [&](std::string_view label) {
            const auto m = menu();
            const auto id = m.body.size() == 2 ? labelled(m.body[1], label) : -1;
            if (id < 0) return false;
            (void)ask(call(item, "/MenuBar", "com.canonical.dbusmenu", "Event", {i32(static_cast<std::int32_t>(id)), str("clicked"), variant(i32(0)), u32(0)}));
            return true;
        };
        ok(pick("Pause Notifications") && until([&] { return ui.quiet; }), "its menu works");
        (void)ask(call(item, "/MenuBar", "com.canonical.dbusmenu", "AboutToShow", {i32(0)}));
        const auto again = menu();
        const auto paused = again.body.size() == 2 ? labelled(again.body[1], "Pause Notifications") : -1;
        const auto state = ask(call(item, "/MenuBar", "com.canonical.dbusmenu", "GetProperty", {i32(static_cast<std::int32_t>(paused)), str("toggle-state")}));
        ok(state.arg(0, "v") && state.body[0].bare().number == 1, "and shows it");
        ok(ask(call(item, "/MenuBar", "com.canonical.dbusmenu", "GetLayout", {i32(9999), i32(-1), array("s")})).type == Message::Type::error, "an item that isn't there is an error");
        nx_core_pref_set_int("gui_tray", 0);
        app.send(gui::msg::Line{});
        ok(until([&] { return ask(to_bus("NameHasOwner", {str(item)})).body.at(0).number == 0; }), "and it goes when it's not wanted");
        return fails;
    });
}

}  // namespace nx::next
