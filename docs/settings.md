# Settings and files

Where nexchat's settings are: the Preferences window, the /set command, the config folder and its files, and the command line.

## Preferences

Most settings are in the Preferences window. Open it from **Settings > Preferences**, or press <kbd>Ctrl</kbd>+<kbd>,</kbd>. On macOS it is in the **nexchat** menu, with <kbd>Cmd</kbd>+<kbd>,</kbd>. The Search box at the top of the page list finds a setting by name.

| Page | What's there |
|---|---|
| Appearance | Font, colored and indented nicks, grouped messages, marker line, day separators, text zoom, timestamps, what the title bar shows. |
| Theme | The look of the whole window: scenes, neon, modern, editor color schemes, retro, nature, candy, loud and classic HexChat. |
| Input box | Cursor, nick box, paste warning, the command list shown while typing `/`, typing notices, replies, multi-line messages, spell checking, nick completion. |
| User list | Hostnames, icons, colors, sorting, position, away tracking, the double-click command, lag and throttle meters. |
| Channel switcher | Tabs or tree, where it sits, sorting, when new tabs come to the front, where notices go, unread counts. |
| Colors | Strip colors from messages, scrollback or the topic, and the color palette. |
| General | Default quit, leave and away messages, away behavior, hiding or grouping joins and parts. |
| Alerts | Notifications, task bar blinking and beeps for channel, private and highlighted messages. The tray icon. Extra words to highlight. |
| Sounds | A sound for an event. |
| Logging | Scrollback, logging chats to disk, the log file name, log timestamps, URL logging and the URL grabber. |
| Advanced | Auto copy, real name, compact lists, server time, missed messages on join, auto reconnect, join delay, ban type. |
| Network setup | The address to bind to, DCC address and ports, proxy server and its login, passwords in the keyring. |
| File transfers | What to do with file offers, download folders, speed limits. |
| Identd | The built-in identd server and its port. |

The same **Settings** menu has editors for Auto Replace, CTCP Replies, Dialog Buttons, Keyboard Shortcuts, Text Events, URL Handlers, User Commands, User List Buttons, User List Popup and the Usermenu.

In the terminal client, Preferences is in the **nexchat** menu. It has the same pages except Theme, Colors and Sounds. The theme is under **View > Theme**. See [the terminal client](terminal.md).

## /set

Every setting also has a name, and `/set` reads and changes it. This works the same in the window and in the terminal.

```irc
/set
/set text_max_lines
/set stamp*
/set text_max_lines 10000
/set gui_tab_unread on
```

| You type | What happens |
|---|---|
| `/set` | Lists every setting and its value. |
| `/set name` | Shows one setting. |
| `/set stamp*` | Shows every setting whose name matches. `*` is any text, `?` is one character. |
| `/set name value` | Changes it. `/set name = value` also works. |
| `/set -quiet name value` | Changes it without printing anything. |
| `/set -e name` | Empties a text setting. |

On/off settings take `on`, `off`, `yes`, `no`, `1` or `0`. A change is saved to disk at once. Some settings in a menu are stored as a number (the first choice is 0), so they are easier to change in Preferences.

### Useful settings

| Setting | What it does | Default |
|---|---|---|
| `text_font` | Font of the chat text, as a family and a size in points: `JetBrains Mono 10`. | the system's monospace |
| `gui_font` | Font of everything else in the window (menus, lists, tabs, dialogs): `Inter 10`. Empty is your desktop's own font. | empty |
| `text_zoom` | Size of the chat text, in percent. | 100 |
| `text_color_nicks` | Gives each person their own color. | on |
| `text_group` | Names someone once when they say several things in a row. | on |
| `text_show_marker` | Draws a line after the last text you read. | on |
| `text_max_lines` | How many lines a tab keeps to scroll back through. | 5000 |
| `text_replay` | Shows the scrollback from last time when a tab opens. | on |
| `stamp_text` | Shows timestamps in the chat. | on |
| `stamp_text_format` | Timestamp format, in strftime codes. | `%H:%M ` |
| `gui_tab_layout` | Channel switcher: 0 is tabs, 2 is a tree. | 2 |
| `gui_tab_pos` | Where the switcher is: 1 left, 3 right, 5 top, 6 bottom, 7 hidden (2 and 4: left and right, under the user list). At the top and bottom it is a row of tabs: setting 5 or 6 makes `gui_tab_layout` 0, and setting `gui_tab_layout` to 2 there moves the switcher to the left. | 1 |
| `gui_ulist_pos` | Where the user list is: 1 and 2 left, 3 and 4 right. | 3 |
| `gui_tab_unread` | Shows the number of unread messages on a tab. | on |
| `gui_slist_skip` | Does not open the Network List at startup. | off |
| `gui_input_paste_max` | Asks before sending a paste with more lines than this. 0 never asks. | 5 |
| `gui_ulist_doubleclick` | Command run when you double-click someone in the user list. | `QUERY %s` |
| `completion_suffix` | Text added after a nick you complete with <kbd>Tab</kbd>. | `,` |
| `irc_extra_hilight` | Extra words that count as a mention of you. Commas between them. | |
| `irc_no_hilight` | Nicks that never highlight. | `NickServ,ChanServ,InfoServ,N,Q` |
| `irc_conf_mode` | Hides join and part messages. | off |
| `irc_smart_filter` | Shows joins and parts only of people who spoke in the last so many minutes. 0 shows all. | 0 |
| `irc_group_joinpart` | Puts people coming and going one after another on one line. | on |
| `irc_quit_reason` | Default quit message. | `Leaving` |
| `away_reason` | Default away message. | `I'm busy` |
| `irc_logging` | Writes chats to log files. | on |
| `irc_logmask` | Log file name. `%n` network, `%c` channel, `%s` server. | `%n/%c.log` |
| `irc_chathistory` | Asks the server for what you missed when you join, where it can. | on |
| `irc_history_events` | Shows who joined and left, topics and modes in that history, where the server sends them. | on |
| `irc_answers_here` | Shows a command's answer in the tab it was typed in, where the server can tell which answer is whose. Off: in the server's tab, as HexChat. | on |
| `irc_metadata` | Shows the display names, pronouns, statuses and avatars people set, on servers that keep them. | on |
| `irc_display_name` | Your display name, set when you connect to a server that keeps one. | empty |
| `irc_avatar` | A link to your picture, set the same way. | empty |
| `net_throttle` | Holds lines back so the server doesn't drop you for flooding. See [the send queue](#the-send-queue). | on |
| `net_keyring` | Keeps passwords in the system's keyring, not in the files (Linux and BSD). See [Security](security.md#passwords-in-the-keyring). | off |
| `net_auto_reconnect` | Reconnects when the connection drops. | on |
| `net_reconnect_delay` | Seconds to wait before reconnecting. | 10 |
| `irc_join_delay` | Seconds to wait for your login before joining your channels. | 5 |

## Fonts

The window uses two fonts, set in **Preferences > Appearance**.

| Font | Used for | When you choose none |
|---|---|---|
| **Chat font** (`text_font`) | What is said, and the input box if it uses the chat's look | The system's monospace font |
| **Interface font** (`gui_font`) | Menus, the user list, the channel switcher, dialogs | Your desktop's own font |

On Linux and BSD, "your desktop's own font" is the one set in GNOME, KDE or
your GTK settings (`gsettings`, `kdeglobals`, `gtk-4.0/settings.ini`), with
its size. Where none of them names a font that is installed, it is what
fontconfig gives for `sans-serif`. On Windows it is Segoe UI, on a Mac the
system font.

Any installed font can be the chat font. Monospace fonts are listed first:
with them, nicks and columns line up.

The user list and the channel switcher are in the interface font. To have them
in the chat font instead, turn on **Preferences > User list > Use the chat
font** (`gui_ulist_chatfont`). **Use the Text box colors** (`gui_ulist_style`)
gives them the chat's colors.

## The send queue

A server takes a few lines at once and then one every second or two. A client that
sends faster is disconnected ("Excess Flood"). So nexchat holds lines back and
sends them as fast as the server takes them. The throttle meter (**Preferences
> User list > Throttle meter**) shows when lines are waiting.

What you type never waits behind what nexchat asks by itself:

1. A command you type goes first.
2. Then what you say.
3. Then what nexchat does for you, such as joining your channels.
4. Then what it asks so it can show you something: missed messages, read
   markers, display names.
5. Last, what it asks for its own records: who is in a channel, its modes.

After you join twenty channels, a line you type still goes out at once, the
missed messages of each channel come before the member lists, and the tab you
are looking at is served first.

A command nexchat sends by itself that the server answers with "Unknown
command" is not sent again on that connection, and the answer is not shown.
What you type is always sent, and its answer always shown.

Nothing is held back while you log in, or when you are connected through a
soju or ZNC bouncer: the bouncer does this itself. `/flushq` empties the
queue. `/set net_throttle off` sends everything at once.

> [!WARNING]
> With `net_throttle` off, a long paste can get you disconnected for flooding.

## The config folder

Everything nexchat remembers is in one folder.

| System | Folder |
|---|---|
| Linux, BSD, macOS | `~/.config/nexchat` |
| Windows | `%APPDATA%\nexchat` |
| Windows, portable zip | `config`, inside the unzipped folder |

To see which folder is used, ask nexchat:

```sh
nexchat -u
```

On Linux and macOS, `XDG_CONFIG_HOME` moves it: the folder is then `$XDG_CONFIG_HOME/nexchat`. To use any other folder, start with `-d`:

```sh
nexchat -d ~/irc-work
```

> [!NOTE]
> The Flatpak keeps its files in its own sandbox, not in `~/.config/nexchat`. Flatpak normally puts them in `~/.var/app/io.github.nexchat/config/nexchat`. Run `flatpak run io.github.nexchat -u` to see the path.

If the folder doesn't exist on first start, nexchat copies your HexChat folder into it. See [Coming from HexChat](coming-from-hexchat.md).

### What the files are

The files are plain text. Close nexchat before you edit one by hand, or it may write over your change.

| File or folder | What it holds |
|---|---|
| `hexchat.conf` | Every `/set` setting. It keeps HexChat's name. |
| `servlist.conf` | The Network List: networks, servers, logins, channels to join. |
| `colors.conf` | Your colors. |
| `keybindings.conf` | Keyboard shortcuts. |
| `pevents.conf` | Text Events: how each kind of line is worded. |
| `sound.conf` | Which sound plays for which event. |
| `ignore.conf` | The Ignore List. |
| `notify.conf` | The Friends List. |
| `chanopt.conf` | Per-channel options. |
| `sts.conf` | Servers that told nexchat to connect only with TLS (encryption). |
| `lastseen.conf` | When you were last on each network, to fetch the private messages you missed. |
| `tui.conf` | Settings only the terminal client has. |
| `replace.conf`, `ctcpreply.conf`, `commands.conf`, `urlhandlers.conf` | Auto Replace, CTCP Replies, User Commands, URL Handlers. |
| `buttons.conf`, `dlgbuttons.conf`, `popup.conf`, `usermenu.conf`, `tabmenu.conf` | Your buttons and menus. |
| `addon_<name>.conf` | Settings a plugin or script saved. |
| `startup.txt` | Commands to run at every start, one per line. You create it. |
| `url.log` | Links seen in chat, when URL logging is on. |
| `logs/` | Chat logs. By default `logs/<network>/<channel>.log`. See [logging](logging.md). |
| `scrollback/` | The text shown again when a tab reopens: `scrollback/<network>/<channel>.txt`. |
| `addons/` | Plugins and scripts loaded at startup. See [scripts](scripts.md). |
| `sounds/` | Your sound files. |
| `certs/` | Client certificates: `<network>.pem`, or `client.pem` for all networks. |
| `bouncer/` | The bouncer nexchat runs for you, if you set one up. See [the bouncer manual](bouncer.md). |

`servlist.conf` and `hexchat.conf` can hold passwords. Keep the folder private,
or [keep the passwords in the keyring](security.md#passwords-in-the-keyring).

## Command-line options

```sh
nexchat [options] [irc://server:port/channel ...]
```

| Option | What it does |
|---|---|
| `--tui` | Runs in the terminal instead of opening a window. Starting it as `nexchat-tui` does the same. |
| `-a`, `--no-auto` | Doesn't connect to the networks set to connect at startup. |
| `-n`, `--no-plugins` | Doesn't load plugins and scripts at startup. |
| `-d PATH`, `--cfgdir PATH` | Uses PATH as the config folder. Nothing is copied from HexChat. |
| `-u`, `--configdir` | Prints the config folder and exits. |
| `-p`, `--plugindir` | Prints the folder plugins are loaded from and exits. |
| `-c COMMAND`, `--command COMMAND` | Runs a nexchat command after starting, such as `-c "join #nexchat"`. |
| `--url URL` | Opens an `irc://` or `ircs://` address. A bare address after the options does the same, and you can give several. |
| `-e`, `--existing` | Sends the URL or command to a nexchat that is already running. On Windows, and in builds with D-Bus (Linux, BSD). |
| `-v`, `--version` | Prints the version and exits. |
| `-h`, `--help` | Lists the options. |

Given a URL, nexchat doesn't open the Network List and doesn't auto-connect. `--minimize` is accepted and ignored, so an autostart entry made for HexChat still works.

## Environment variables

| Variable | What it does |
|---|---|
| `XDG_CONFIG_HOME` | Linux, macOS: the config folder is `nexchat` inside it. |
| `NEXCHAT_LIBDIR` | Loads plugins from this folder instead of the built-in one. `HEXCHAT_LIBDIR` is read too. |
| `NEXCHAT_SHOT` | `NEXCHAT_SHOT=out.png nexchat` draws the window into that PNG file and exits. No window opens. |
| `NEXCHAT_SHOT_MS` | With `NEXCHAT_SHOT`: how many milliseconds to run before drawing. Default 1500. |
| `NEXCHAT_TIMING` | Prints how long each step of startup took. |
| `NEXCHAT_SOJU_DIR` | Folder to look in for `soju` (the bouncer program) when it isn't on your `PATH`. |
| `NEXCHAT_BOUNCER_NO_SYSTEMD` | The bouncer nexchat runs is not made a systemd user service. |
| `SSL_CERT_FILE` | macOS app: use this file of trusted certificates instead of the system's. |

The terminal client also reads `TERM`, `TERM_PROGRAM`, `VTE_VERSION` and `TMUX` to pick how to send a desktop notification through your terminal.
