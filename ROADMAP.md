# nexchat roadmap

nexchat is HexChat, continued: the same window layout, menus, dialogs, keys, text events, config files and plugin API. The window is drawn by mayag (`src/fe-mayag`), the terminal by maya (`src/fe-maya`), both on one core (see [docs/architecture.md](docs/architecture.md)).

Every change is checked against one question: **would a HexChat user notice?** If yes, it's a bug, or it's on purpose and written down in [docs/coming-from-hexchat.md](docs/coming-from-hexchat.md).

This file is what's left to do. What's been done, and how, is in the git history (up to 0.3.2 this file was the diary of the GTK port).

## The core

Until 0.4.4 nexchat ran on HexChat's core and GLib. Both are gone: the core is `src/irc`, `src/net`, `src/client`, `src/store`, `src/dcc`, `src/bouncer` and `src/app` ([docs/architecture.md](docs/architecture.md)). What's still to do:

- [ ] Windows and macOS: the new desktop code (`src/next/desktop-windows.cpp`, `desktop-mac.cpp`) has never run there.
- [ ] Translations. HexChat's went with its core: what nexchat says is English only.
- [ ] `src/app/shell` and `bridge.h` go once both UIs read Core's model themselves.

## The window

- [ ] Try it on Linux (Wayland) and Windows. It was written and tested on macOS.
- [ ] Hiding the window behind the tray icon on Linux (Wayland has no way to; the icon and its menu are there).
- [ ] Tabs in windows of their own (detach and attach).
- [ ] Input methods (Chinese, Japanese, Korean) and screen readers.
- [ ] Uploading a file to the bouncer's file host. The core can (`tests/fake_filehost.py` plays the host).
- [ ] Remember where the window was, where the system allows it (Wayland doesn't).

## IRC

What the protocol has and nexchat doesn't use yet ([docs/ircv3.md](docs/ircv3.md) is what it does):

- [ ] Avatars as pictures in the window (`draft/metadata-2`): a nick's menu opens the link in the browser; the terminal draws it.
- [ ] A bot's `/me` is not marked: its name is in the text, not in the nick column.
- [ ] History lines already shown are told by their id, or by time and text within the second asked from. After a restart there are no ids: a line the server changed in between would be shown twice.
- [ ] `draft/metadata-2`: a channel's display name and avatar are only in `/metadata #channel`; when many people join within seconds, only the first four are asked about.
- [ ] A channel joined for the first time shows who came and went before (where the server replays that), also when nothing was said.

## The network

- [ ] The send queue's pace is by the kind of server (a line every two seconds; one a second where it speaks `message-tags`), not measured: a server that takes more (Ergo: two a second) gets no more.

## Releases

- [ ] A notarised macOS build (needs a Developer ID).
- [ ] The AUR package `nexchat-git` (`packaging/arch/nexchat-git`): keep it building.

## Rules for every change

- One area at a time, and it builds and passes the tests.
- Before and after pictures for anything the user sees (`NEXCHAT_SHOT=out.png`).
- A new behaviour gets a preference, and the default stays HexChat's unless that was broken.
- Plugin API and config files stay compatible.
