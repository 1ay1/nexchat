// SPDX-License-Identifier: MIT
// nexchat --tui: the terminal. A maya program, so a jaal one,
// with app::Core as its child. There's no other loop, and no thread that
// isn't jaal's.
//
//   maya::run<App> ─ Ui (what's on screen)
//                  └ jaal::child<Core> ─ networks, settings, files

#include <unistd.h>

#include "ui.hpp"

#include "../plugin/host.hpp"
#include "options.hpp"
#ifdef NX_SESSION_BUS
#include "remote.hpp"
#endif
#include "shell.hpp"

namespace nx::next {
namespace {

using app::Core, app::shell;

Options options;

struct App {
    struct ToCore   { Core::Msg msg; };
    struct FromCore { Core::Out out; };
    struct FromUi   { tui::Msg msg; };
#ifdef NX_SESSION_BUS
    struct FromBus  { dbus::BusEvent event; };
    using Msg = std::variant<ToCore, FromCore, FromUi, FromBus>;
    static Msg from_bus(dbus::BusEvent e) { return FromBus{std::move(e)}; }
#else
    using Msg = std::variant<ToCore, FromCore, FromUi>;
#endif
    using Cmd = jaal::Cmd<Msg, maya::set_title, maya::write_clipboard, maya::emit_host_sequence>;
    using Sub = jaal::Sub<Msg>;
    using C   = jaal::child<Core, App, ToCore, FromCore>;

    struct Model {
        Core::Model   core;
        std::uint64_t frame = 0;                // Ui is still a thing of its own (fe-maya/app/ui.hpp)
        std::uint64_t used = 0;                 // of Shell::rows: how many times they were sent
    };

    static Cmd init(Model& m) {
        app::attach(m.core);
        return Cmd::send(ToCore{Core::Open{options.dir, options.auto_connect, options.urls}});
    }

    static Cmd update(Model& m, ToCore c) {
        app::attach(m.core);
        Cmd did = C::update(m.core, std::move(c));
        if (std::exchange(shell().started, false)) {
            begin(options, m.core);
#ifdef NX_SESSION_BUS
            remote::start();
#endif
        }
        return settle(m, std::move(did));
    }
    static Cmd update(Model& m, FromCore c) {       // never: it's told (app::attach)
        app::show(c.out);
        return settle(m, {});
    }
    static Cmd update(Model& m, FromUi u) {
        app::attach(m.core);
        auto& ui = tui::ui();
        std::visit([&]<class T>(const T& x) {
            if constexpr (std::is_same_v<T, tui::msg::Input>) {
                ui.dirty = true;
                std::visit([&](const auto& e) { ui.input_event(e); }, x.event);
            }
            if constexpr (std::is_same_v<T, tui::msg::Animate>) ++ui.anim_frame, ui.dirty = true;
            if constexpr (std::is_same_v<T, tui::msg::Refresh>) ui.dirty = true;
            if constexpr (std::is_same_v<T, tui::msg::Second>) ui.dirty |= ui.bouncer.tick();
            if constexpr (std::is_same_v<T, tui::msg::Film>) ui.film_step();
        }, u.msg);
        return settle(m, {});
    }

#ifdef NX_SESSION_BUS
    static Cmd update(Model& m, FromBus b) {
        app::attach(m.core);
        if (const auto* said = std::get_if<dbus::Message>(&b.event); said && !session::answered(*said) && !remote::heard(*said) && said->type == dbus::Message::Type::call)
            session::tell(dbus::unknown(*said));
        return settle(m, {});
    }
#endif

    /// After every message: what the UI wants of the core, and of the terminal.
    static Cmd settle(Model& m, Cmd did) {
        auto& s = shell();
        auto& ui = tui::ui();
        s.core = &m.core;
#ifdef NX_SESSION_BUS
        if (s.done) remote::end();
#endif
        if (s.done) return Cmd::quit();
        if (m.core.ready) ui.settle();

        std::vector<Cmd> cmds;
        cmds.push_back(std::move(did));
        for (auto& ask : app::take_asks(ui.focused && ui.cur ? std::optional{app::tab_of(ui.core_key(ui.cur))} : std::nullopt))
            cmds.push_back(Cmd::send(ToCore{std::move(ask)}));
        for (auto& effect : std::exchange(ui.effects, {}))
            cmds.push_back(std::move(effect).map([](tui::Msg x) -> Msg { return FromUi{std::move(x)}; }));
        if (std::exchange(ui.dirty, false)) ++m.frame;
        return Cmd::batch(std::move(cmds));
    }

    static Sub subscribe(const Model& m) {
        using namespace std::chrono_literals;
        std::vector<Sub> subs;
        subs.push_back(C::subscribe(m.core));
#ifdef NX_SESSION_BUS
        if (!session::address().empty()) subs.push_back(dbus::bus_stream<&from_bus, Sub, Msg>("session bus", session::address(), session::bus()));
#endif
        if (tui::ui().animating()) subs.push_back(Sub::every(120ms, Msg{FromUi{tui::msg::Animate{}}}));
        if (const auto wait = tui::ui().film_wait()) subs.push_back(Sub::every(*wait, Msg{FromUi{tui::msg::Film{}}}));
        if (tui::ui().bouncer.is_open()) subs.push_back(Sub::every(1000ms, Msg{FromUi{tui::msg::Second{}}}));
        return Sub::batch(std::move(subs));
    }

    template <class E>
        requires requires(tui::Ui& u, const E& e) { u.input_event(e); }
    static std::optional<Msg> on(const Model&, const E& e) { return FromUi{tui::msg::Input{e}}; }
    /// Logging out, or the terminal was closed: say goodbye and finish writing.
    /// The second time it ends there and then.
    static std::optional<Msg> on(const Model& m, jaal::sig s) {
        if (m.core.leaving || (s != jaal::sig::terminate && s != jaal::sig::hangup)) return std::nullopt;
        return ToCore{Core::Quit{}};
    }

    static std::uint64_t visual_hash(const Model& m) { return m.frame; }
    static maya::Element view(const Model& m) {
        shell().core = &m.core;
        return tui::ui().view();
    }
};

}  // namespace

int terminal_main(int argc, char** argv) {
    int code = 0;
    auto parsed = parse_options("nexchat", argc, argv, code);
    if (!parsed) return code;
    options = std::move(*parsed);
#ifdef NX_SESSION_BUS
    if (options.existing)
        if (const auto done = remote::hand_over(options)) return *done;
#endif
    if (!::isatty(STDIN_FILENO) || !::isatty(STDOUT_FILENO)) return std::fputs("nexchat --tui needs a terminal\n", stderr), 1;
    // how to set the terminal up is in there, so before it is
    app::load_terminal(store::read_file(std::filesystem::path{options.dir} / "tui.conf").value_or(""));
    const std::string_view hover = nx_core_tui_get("hover");
    const bool moves = hover.empty() || !std::string_view{"0fn"}.contains(hover.front());

    std::string fault;
    jaal::run_options run;
    run.kernel.faults = [&fault](const jaal::fault& f) { fault = f.what; };   // stderr is the screen until it ends
    (void)maya::run<App>({.title = "nexchat", .mouse = true, .hover_motion = moves}, std::move(run));
    if (tui::ui().pointer_now != "default") std::fputs("\x1b]22;default\x1b\\", stdout), std::fflush(stdout);
    if (!fault.empty()) return std::fprintf(stderr, "nexchat: %s\n", fault.c_str()), 1;
    return 0;
}

}  // namespace nx::next
