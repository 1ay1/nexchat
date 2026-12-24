# The nexchat manual

Everything nexchat does, one page per subject, written to be read from the top by someone new to it.

nexchat is an IRC client for Linux, BSD, Windows and macOS: a window on the desktop and, with `nexchat --tui`, the same client in a terminal. It continues [HexChat](https://hexchat.github.io/), so the layout, menus, keys, config files and scripts are the ones HexChat users know.

## Where to start

| If you | Read |
| --- | --- |
| have never used IRC | [Quick start](quick-start.md), after [Install](install.md) |
| come from HexChat | [Coming from HexChat](coming-from-hexchat.md): what carries over, what changed |
| want to stay online with nexchat closed | [Bouncers](bouncer.md) |
| work over SSH, or have no desktop | [In the terminal](terminal.md) |
| are looking for one command, key or setting | [Commands](commands.md), [Keyboard and mouse](keys.md), [Settings and files](settings.md) |
| have a problem | [Questions and troubleshooting](faq.md) |

## Start

- [Install](install.md): every way to get nexchat, and how to update or remove it.
- [Quick start](quick-start.md): from the first window to your first channel.

## Use

- [The window](window.md): the parts of the desktop window, its menus and dialogs.
- [In the terminal](terminal.md): `nexchat --tui`, the same client drawn as text.
- [Keyboard and mouse](keys.md): every shortcut, and how to change them.
- [Commands](commands.md): every `/command`, grouped by what it is for.
- [Settings and files](settings.md): Preferences, `/set`, the config folder, command-line options.

## Features

- [IRCv3 and modern IRC](ircv3.md): history, replies, typing notices, read markers and the rest.
- [Bouncers](bouncer.md): soju, ZNC and Ergo, so you stay in your channels.
- [Security and privacy](security.md): TLS, SASL, proxies, FiSH, and what nexchat tells others about you.
- [Alerts and notifications](notifications.md): highlights, desktop notifications, the tray icon, sounds.
- [File transfers and direct chat](dcc.md): DCC.
- [Logs, scrollback and search](logging.md): what is kept, where, and how to find things in it.
- [Scripts and plugins](scripts.md): Python, Perl, Lua and C, with the HexChat API.

## Platforms

- [Linux and BSD](linux.md): Wayland, notifications, the portal, the tray, Flatpak.
- [macOS](macos.md): the menu bar, the app bundle, the terminal command.
- [Windows](windows.md): the installer, the portable zip, `irc://` links.

## Help

- [Coming from HexChat](coming-from-hexchat.md): the differences, on one page.
- [Questions and troubleshooting](faq.md): short answers, and fixes for common problems.

## Project

- [Build from source](building.md): requirements, options, tests, releases.
- [Architecture](architecture.md): how the core, the window and the terminal fit together.
- [Terminal design](tui-design.md): why the terminal client looks and behaves as it does.
- [Roadmap](../ROADMAP.md): what is left to do.
- [UX reference](ux-reference/README.md): the HexChat screenshots every change is checked against.

The same pages are on the website, with search: <https://1ay1.github.io/nexchat/docs/>.
