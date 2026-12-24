# nexchat roadmap

nexchat is HexChat, continued: the same window layout, menus, dialogs, keys, text events, config files and plugin API. The window is drawn by mayag (`src/fe-mayag`), the terminal by maya (`src/fe-maya`), both on one core side (`src/fe-core`, see [docs/architecture.md](docs/architecture.md)).

Every change is checked against one question: **would a HexChat user notice?** If yes, it's a bug, or it's on purpose and written down in [docs/coming-from-hexchat.md](docs/coming-from-hexchat.md). What HexChat looks like is in [docs/ux-reference](docs/ux-reference/README.md).

This file is what's left to do. What's been done, and how, is in the git history (up to 0.3.2 this file was the diary of the GTK port).

## The window

- [ ] Try it on Linux (Wayland) and Windows. It was written and tested on macOS.
- [ ] Hiding the window behind the tray icon on Linux (Wayland has no way to; the icon and its menu are there).
- [ ] Tabs in windows of their own (detach and attach).
- [ ] The system's file chooser on Windows. A path is typed there; macOS has the real one, and Linux its portal's (a path is typed where there's no portal).
- [ ] Input methods (Chinese, Japanese, Korean) and screen readers.
- [ ] Uploading a file to the bouncer's file host. The core can (`tests/fake_filehost.py` plays the host).
- [ ] Remember where the window was, where the system allows it (Wayland doesn't).

## IRC

What the protocol has and nexchat doesn't use yet ([docs/ircv3.md](docs/ircv3.md) is what it does):

- [ ] `labeled-response`: an answer shown in the tab that asked.
- [ ] `draft/metadata-2`: avatars and display names.
- [ ] Bots are marked in the user list, not next to what they say.
- [ ] Joins and parts in history are one line each, also where live ones are grouped, when they come on top (scrolling up).
- [ ] History asked by time (`MSGREFTYPES=timestamp`) is to the second: a page that ends inside a busy second repeats that second's lines.

## Releases

- [ ] A notarised macOS build (needs a Developer ID).
- [ ] The AUR package `nexchat-git` (`packaging/arch/nexchat-git`): keep it building.

## Rules for every change

- One area at a time, and it builds and passes the tests.
- Before and after pictures for anything the user sees (`NEXCHAT_SHOT=out.png`).
- A new behaviour gets a preference, and the default stays HexChat's unless that was broken.
- Plugin API and config files stay compatible.
