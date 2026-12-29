// SPDX-License-Identifier: MIT
// nexchat is one program with two UIs: a window (window.cpp), and with --tui,
// or run as nexchat-tui, the terminal (terminal.cpp). Here one is chosen; from
// then on what's told to "the UI" goes to that one (ui-calls.c, made by
// ../fe-core/gen-ui.py).

#include <cstdio>
#include <string_view>

#include "bridge.h"

extern "C" int nx_ui_is_tui;

namespace nx::next {
int window_main(int argc, char** argv);
int terminal_main(int argc, char** argv);
}  // namespace nx::next

int main(int argc, char** argv) {
    std::string_view name = argc > 0 ? argv[0] : "";
    name.remove_prefix(name.find_last_of("/\\") + 1);
    nx_ui_is_tui = name.starts_with("nexchat-tui");
    for (int i = 1; i < argc; ++i)
        if (std::string_view{argv[i]} == "--tui") nx_ui_is_tui = 1;
#ifndef HAVE_GUI
    nx_ui_is_tui = 1;
#endif
    if (nx_ui_is_tui) {
#ifdef HAVE_TUI
        return nx::next::terminal_main(argc, argv);
#else
        return std::fputs("nexchat: this one was built without the terminal UI\n", stderr), 1;
#endif
    }
#ifdef HAVE_GUI
    return nx::next::window_main(argc, argv);
#endif
}
