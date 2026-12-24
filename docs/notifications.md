# Alerts and notifications

How nexchat tells you about mentions, private messages and friends, and where to change each alert.

## What counts as a highlight

A highlight (also called a mention) is a channel message that is meant for
you. A message is one when:

- it contains your nick, or
- it contains one of your **extra words**, or
- it is from a nick on your **always highlight** list.

A message from a nick on the **not to highlight** list is never one. That list
starts as `NickServ,ChanServ,InfoServ,N,Q`.

All three lists are in **Preferences > Chatting > Alerts > Highlighted
Messages**. Separate words with commas. Wildcards are accepted.

| Preference | Setting |
|---|---|
| Extra words to highlight | `irc_extra_hilight` |
| Nick names not to highlight | `irc_no_hilight` |
| Nick names to always highlight | `irc_nick_hilight` |

```irc
/set irc_extra_hilight nexchat,release*
```

Tabs show what is waiting: `#nexchat (3)` is three new messages, and
`(3, 1!)` means one of them mentions you (`gui_tab_unread`). The tab's name
also changes colour: one colour for new messages, another for a mention, and a
third for other activity. Opening the tab clears it. **Window > Mentions** lists
your highlights and private messages.

## Choosing your alerts

**Preferences > Chatting > Alerts** has one switch for each kind of alert and
each kind of message:

| Alert | Channel messages | Private messages | Highlights |
|---|---|---|---|
| Show notifications | `input_balloon_chans` | `input_balloon_priv` | `input_balloon_hilight` |
| Blink task bar | `input_flash_chans` | `input_flash_priv` (on) | `input_flash_hilight` (on) |
| Make a beep sound | `input_beep_chans` | `input_beep_priv` | `input_beep_hilight` |
| Blink tray | `input_tray_chans` | `input_tray_priv` (on) | `input_tray_hilight` (on) |

The ones marked (on) are on when you first start nexchat. The rest are off.

Three more switches on that page quiet things down:

| Preference | Setting |
|---|---|
| Omit alerts when marked as being away | `away_omit_alerts` |
| Omit alerts while the window is focused | `gui_focus_omitalerts` |
| Only show notifications when hidden or iconified | `gui_tray_quiet` |

One channel can differ from the rest with `/chanopt` and the variables
`alert_beep`, `alert_taskbar` and `alert_tray`.

## The tray icon

The tray icon sits in the panel, the notification area or, on a Mac, the menu
bar. It shows an envelope when messages are waiting and a ! when you were
mentioned. Its tooltip says how many new messages there are and where. Turn it
off with **Enable system tray icon** (`gui_tray`), and its blinking with
**Blink tray icon** (`gui_tray_blink`).

Its menu:

| Entry | What it does |
|---|---|
| Show Window / Hide Window | where the window can be hidden |
| the tabs with new messages | goes to that tab, mentions first |
| Change Status > Away, Back | on every network |
| Pause Notifications | no desktop notifications until you untick it |
| Blink On > Channel Messages, Private Messages, Mentions | the three tray switches above |
| Network List..., Preferences..., Quit nexchat | |

## On each system

| | Linux | macOS | Windows |
|---|---|---|---|
| Notifications | the desktop's notification service, over D-Bus | Notification Center | none yet |
| Click a notification | shows that chat and brings the window forward | shows that chat | |
| "Blink task bar" | plays the beep | the Dock icon asks for attention once | plays the beep |
| Beep | the desktop's bell sound, if installed | the system beep | the system beep |
| Tray icon | has its menu, can't hide the window | in the menu bar, doesn't blink | left click shows or hides the window, right click opens the menu |

- **Linux**: when you switch to a chat, or come back to the window with that
  chat in front, its notifications are taken away again. If
  no notification service answers, nexchat tries the `notify-send` program.
- **macOS**: a notification has a Reply action for answering without opening
  the window. The Dock icon carries the number of mentions and private messages waiting. The Alerts
  page has **Keep running when the window is closed** and **Mark yourself away
  while the window is hidden**.
- **Windows**: the Alerts page has **Close to tray** and **Automatically mark
  away/back**.

## Sounds

Any text event (a kind of line nexchat prints, such as a private message or a
join) can have a sound. The pairs are kept in `sound.conf` in your config
folder. A sound file is looked for in the `sounds` folder there unless you give
its full path. To try a file:

```irc
/splay ding.wav
```

On Linux and macOS nexchat plays sounds with the first of `afplay`, `pw-play`,
`paplay`, `play` and `aplay` it finds. With **Omit alerts when marked as being
away** on, event sounds are not played while you are away.

A sound set for the `Beep` event replaces the system beep.

## Friends list

The friends list (also called the notify list) tells you when certain people
come online or leave. **Window > Friends List** shows it.

```irc
/notify
/notify alice
/notify -n Libera,OFTC bob
```

`/notify` alone shows the list. With a nick it adds that person, or removes
them if they are already on it. `-n` limits a friend to the networks named.
The list is saved in `notify.conf`. **Preferences > Chatting > General > WHOIS
on notify** (`notify_whois_online`) looks a friend up when they come online.

## Being away

```irc
/away back in an hour
/back
```

**Server > Marked Away** does the same. `/away` with no reason uses the one in
**Preferences > Chatting > General > Away** (`away_reason`, at first "I'm
busy"). On the same page:

| Preference | Setting | Default |
|---|---|---|
| Show away once | `away_show_once` | on |
| Automatically unmark away | `away_auto_unmark` | off |
| Away while the screen is locked (macOS) | `away_on_lock` | on |

## In the terminal UI

`nexchat --tui` has no tray icon. It uses your terminal:

- A beep, and a "blink task bar" alert, ring the terminal bell.
- A notification is sent as a terminal escape sequence, which terminals such
  as foot, WezTerm, Ghostty, kitty, iTerm2 and Windows Terminal turn into a
  desktop notification. It also works inside tmux.

Its Preferences have **Beep on channel messages**, **Beep on private
messages** and **Beep on highlights**.
