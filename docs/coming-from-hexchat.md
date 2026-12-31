# Coming from HexChat

nexchat looks and works like HexChat 2.16.2, on code of its own. Menus, dialogs, keys, text events and
config files are the same. This page is what you need to know when you
switch.

## Your settings

The first time nexchat starts, it copies your HexChat folder to its own:

| | HexChat | nexchat |
|---|---|---|
| Linux, BSD | `~/.config/hexchat` | `~/.config/nexchat` |
| Windows | `%APPDATA%\HexChat` | `%APPDATA%\nexchat` |
| macOS | `~/.config/hexchat` | `~/.config/nexchat` |

Everything comes along: networks, settings, colors, scripts in `addons`,
logs, scrollback, sounds. It's a copy, so HexChat keeps working and
the two don't affect each other. Symlinks in the folder are skipped.

The copy only happens when the nexchat folder doesn't exist yet. To copy
again, delete (or rename) `~/.config/nexchat` and start nexchat. Starting
with `-d <folder>` uses that folder and copies nothing.

## Plugins and scripts

The plugin API is HexChat's, unchanged. Compiled plugins built for HexChat
2.16 load as they are; put them in the `addons` folder.

- Python: `import hexchat` keeps working, and `import nexchat` is the same module.
- Perl: `HexChat::` and `Xchat::` keep working; `Nexchat::` is the same package.
- Lua: the `hexchat` table is there, and `nexchat` is the same table.
- C: include `hexchat-plugin.h` as before, or `nexchat-plugin.h`.
  `pkg-config nexchat-plugin` gives the flags; `hexchat-plugin` works too
  unless your package was built with `-Dinstall-hexchat-compat=false` (the
  Arch package is, so it can sit next to HexChat).

nexchat looks for its bundled plugins in `NEXCHAT_LIBDIR` (or
`HEXCHAT_LIBDIR`) when set.

## What's different

- **Wayland**: on Linux the window needs a Wayland compositor. The compositor
  places it, so its position isn't remembered. Its app id is
  `io.github.nexchat`, for the taskbar's icon and for window rules.
- **Themes**: nexchat starts in Clearlooks, HexChat's own look. View > Theme
  has the others. Most are both light and dark.
- **Files**: Windows and the Mac have their usual file chooser, and Linux the
  desktop's own (through its portal). On a Linux with no portal you type the
  path.
- **Tray icon**: nexchat's, with an envelope for messages and a ! for you.
  On Linux it has its menu, but can't hide the window. On a Mac it's in the
  menu bar.
- **Notifications**: on Linux they go to the desktop's own notification
  service, with no helper program. Click one and nexchat shows that chat and
  comes to the front. When you switch to a chat, or come back to the window
  with that chat in front, its notifications are taken down.
- **Middle click**: on Linux, what you select in the chat pastes with a middle
  click, as in HexChat, and a middle click in the input box pastes.
- **Preferences** has HexChat's pages and settings, some in other words: each
  setting has the same name for `/set`.
- **Dialogs**: Preferences, the Network List and the others are windows of
  their own. In a tiling window manager they float above the main window.
  More about all of this: [Linux and BSD](linux.md).
- **The send queue**: HexChat sent everything in turn, so a line typed after
  joining several channels waited behind the questions HexChat asked about
  each of them. In nexchat what you type goes first, and nothing is held back
  while logging in or through a bouncer. See
  [the send queue](settings.md#the-send-queue).
- **Fonts**: the window has its own font, your desktop's unless you choose
  another, and the chat has its own. The user list and the channel switcher
  are in the window's font. HexChat drew them in the chat's: Preferences >
  User list > Use the chat font brings that back. See
  [fonts](settings.md#fonts).
- **Names and channels in the chat** are links: a nick under the pointer is
  underlined, a click opens that person's menu and selects them in the user
  list, and a click on a channel name goes there.
- **Where answers go**: on servers that can tell which answer is whose, what
  comes back from `/whois`, `/who` or a failed command is shown in the tab you
  typed it in, not in the server's tab. Preferences > Chatting > Advanced has
  the switch (`irc_answers_here`). Elsewhere it is as in HexChat.
- **No window of its own** for each tab yet.
- **Screen readers** can't read the window yet. The
  terminal UI (`nexchat --tui`) works with your terminal's.
- **English only.** HexChat's translations belonged to its code. nexchat has
  none of its own yet.
- **Passwords need TLS.** A SASL PLAIN login isn't sent over a connection
  without TLS, except to this computer. nexchat says so when it happens. See
  [Security and privacy](security.md#passwords-and-tls).
- **Perl's old `IRC::` module** (from before X-Chat 2) isn't there. `Xchat::`
  and `HexChat::` are.

## What's new

All of these are in Preferences. The ones that change how you look to others
are off until you turn them on.

- **Light and dark**: colors follow the system's light/dark mode (on Linux,
  the desktop's setting, read through its portal). Preferences > Theme can
  keep it light or dark. Colors you picked yourself stay as they are.
- **Easier reading**: someone who says several things in a row is named once,
  joins and parts are quieter, and lines that mention you are tinted. Point at
  a line for its name and time. HexChat's plain rows are Preferences >
  Appearance > Group messages off, and its tight spacing is Display lists in
  compact mode.
- **Your place is kept**: scrolled up, the line you're reading stays put when
  the window changes size, history loads or old lines go. "New" marks where you
  left, also when you were in another program, and a button takes you to the
  first unread line or back to the latest.
- **Find** (Ctrl+F) counts what it found and highlights all of it as you type.
  Return goes to the older one, Shift+Return to the newer.
- **A paste never sends itself.** Its lines wait in the input box, which grows
  to show them. Return sends them, and asks first when there are many.
  Shift+Return adds a line, and Undo works.
- **You see what's on its way**: a line the server doesn't have yet is faint,
  and says so if it takes a moment. A long paste says how many lines are left,
  and Stop doesn't send the rest.
- **Replies and menus in the chat**: point at a message for its Reply button,
  where the server supports replies; right-click a name for that person's menu,
  or a message to copy it.
- **Cursor style**: line, thick bar, block, underline or hollow box, blinking
  or not.
- **Command list**: typing `/` shows the commands with what they do and an
  example.
- **Log search**: `/lastlog -l word` searches every saved log, and with a
  soju bouncer `/lastlog -s word` searches its history, including what was
  said while nexchat was closed.
- **Catching up**: `/catchup` sums up what you missed in every tab: what was
  said to you, who talked, what about, and the links and lines people reacted to.
- **Stay online** (Server > Bouncer..., or Bouncer... in the Network List): stay in your
  channels while nexchat is closed. With soju installed, nexchat runs one
  for you; or point it at your soju or
  ZNC (checked as you type), tick the networks it should stay on, Connect.
  Or let a network that can do it (Ergo) keep you connected itself. The bouncer's networks show up in your Network List,
  `/bouncer` adds and removes them, and what you missed is shown between
  "While you were away" and "N messages you missed". The title says
  "(online 24/7)" when it's working. Everything about it:
  [the bouncer manual](bouncer.md).
- **Bouncer features** (soju, Ergo, ZNC): chat history on join and in
  private chats, read markers shared between your devices, netsplits shown
  as one line.
- **Deleted messages**: on servers that allow it, `/delete` takes back your
  last message, and when someone deletes one you see what it was.
- **Reactions**: an emoji someone puts on a message is shown after it, with
  who did. Right-click a message for React (Alt+E in the terminal), or type
  `/react +1`.
- **Private messages you missed**: on servers and bouncers with history,
  whoever wrote to you while you were away gets a tab with what they said.
- **Accounts**: `/register <password> [email]` makes your nick an account
  and saves the login.
- **Display names and avatars**: on servers that keep them, the name someone
  gave themselves follows their nick in the user list, and a nick's menu has
  their pronouns, status and avatar. `/displayname` and `/avatar` set yours.
- **Off until you turn them on**: who's typing, letting others see you type,
  showing what replies answer (`/reply`), and messages of several lines
  (Shift+Enter).
- **A paste of more than 5 lines asks first**, so a slip of the mouse can't
  flood a channel. Set the number, or 0 to turn it off, in Preferences > Input box.

## Running both

nexchat and HexChat can be installed and running at the same time. They use
different folders, different program names and a different D-Bus name
(`io.github.nexchat.service`), so `nexchat --existing` never talks to a
running HexChat.
