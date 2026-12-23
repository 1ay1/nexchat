# How nexchat is put together

nexchat has one core and two faces: a window drawn with
[mayag](https://github.com/1ay1/mayag), and the terminal (`nexchat --tui`)
drawn with [maya](https://github.com/1ay1/maya). Both are
[jaal](https://github.com/xibe-ai/jaal) programs: messages in, an `update`
that changes the model, a `view` that draws it.

```
third_party/
  jaal/            the runtime of both: loop, timers, threads, effects
  maya/            draws in the terminal
  mayag/           draws in a window

src/
  common/          the core, HexChat's: servers, sessions, text events, plugins
  fe-core/         what both UIs share, and nothing that draws
    bridge.h         the C ABI: nx_ui_* (core tells UI), nx_core_* (UI asks core)
    bridge-bnc.h     the same for the bouncer window
    lists.h          the editable lists, sounds, colours
    glue/            fe.h's fe_* functions, and nx_core_*
    runtime/         GLib's loop as a jaal stream; the start and the end
    notify/          when to show a desktop notification
    image/           link previews: fetch and decode
    gen-ui.py        gives each UI's nx_ui_* names of their own, for one binary
  nexchat/         the program: chooses the window, or the terminal with --tui
  fe-mayag/        the window
  fe-maya/         the terminal
    app/             the program: app.hpp / ui.hpp say what's in each file
      launch.c         before the UI starts
      keys.cpp mouse.cpp menus.cpp ...
      macmenu.cpp      the same menus, in the Mac's menu bar
      hooks.cpp        nx_ui_*: what the core tells it
      windows/         Preferences, the Network List, the tools
    widgets/         its kit; knows maya or mayag, not nexchat
    platform/        (the window) macOS, Windows, the Linux desktop
  fe-text/         nexchat-text, a bare line client for tests
```

## The rules

- **A UI never includes a core header.** A tab is an opaque `nx_key`, and
  everything shown crosses `bridge.h` by value. `fe-core` never draws.
- **One jaal.** maya and mayag each carry a jaal submodule of their own; it
  isn't checked out. Both build on `third_party/jaal`.
- **The core runs on the main thread**, inside `update`. Nothing else touches
  it.

## GLib's loop inside jaal's

The core is written for GLib's main loop, and jaal owns the thread. So GLib is
one more source of messages (`fe-core/runtime`):

1. A helper thread waits on GLib's file descriptors and timers.
2. When something is ready it sends `CoreReady`, and holds off.
3. `update(CoreReady)` dispatches GLib on the main thread. The core calls
   `nx_ui_*`, which change the model.
4. jaal draws once, however much came in.

The main thread owns GLib's context the whole time, or GLib wouldn't wake the
helper for work that another thread adds (`tests/loop-wake.c`).

## Building

`src/fe-core/meson.build` checks the compiler (C++26: GCC 16 or clang 22) and
builds jaal; each UI's `meson.build` adds its own library. `-Dgui=` and
`-Dtui=` turn either off.
