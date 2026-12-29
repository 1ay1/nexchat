// SPDX-License-Identifier: MIT
#include "window.hpp"

namespace nx::next {

int window_main(int argc, char** argv) {
    int code = 0;
    auto options = parse_options("nexchat", argc, argv, code);
    if (!options) return code;
#ifdef NX_SESSION_BUS
    if (options->existing)
        if (const auto done = remote::hand_over(*options)) return *done;
    const bool desktop_too = session::desktop_test();
#else
#ifdef _WIN32
    if (options->existing)
        if (const auto done = desktop::hand_over(*options)) return *done;
#endif
    constexpr bool desktop_too = false;
#endif
    const std::filesystem::path dir{options->dir};
    Window::options = std::move(*options);

    // the size and the look, before there's a window
    app::load_terminal(store::read_file(dir / "tui.conf").value_or(""));
    Window::prefs = app::Prefs{store::Conf::parse(store::read_file(dir / "hexchat.conf").value_or("")), "", ""};
    static app::Core::Model early;
    early.prefs = Window::prefs;
    app::shell().core = &early;

    mayag::AppConfig cfg;
    cfg.title = "nexchat";
    cfg.app_id = "io.github.nexchat";
    const int width = nx_core_pref_int("gui_win_width"), height = nx_core_pref_int("gui_win_height");
    cfg.size = {static_cast<float>(width > 200 ? width : 800), static_cast<float>(height > 150 ? height : 500)};
    cfg.min_size = gui::window_min_size("main");
    cfg.fonts = gui::fonts();
    cfg.log_renderer = false;
    cfg.catch_exceptions = false;
    if (const char* png = std::getenv("NEXCHAT_SHOT")) return shot(png, std::move(cfg));
    if (std::getenv("NEXCHAT_SELFTEST") && !desktop_too) return self_test(std::move(cfg));
    gui::w().native = true;
    desktop::look();
#ifdef NX_SESSION_BUS
    if (desktop_too) return desktop_test(std::move(cfg));
#endif
    return mayag::run<Window>(std::move(cfg));
}

}  // namespace nx::next
