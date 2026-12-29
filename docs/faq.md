# Questions and troubleshooting

Short answers to common questions about nexchat, then fixes for problems people run into.

## Questions

### Is HexChat discontinued?

HexChat was archived in 2024. nexchat is a continuation of it: the same layout, menus, dialogs and keybindings, kept working.

### Can I keep my HexChat setup?

Yes. The first time nexchat starts, it copies your HexChat folder to its own: networks, settings, colors, scripts, logs, scrollback and sounds. It is a copy, so HexChat keeps working. See [Coming from HexChat](coming-from-hexchat.md).

### Can I run both?

Yes. nexchat and HexChat can be installed and running at the same time. They use different folders, different program names and a different D-Bus name.

### Is it free?

Yes. nexchat is free and open source software under the MIT license. The downloads are on [GitHub Releases](https://github.com/1ay1/nexchat/releases/latest).

### Which platforms does it run on?

Linux, BSD, Windows and macOS. There are ready-made packages for macOS 13.3 or later (Apple Silicon and Intel), Windows (64-bit, x64 and Arm: an installer and a portable zip) and Linux (x86_64 and aarch64: a Flatpak, a `.deb`, an `.rpm`, an `.apk`, an Arch package and a `.tar.gz`). Elsewhere, [build from source](building.md).

Each system has its own page: [Linux and BSD](linux.md), [macOS](macos.md), [Windows](windows.md).

### Does it need GTK?

No. HexChat's windows were drawn by GTK2. nexchat draws its own window, so there is no GTK to install.

### Does it work on X11?

The window doesn't: on Linux it needs a Wayland session. On X11, run the terminal client, `nexchat --tui`, in a terminal window. See [Linux and BSD](linux.md).

### Can I use it over SSH?

Yes, with the terminal client. It is the same client drawn as text, with the same networks, settings and scripts, and it fits any terminal size.

```sh
nexchat --tui
```

The Linux Flatpak and the Windows build don't have it. See [the terminal client](terminal.md).

### Does it support IRCv3?

Yes. IRCv3 is the set of modern additions to IRC. Among them nexchat has chat history, read markers shared between your devices, replies, reactions, typing notices, messages of several lines and deleted messages, where the server supports them. See [IRCv3](ircv3.md).

### Does it work with bouncers?

Yes. A bouncer is a program that stays connected to IRC for you while your client is closed. nexchat works with soju and ZNC, can run a soju for you, and can use a network that keeps you connected itself (Ergo). See [the bouncer manual](bouncer.md).

### Do my scripts and plugins work?

Yes. The plugin interface is HexChat's, unchanged. Python, Perl and Lua scripts written for HexChat run as they are, and so do compiled plugins built for HexChat 2.16. Not every package has every language: see "A script does not load" below, and [scripts](scripts.md).

### Where are my settings?

| System | Folder |
|---|---|
| Linux, BSD, macOS | `~/.config/nexchat` |
| Linux Flatpak | normally `~/.var/app/io.github.nexchat/config/nexchat` |
| Windows | `%APPDATA%\nexchat` |
| Windows, portable zip | `config`, inside the unzipped folder |

nexchat prints the folder it uses:

```sh
nexchat -u
```

[Settings and files](settings.md) says what each file is.

### How do I update?

If you installed with the one-line script, run the same line again. With Homebrew or the AUR, update it the way you update your other packages. If you downloaded by hand, download the new file and install it the same way.

Your settings are not touched by an update. See [Install](install.md).

### How do I report a bug?

Report it on the project's GitHub page, [github.com/1ay1/nexchat](https://github.com/1ay1/nexchat). Say which system you are on, how you installed nexchat, and the version:

```sh
nexchat -v
```

It helps to say whether the problem also happens with a clean profile (see the end of this page).

## Troubleshooting

### No window opens on Linux

The window needs a Wayland session. Started from a terminal without one, nexchat prints `mayag: could not open a window`. Log in to a Wayland session, or run `nexchat --tui`.

### `nexchat --tui` says it was built without the terminal UI

The message is `nexchat: this one was built without the terminal UI`. The Linux Flatpak and the Windows build have no terminal client. On Linux use [one of the packages](install.md#packages) or [build from source](building.md). The macOS app has it.

### macOS won't open the app

The app is not notarised yet. If you downloaded the `.dmg` by hand, right-click nexchat in Applications and choose Open the first time. See [macOS](macos.md).

### My HexChat settings were not copied

The copy only happens when nexchat's own folder doesn't exist yet. To copy again, close nexchat, delete or rename its folder (`~/.config/nexchat`, or `%APPDATA%\nexchat` on Windows) and start it again. Starting with `-d` copies nothing. The Flatpak runs in a sandbox and keeps its settings in its own folder (see "Where are my settings?").

### No notifications

- Check the "Show notifications on" switches in Preferences > Alerts.
- "No alerts while you're looking at the window", "No alerts while you're away" and "Notifications only while the window is hidden" hold them back.
- Check that Pause Notifications in the tray icon's menu is off.
- On Linux, something on your desktop has to provide the notification service, or `notify-send` has to be installed. See [Linux and BSD](linux.md).
- On Windows, desktop notifications are not shown yet. See [Windows](windows.md).

### No tray icon on GNOME

nexchat's tray icon is a StatusNotifierItem. GNOME shows those with the AppIndicator extension. Also check "Enable system tray icon" in Preferences > Alerts. On Linux the window can't be hidden behind the icon: Wayland gives a program no way to do that.

### A file dialog asks me to type a path

On Linux this means no desktop portal with a file chooser is running. See [Linux and BSD](linux.md).

### No beep on Linux

The beep is the sound file `/usr/share/sounds/freedesktop/stereo/bell.oga`. Where that file is missing, nexchat stays silent.

### A script does not load

Check that your package has the plugin for that language:

| Package | Lua | Perl | Python |
|---|---|---|---|
| Arch (`nexchat-git`) | Yes | Yes | Yes |
| Linux Flatpak | Yes | No | Yes |
| Linux `.deb`, `.rpm`, `.apk`, Arch package, `.tar.gz` | Yes | No | Yes, with Python 3.9 or later on your system |
| Windows | Yes | No | Yes |
| macOS app | No | No | No |

Then check where the script is. Scripts in the `addons` folder inside your settings folder load at startup. This prints the folder plugins are loaded from:

```sh
nexchat -p
```

Scripts are not loaded when nexchat is started with `-n`.

### Starting with a clean profile

To find out whether a problem comes from your settings or scripts, start nexchat with an empty settings folder. `-d` uses the folder you name and copies nothing from HexChat. Your real settings are not touched.

```sh
nexchat -d /tmp/nexchat-test
```

To keep your settings but start without connecting and without plugins or scripts:

```sh
nexchat -a -n
```
