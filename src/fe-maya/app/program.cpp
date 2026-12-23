// program.cpp: the terminal UI as a jaal program

#include "ui.hpp"

#include <glib.h>

namespace nx::tui {
namespace {

struct App {
    struct Model { std::uint64_t frame = 0; };   // Ui is the model; the core fills it too, so it stays put
    using Msg = tui::Msg;
    using Cmd = tui::Cmd;
    using Sub = jaal::Sub<Msg>;

    static Sub subscribe(const Model&) {
        using namespace std::chrono_literals;
        std::vector<Sub> subs;
        subs.push_back(core_stream<Sub, Msg>());
        if (ui().animating()) subs.push_back(Sub::every(120ms, msg::Animate{}));
        if (ui().bouncer.is_open()) subs.push_back(Sub::every(1000ms, msg::Second{}));
        return Sub::batch(std::move(subs));
    }

    template <class E>
        requires requires(Ui& u, const E& e) { u.input_event(e); }
    static std::optional<Msg> on(const Model&, const E& e) { return msg::Input{e}; }

    template <class M>
    static Cmd update(Model& m, M x) {
        Ui& u = ui();
        handle(u, x);
        if (nx_core_done()) return Cmd::quit();
        u.settle();
        // what the key just asked of the core (a socket, a timer) is GLib's
        if constexpr (!std::is_same_v<M, CoreReady>) nx_loop_wake();
        if (std::exchange(u.dirty, false)) ++m.frame;
        return Cmd::batch(std::exchange(u.effects, {}));
    }
    static void handle(Ui&, CoreReady) { run_core(); }
    static void handle(Ui& u, const msg::Input& i) {
        u.dirty = true;
        std::visit([&](const auto& e) { u.input_event(e); }, i.event);
    }
    static void handle(Ui& u, msg::Animate) { ++u.anim_frame; u.dirty = true; }
    static void handle(Ui& u, msg::Refresh) { u.dirty = true; }
    static void handle(Ui& u, msg::Second) { if (u.bouncer.tick()) u.dirty = true; }

    static std::uint64_t visual_hash(const Model& m) { return m.frame; }
    static maya::Element view(const Model&) { return ui().view(); }
};

}  // namespace
}  // namespace nx::tui

using namespace nx::tui;

extern "C" void nx_ui_run(void) {
    // hover underlines need bare-motion reports (mode 1003); a terminal
    // that handles them badly: hover=0 in tui.conf
    const char* hv = nx_core_tui_get("hover");
    const bool hover = !(hv && *hv && (hv[0] == '0' || hv[0] == 'f' || hv[0] == 'n'));
    // stderr is the screen: jaal's remarks go to GLib's debug log
    // (G_MESSAGES_DEBUG=all shows them), and a fault, which ends the program,
    // is said when the terminal is back
    std::string fault;
    jaal::run_options run;
    run.kernel.slow = [](std::string_view leaf, std::size_t, std::chrono::nanoseconds took) {
        g_debug("slow update: %.*s took %.1f ms", static_cast<int>(leaf.size()), leaf.data(),
                std::chrono::duration<double, std::milli>(took).count());
    };
    run.kernel.faults = [&fault](const jaal::fault& f) { fault = f.what; };
    (void)maya::run<App>({.title = "nexchat", .mouse = true, .hover_motion = hover}, std::move(run));
    if (!fault.empty()) std::fprintf(stderr, "nexchat: %s\n", fault.c_str());
    // however it ended, the pointer is the terminal's again
    if (ui().pointer_now != "default") { std::fputs("\x1b]22;default\x1b\\", stdout); std::fflush(stdout); }
}
