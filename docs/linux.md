# nexchat on Linux and BSD

How nexchat fits a Linux or BSD desktop: Wayland, notifications, the file chooser, the tray icon, Flatpak and common problems.

## What the window needs

The window needs a Wayland session. Wayland is the display system of most current Linux desktops: a program asks the compositor, the program that puts windows on the screen, to show its window. nexchat has no X11 window. On a machine that only has X11, or has no display at all, use the terminal client (see below).

| Needs | What for |
|---|---|
| A Wayland compositor | The window. |
| `libwayland-client`, `libxkbcommon` | Loaded when the window opens. |
| OpenSSL | TLS (encryption). The release's packages have it built in. |
| A D-Bus session bus | Notifications, the file chooser, light and dark, the tray icon. |
| Enchant 2 (optional) | Spell checking. Without it, spelling is off. |
| `libturbojpeg`, `libwebpdemux` (optional) | JPEG and WebP [pictures](window.md#pictures). PNG and GIF need neither. |

nexchat does not use GTK. How to install it is in [Install](install.md).

> [!NOTE]
> nexchat was written and tested on macOS. Trying it on Linux is still an open item on the roadmap, so you may meet rough edges. Please report them.

## Drawing and scaling

The window is drawn on the GPU, with Vulkan. Where there is no Vulkan driver, nexchat draws on the CPU instead, and looks the same. `MAYAG_BACKEND=software nexchat` makes it do so, which is worth a try if the window looks wrong.

The window follows the scale the compositor asks for, on HiDPI screens too. Where the compositor supports fractional scaling (a scale such as 125% or 150%), nexchat draws at exactly that scale. Otherwise it uses the whole-number scale.

Where the compositor draws title bars, the window gets one. Where it doesn't, the edges of the window still resize it. The compositor decides where the window opens, so its position is not remembered.

## The app id

The window's app id is `io.github.nexchat`. The desktop uses it to find nexchat's name and icon for the taskbar, from the file `io.github.nexchat.desktop`.

Window rules in compositors such as sway and Hyprland match on the same id.

## Notifications

Notifications go to the desktop's own notification service over D-Bus (`org.freedesktop.Notifications`). D-Bus is how programs on a Linux desktop talk to each other. No helper program is needed.

- A notification shows nexchat's name and icon.
- Click it to open the chat it is about. The window comes to the front.
- When you switch to a chat, or come back to the window with that chat in front, its notifications are taken down.
- If no notification service answers, nexchat tries the `notify-send` command instead. A click on one of those doesn't open the chat.

Which messages notify you is set in Preferences > Alerts. See [notifications](notifications.md).

## Choosing files

When nexchat asks for a file or a folder, it opens your desktop's own file chooser. It asks for it through the desktop portal (`xdg-desktop-portal`), a service that lets a program use the desktop's dialogs.

If there is no portal, nexchat asks you to type the path instead. Choosing a folder needs version 3 of the portal's file chooser. With an older one, the path is typed.

## Light and dark

nexchat reads the desktop's light or dark setting from the portal and switches when you change it. Without a portal it starts light.

To fix it yourself, open Preferences > Theme and set "Light or dark" to Light or Dark instead of System.

## The tray icon

The tray icon is a StatusNotifierItem, the kind of tray icon that KDE, waybar, swaybar and xfce4-panel show. GNOME shows it with the AppIndicator extension. Its switch is "Enable system tray icon" in Preferences > Alerts.

The icon gets an envelope when there are new messages and a mark when someone mentions you. Its tooltip says how many messages are waiting and where.

| Menu item | What it does |
|---|---|
| A chat with new messages (up to nine) | Opens that chat and brings the window forward. |
| Change Status > Away, Back | Marks you away or back on every connected network. |
| Pause Notifications | Stops desktop notifications until you untick it. |
| Blink On | Which messages change the icon: channel messages, private messages, mentions. |
| Network List, Preferences | Opens that window and brings nexchat forward. |
| Quit nexchat | Quits. |

> [!NOTE]
> The window can't be hidden behind the tray icon on Linux: Wayland gives a program no way to do that. It is on the roadmap. The icon and its menu work.

## Selecting and pasting

Linux desktops have a second clipboard called the primary selection: whatever you select with the mouse can be pasted with a middle click.

- Select text in the chat, and a middle click pastes it, in nexchat or in any other program.
- A middle click in the input box pastes what is selected anywhere on the desktop. Like every paste, it waits in the input box until you press <kbd>Enter</kbd>.

## Dialogs

Preferences, the Network List and the other dialogs are windows of their own. Each one tells the compositor that it belongs to the main window, so in a tiling window manager it floats above the main window and is not tiled next to it.

## Links

nexchat's desktop file registers it for `irc://` and `ircs://` links, so a click on one in a browser can open nexchat. In builds with D-Bus the link goes to the nexchat that is already running. You can do the same from a shell:

```sh
nexchat --existing irc://server:port/channel
```

The desktop file also has an "Open Safe Mode" action. It starts nexchat without connecting and without loading plugins, the same as `nexchat --no-auto --no-plugins`.

## Flatpak

The Flatpak (`io.github.nexchat`) runs in a sandbox with these permissions:

| Permission | What for |
|---|---|
| Wayland | The window. There is no X11 permission. |
| Graphics device | Drawing. |
| Network | IRC. |
| PulseAudio | Sound. |
| Your Downloads folder | Reading and writing files there. Other files are picked with the portal's file chooser. |
| Talking to the notification service and the tray | Notifications and the tray icon. |
| Talking to media players (MPRIS) | Asking a player what it is playing. |

Things to know:

- Settings are inside the sandbox, normally in `~/.var/app/io.github.nexchat/config/nexchat`, not in `~/.config/nexchat`. `flatpak run io.github.nexchat -u` prints the folder.
- It is built with the Lua and Python script plugins, without Perl.
- It has no terminal client.
- There are packages for x86_64 and, from 0.5.0 on, aarch64.

## The terminal client

`nexchat --tui` runs the same client inside a terminal, with the same networks, settings and scripts. It needs no Wayland and no display, so it is the one to use on X11, on a server, or over SSH.

```sh
nexchat --tui
```

The [Linux packages](install.md#packages) and builds from source have it. The Flatpak doesn't. See [the terminal client](terminal.md).

## BSD

There is no BSD package: [build from source](building.md). The window's Wayland code is written for Linux and FreeBSD. The tray icon and `--existing` use D-Bus the same way as on Linux.

## Troubleshooting

| Problem | What to do |
|---|---|
| No window opens. Started from a terminal, it prints `mayag: could not open a window`. | No Wayland compositor was found. Log in to a Wayland session, or run `nexchat --tui`. |
| `nexchat: this one was built without the terminal UI` | That build has no terminal client (the Flatpak, for example). Use [one of the packages](install.md#packages) or build from source. |
| No notifications | Check the "Show notifications on" switches in Preferences > Alerts, and that Pause Notifications in the tray menu is off. "No alerts while you're looking at the window" and "Notifications only while the window is hidden" also hold them back. Something on your desktop has to provide `org.freedesktop.Notifications`, or `notify-send` has to be installed. |
| No tray icon | Turn on "Enable system tray icon". Your panel has to show StatusNotifierItem icons. On GNOME, install the AppIndicator extension. |
| A file dialog asks me to type a path | No desktop portal (`xdg-desktop-portal`) with a file chooser is running. Type the path, or set up the portal for your desktop. |
| nexchat stays light on a dark desktop | The portal didn't answer. Set "Light or dark" to Dark in Preferences > Theme. |
| No beep | The beep is the file `/usr/share/sounds/freedesktop/stereo/bell.oga`. Where it is missing, nexchat stays silent. |
| The window opens in a different place each time | The compositor places it. Wayland doesn't let a program remember its position. |

More in [Questions and troubleshooting](faq.md).
