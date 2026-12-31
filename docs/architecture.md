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
  irc/             the protocol: parsing, capabilities, logging in. No socket, no clock
  net/             a connection, as a jaal stream; proxies, TLS, web fetches, identd
  client/          networks, tabs, people, messages and commands: a pure model
  store/           the config files, HexChat's
  bouncer/         a soju of our own, and finding out what a server is
  dcc/             file transfers and direct chats
  dbus/            as much D-Bus as a Linux desktop needs asked
  keyring/         passwords in the system's keyring, for who wants that
  app/             Core: all of it as one jaal program, the UIs' child
    shell/           between Core and bridge.h: what it says, told to the UI; what the UI asks
  plugin/          hexchat-plugin.h, and who runs the plugins
  next/            the program
    main.cpp         chooses the window, or the terminal with --tui
    window.*         the window's jaal program, with Core as its child
    terminal.cpp     the terminal's
    text.cpp         nexchat-text, without a screen, for the tests
    desktop-*        the tray, notifications and file chooser of each system
    remote.*         one instance, and scripts from outside (D-Bus)
  fe-core/         what both UIs share
    bridge.h         the C ABI: nx_ui_* (core tells UI), nx_core_* (UI asks core)
    bridge-bnc.h     the same for the bouncer window
    lists.h          the editable lists, sounds, colours
    image/           pictures linked to: PNG, JPEG, GIF and WebP to pixels
    gen-ui.py        gives each UI's nx_ui_* names of their own, for one binary
  fe-mayag/        what's in the window
  fe-maya/         what's in the terminal
    app/             app.hpp / ui.hpp say what's in each file
      keys.cpp mouse.cpp menus.cpp ...
      macmenu.cpp      the same menus, in the Mac's menu bar
      hooks.cpp        nx_ui_*: what the core tells it
      windows/         Preferences, the Network List, the tools
    widgets/         its kit; knows maya or mayag, not nexchat
plugins/           Lua, Python, Perl, FiSH and the small ones: hexchat-plugin.h is all they know
```

## The rules

- **What's in a UI never includes a core header.** A tab is an opaque `nx_key`,
  and everything shown crosses `bridge.h` by value.
- **`irc`, `client` and `dcc`'s model do nothing by themselves.** Lines and
  typed text go in; lines to send and events to show come out. Their tests need
  no network and no waiting.
- **One jaal.** maya and mayag each carry a jaal submodule of their own; it
  isn't checked out. Both build on `third_party/jaal`.
- **One thread.** Everything that changes the model runs in `update`, on the
  main thread. What takes time is jaal's: a connection is a stream, the clock a
  timer, a file is read or written in a task, and each comes back as a message.
- **Plugins run in the middle of an update** (`src/app/hooks.hpp`): when a
  function of theirs returns, what it did is done.

## From a line to the screen

```
net::run_link (its own thread) ─ FromLink ─► Core::update
   plugins see the line first          src/plugin
   Hub::on_link                        src/client: events come out
   Core tells what happened            src/app/shell/show.cpp
   narrate() makes the text event      src/app
   nx_ui_print()                       src/fe-maya or src/fe-mayag
jaal draws once, however much came in
```

## Building

`src/fe-core/meson.build` checks the compiler (C++26: GCC 16 or clang 22) and
builds jaal; each UI's `meson.build` adds its own library. `-Dgui=` and
`-Dtui=` turn either off.
