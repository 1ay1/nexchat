// SPDX-License-Identifier: MIT
#pragma once
// nexchat, the window. A mayag program, so a jaal one, with app::Core as its
// child, as the terminal's (terminal.cpp).
//
//   mayag::run<Window> ─ gui::App (../fe-mayag: what's in the window)
//                      ├ jaal::child<Core> ─ networks, settings, files
//                      └ the desktop (desktop.hpp): dbus::bus_stream, or the inbox

#include "app.hpp"

#include "../plugin/host.hpp"
#include "desktop.hpp"
#include "options.hpp"
#ifdef NX_SESSION_BUS
#include "remote.hpp"
#endif
#include "shell.hpp"

namespace nx::next {

struct Window {
    using Core = app::Core;

    struct ToCore   { Core::Msg msg; };
    struct FromCore { Core::Out out; };
    struct FromUi   {
        gui::Msg msg;
        template <class T> requires(std::is_constructible_v<gui::Msg, T &&> && !std::is_same_v<std::remove_cvref_t<T>, FromUi>)
        FromUi(T&& x) : msg(std::forward<T>(x)) {}
    };
    struct FromBus  { desktop::Event event; };
    using Msg = std::variant<ToCore, FromCore, FromUi, FromBus>;
    using Cmd = mayag::Cmd<Msg, mayag::set_title, mayag::write_clipboard, mayag::read_clipboard, mayag::write_primary, mayag::read_primary,
                           mayag::window_action, mayag::set_fullscreen, mayag::upload_image, mayag::focus>;
    using Sub = mayag::Sub<Msg>;
    using C   = jaal::child<Core, Window, ToCore, FromCore>;

    struct Model {
        Core::Model     core;
        gui::App::Model ui;
    };

    static inline Options    options;
    static inline app::Prefs prefs;     ///< read before there's a Core: the window's size, its theme

    static Msg from_ui(gui::Msg x) { return FromUi{std::move(x)}; }
    static Msg from_bus(desktop::Event e) { return FromBus{std::move(e)}; }

    static Cmd init(Model& m) {
        m.core.prefs = prefs;
        app::attach(m.core);
        std::vector<Cmd> cmds;
        cmds.push_back(gui::App::init(m.ui).map(&from_ui));
        cmds.push_back(Cmd::send(ToCore{Core::Open{options.dir, options.auto_connect, options.urls}}));
        return Cmd::batch(std::move(cmds));
    }

    static Cmd update(Model& m, ToCore c) {
        app::attach(m.core);
        Cmd did = C::update(m.core, std::move(c));
        auto& s = app::shell();
        if (std::exchange(s.started, false)) {
            nx_core_keybinds_default();
            gui::state().read_prefs();
            begin(options, m.core);
#ifdef NX_SESSION_BUS
            remote::start();
#elifdef _WIN32
            desktop::start();
#endif
        }
        if (!std::exchange(s.news, false)) return settle(m, std::move(did));
        return Cmd::batch(std::move(did), update(m, FromUi{gui::msg::Line{}}));     // the window looks at what's new
    }
    static Cmd update(Model& m, FromCore c) {       // never: it's told (app::attach)
        app::show(c.out);
        return settle(m, {});
    }
    static Cmd update(Model& m, FromUi u) {
        app::attach(m.core);
        auto did = std::visit([&]<class T>(T&& x) { return gui::App::update(m.ui, std::forward<T>(x)); }, std::move(u.msg));
        return settle(m, std::move(did).map(&from_ui));
    }

    static Cmd update(Model& m, FromBus b) {
        app::attach(m.core);
#ifdef NX_SESSION_BUS
        const auto* said = std::get_if<dbus::Message>(&b.event);
        if (!said || !remote::heard(*said)) desktop::heard(b.event);
#else
        desktop::heard(b.event);
#endif
        auto& ui = gui::state();
        if (const bool dark = nx_system_dark() != 0; dark != ui.system_dark) ui.system_dark = dark, ui.read_prefs();
#ifdef __APPLE__
        return update(m, FromUi{gui::msg::MenuPicked{}});       // it may have been the menu bar
#else
        return update(m, FromUi{gui::msg::Line{}});
#endif
    }

    /// After every message: what the window asked of the core.
    static Cmd settle(Model& m, Cmd did) {
        auto& s = app::shell();
        s.core = &m.core;
#ifdef NX_SESSION_BUS
        if (s.done) remote::end();
#endif
        if (s.done) return Cmd::quit();
        const auto& ui = gui::state();
        std::vector<Cmd> cmds;
        cmds.push_back(std::move(did));
        for (auto& ask : app::take_asks(ui.focused && ui.cur ? std::optional{app::tab_of(ui.cur)} : std::nullopt))
            cmds.push_back(Cmd::send(ToCore{std::move(ask)}));
        return Cmd::batch(std::move(cmds));
    }

    static Sub subscribe(const Model& m) {
        std::vector<Sub> subs;
        subs.push_back(C::subscribe(m.core));
#ifdef NX_SESSION_BUS
        if (!session::address().empty()) subs.push_back(dbus::bus_stream<&from_bus, Sub, Msg>("session bus", session::address(), session::bus()));
#else
        subs.push_back(inbox_stream<&from_bus, desktop::Event, Sub, Msg>("desktop"));
#endif
        for (auto& sub : gui::App::timers()) subs.push_back(std::move(sub).map(&from_ui));
        return Sub::batch(std::move(subs));
    }

    template <class E>
        requires requires(const gui::App::Model& m, const E& e) { gui::App::on(m, e); }
    static std::optional<Msg> on(const Model& m, const E& e) {
        app::shell().core = &m.core;
        if (auto x = gui::App::on(m.ui, e)) return from_ui(std::move(*x));
        return std::nullopt;
    }
    /// Logging out, or a shutdown: say goodbye and finish writing. The second
    /// time it ends there and then.
    static std::optional<Msg> on(const Model& m, jaal::sig s) {
        if (m.core.leaving || (s != jaal::sig::terminate && s != jaal::sig::hangup && s != jaal::sig::interrupt)) return std::nullopt;
        return ToCore{app::Core::Quit{}};
    }

    static mayag::Theme theme(const Model& m) { return gui::App::theme(m.ui); }
    static mayag::Node view(const Model& m) {
        app::shell().core = &m.core;
        return gui::App::view(m.ui);
    }
    static std::vector<mayag::WindowSpec> windows(const Model& m) { return gui::App::windows(m.ui); }
    static mayag::Node window_view(const Model& m, std::uint64_t id) {
        app::shell().core = &m.core;
        return gui::App::window_view(m.ui, id);
    }
};

/// NEXCHAT_SELFTEST: it all, driven headless (tests/gui-smoke.sh).
int self_test(mayag::AppConfig cfg);
/// NEXCHAT_SHOT: a picture of it, for the docs.
int shot(const char* png, mayag::AppConfig cfg);
/// NEXCHAT_SELFTEST=desktop: with a desktop played on a bus of its own (tests/desktop-bus.sh).
int desktop_test(mayag::AppConfig cfg);

}  // namespace nx::next
