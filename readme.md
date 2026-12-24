# nexchat

**HexChat, continued.**

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/nexchat-dark.png">
  <img alt="nexchat: the channel tree on the left, a conversation with timestamps and coloured nicks in the middle, the user list with op and voice icons on the right" src="docs/screenshots/nexchat-light.png">
</picture>

nexchat is an IRC client for Linux, BSD, Windows and macOS. It's a continuation of [HexChat](https://github.com/hexchat/hexchat), which was archived in 2024.

That's the whole idea: the same HexChat you know, with the same layout, menus, dialogs and keybindings, with its windows drawn by [mayag](https://github.com/1ay1/mayag) instead of GTK (Metal on macOS, Direct3D on Windows; on Linux, under Wayland, the CPU draws it for now), and kept working. Nothing is redesigned for its own sake. See [ROADMAP.md](ROADMAP.md) for the plan and [docs/ux-reference](docs/ux-reference) for the screenshots every change is checked against.

Coming from HexChat:
- On first start, nexchat copies `~/.config/hexchat` (or `%APPDATA%\HexChat`) to `~/.config/nexchat`. Your HexChat folder is left as it is.
- Plugins and scripts keep working. The C API is unchanged (`hexchat-plugin.h`, or the new `nexchat-plugin.h`). Python can use `import hexchat` or `import nexchat`, Lua has both `hexchat` and `nexchat`, and Perl has `HexChat::` and `Nexchat::`.
- Your colours and text events (`colors.conf`, `pevents.conf`) work the same.

More in [docs/coming-from-hexchat.md](docs/coming-from-hexchat.md): what's different, what's new, and running both. Staying in your channels with nexchat closed (soju, ZNC, Ergo): [docs/bouncer.md](docs/bouncer.md).

### The manual

Everything else is in [the manual](docs/README.md), one page per subject, and on [the website](https://1ay1.github.io/nexchat/docs/) with search:

- Start: [install](docs/install.md), [quick start](docs/quick-start.md)
- Use: [the window](docs/window.md), [the terminal](docs/terminal.md), [keys and mouse](docs/keys.md), [commands](docs/commands.md), [settings and files](docs/settings.md)
- Features: [IRCv3](docs/ircv3.md), [bouncers](docs/bouncer.md), [security](docs/security.md), [alerts](docs/notifications.md), [file transfers](docs/dcc.md), [logs and search](docs/logging.md), [scripts and plugins](docs/scripts.md)
- Platforms: [Linux and BSD](docs/linux.md), [macOS](docs/macos.md), [Windows](docs/windows.md)
- Help: [coming from HexChat](docs/coming-from-hexchat.md), [questions and troubleshooting](docs/faq.md)
- Project: [building](docs/building.md), [architecture](docs/architecture.md), [terminal design](docs/tui-design.md), [roadmap](ROADMAP.md)

### In the terminal

`nexchat --tui` runs the same client in a terminal: the same servers, prefs and plugins, with the channel tree, the user list and the dialogs drawn as text. It fits any size, from an SSH session on a phone to a wide monitor. See [docs/terminal.md](docs/terminal.md) for how to use it and [docs/tui-design.md](docs/tui-design.md) for why it is the way it is.

<picture>
  <source media="(prefers-color-scheme: light)" srcset="docs/screenshots/tui-light.png">
  <img alt="nexchat --tui: the channel tree, a conversation with coloured nicks and the user list, drawn in a terminal" src="docs/screenshots/tui-dark.png">
</picture>

The HexChat documentation still applies: [docs](https://hexchat.readthedocs.org/en/latest/index.html), [Python API](https://hexchat.readthedocs.org/en/latest/script_python.html), [Perl API](https://hexchat.readthedocs.org/en/latest/script_perl.html).

## Install

```sh
# macOS and Linux
curl -fsSL https://1ay1.github.io/nexchat/install.sh | sh

# Windows, in PowerShell
irm https://1ay1.github.io/nexchat/install.ps1 | iex

# Homebrew (macOS)
brew install --cask 1ay1/nexchat/nexchat

# Arch Linux (AUR)
yay -S nexchat-git
```

No admin rights needed; run the same line again to update. The scripts check every download against the release's `SHA256SUMS.txt`. On Linux it installs the Flatpak (and tells you how to get `flatpak` if you don't have it).

Or download by hand from the [Releases page](https://github.com/1ay1/nexchat/releases/latest): Windows installer or portable zip, macOS `.dmg` (Apple Silicon), Linux `.flatpak`.

## Building

```sh
git submodule update --init
meson setup build
ninja -C build
meson test -C build   # needs -Dtext-frontend=true for the smoke tests
```

The graphical interface is C++26: it needs GCC 16 or clang 22. On macOS that's Homebrew's clang (`brew install meson llvm glib openssl@3`, then `CXX=$(brew --prefix llvm)/bin/clang++ meson setup build`). Without such a compiler, `-Dgui=disabled` builds the terminal UI alone. On Linux the window needs Wayland.

On macOS, `ninja -C build app` also makes a self-contained `build/nexchat.app` you can drag to Applications.

On Arch, `packaging/arch/nexchat-git` builds the latest master (`makepkg -si` in that folder). It installs next to HexChat without conflicts.

More in [docs/building.md](docs/building.md): every option, the tests, Windows.

### The website

`python3 site/build.py` (it needs the `markdown` package) writes the site to `_site/`: the home page from `site/_home.html`, and the manual from `docs/*.md`. It fails on a link that goes nowhere. `.github/workflows/pages.yml` publishes it when `site/` or `docs/` change on master.

### Making a release

Set the version in `meson.build`, commit, then tag and push it:

```sh
git tag v0.1.0 && git push origin v0.1.0
```

`.github/workflows/release.yml` builds every package (`osx/make-dmg.sh`, `win32/package.sh` for the installer and the portable zip, the Flatpak and a source tarball) and publishes them as a GitHub Release with checksums.

`NEXCHAT_SHOT=out.png build/src/nexchat/nexchat ...` draws the window into a file instead of opening it.

---

<sub>
X-Chat ("xchat") Copyright (c) 1998-2010 By Peter Zelezny.  
HexChat ("hexchat") Copyright (c) 2009-2014 By Berke Viktor.
</sub>

<sub>
This program is released under the GPL v2 with the additional exemption
that compiling, linking, and/or using OpenSSL is allowed. You may
provide binary packages linked to the OpenSSL libraries, provided that
all other requirements of the GPL are met.
See file COPYING for details.
</sub>
