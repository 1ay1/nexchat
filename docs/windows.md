# nexchat on Windows

What nexchat needs on Windows and how it behaves there: the installer, the portable zip, the tray icon, spelling and what is missing.

## What it needs

| | |
|---|---|
| Windows | Windows 10 or later, 64-bit. There are packages for x64 and, from 0.5.0 on, for Windows on Arm. |
| Admin rights | Not needed. The installer installs for your user by default. |

> [!NOTE]
> nexchat was written and tested on macOS. Trying it on Windows is still an open item on the roadmap, so you may meet rough edges. Please report them.

## Installing

In PowerShell, one line installs or updates it:

```powershell
irm https://1ay1.github.io/nexchat/install.ps1 | iex
```

The script downloads the installer, checks it against the release's checksums and runs it silently for your user. If nexchat is running, it is closed and reopened. [Install](install.md) has the details, including how to install a certain version.

You can also download from [GitHub Releases](https://github.com/1ay1/nexchat/releases/latest). There are two files:

| | Installer (`-setup.exe`) | Portable (`-portable.zip`) |
|---|---|---|
| How to start | From the Start menu | Unzip it anywhere, run `nexchat.bat` |
| Start menu entry | Yes | No |
| Desktop icon | Offered | No |
| `irc://` links | Offered | No |
| Settings are kept in | `%APPDATA%\nexchat` | `config`, inside the unzipped folder |
| Removing it | Settings > Apps | Delete the folder |

Portable means it installs nothing and keeps its settings in its own folder, next to the program.

> [!NOTE]
> The installer isn't signed yet, so Windows SmartScreen may say it is an unrecognized app.

## Coming from HexChat

On first start nexchat copies `%APPDATA%\HexChat` to `%APPDATA%\nexchat`. HexChat keeps working, and the two don't affect each other. See [Coming from HexChat](coming-from-hexchat.md).

## Drawing

The window is drawn on the GPU with Direct3D 11. If no GPU can be used, as in some virtual machines and remote desktop sessions, nexchat draws on the CPU instead.

To make it draw on the CPU, set the environment variable `MAYAG_BACKEND` to `software` where nexchat is started from:

```powershell
$env:MAYAG_BACKEND = 'software'
```

## Light and dark

nexchat follows Windows' light or dark setting for apps. To fix it, set "Light or dark" in Preferences > Theme to Light or Dark instead of System.

## Links

The installer offers to make nexchat the program for `irc://` and `ircs://` links. The install script sets this up. Such a link then opens in the nexchat that is running, or starts one.

## The tray icon

nexchat can put an icon in the notification area, next to the clock. The icon gets an envelope when there are new messages and a mark when someone mentions you.

- A left click shows or hides the window.
- A right click opens its menu: the chats with new messages, Away and Back, Pause Notifications, the Network List, Preferences and Quit.

These are in Preferences > Alerts, under Tray Behavior:

| Setting | What it does |
|---|---|
| Enable system tray icon | Shows the icon. |
| Close to tray | Closing the window hides it. The tray icon brings it back. |
| Away while in the tray | Sets you away when the window hides to the tray, and back when it shows. |
| Blink tray icon | Lets the icon blink while something waits. |
| Blink tray on channel, private or highlighted messages | Which messages change the icon. |

## Alerts

On Windows, nexchat tells you about messages with a notification, the tray icon and a beep. A click on a notification opens its chat. Notifications belong to the tray icon: if you turned the icon off, it appears for as long as a notification is shown.

See [notifications](notifications.md) for what the alert settings mean.

## Spell checking

nexchat uses the spell checker built into Windows, so there is nothing to install. It checks in the languages you use in Windows: your display languages and your keyboard layouts. A word is marked wrong only if it is wrong in every one of them.

## Scripts

The Windows build comes with the Lua and Python script plugins, and with Python itself, so there is nothing to install. It has no Perl plugin. Put scripts in the `addons` folder inside your settings folder to load them at startup. See [scripts](scripts.md).

## Where things are

| | Folder |
|---|---|
| Installed | `%APPDATA%\nexchat` |
| Portable | `config`, inside the unzipped folder |

[Settings and files](settings.md) lists what is in the folder.

## Removing it

Uninstall nexchat in Settings > Apps. Your settings and logs stay in `%APPDATA%\nexchat`. Delete that folder too if you want them gone. For the portable build, delete its folder.

## What is not there yet

| Missing | What to do |
|---|---|
| Answering in a notification | Click it and answer in the window. |
| The terminal client (`nexchat --tui`) | Not on Windows yet. |
| Perl scripts | Use Lua or Python. |
| A signed installer | SmartScreen may warn. |
| Screen readers | They can't read the window yet. |

More in [Questions and troubleshooting](faq.md).
