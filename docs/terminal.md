# In the terminal

How to use `nexchat --tui`, the full nexchat client inside a terminal, with the keyboard and the mouse.

![nexchat in a terminal with a dark theme](screenshots/tui-dark.png)

## Starting it

```sh
nexchat --tui
```

`nexchat-tui` is a link to the same program and does the same thing:

```sh
nexchat-tui
```

It takes over the whole terminal while it runs and gives it back when you quit.
The Network List opens at the start, unless you turned that off (the setting
`gui_slist_skip`). Pick a network there and connect.

The terminal UI is not available on Windows yet. If your nexchat was built
without it, `nexchat --tui` says so.

## It is the same nexchat

The window and the terminal UI are one program with one core. Your networks,
settings, logs, plugins, scripts and bouncers are the same in both, and so are
the commands. Preferences in the terminal change the same settings by the same
names. The key bindings file, `keybindings.conf`, is shared too.

One thing is separate: the terminal UI's theme. It is kept in its own file,
`tui.conf` in the config folder, and never touches the window's colours.

## The screen

From top to bottom:

- **Menu bar**: nexchat, View, Server, Window, Help, with a clock.
- **Topic**: the channel's name, modes and topic. Click it to edit the topic.
- **Tree**, **chat** and **user list**, side by side.
- **Status row**: your nick, the network, the lag (the delay to the server),
  "N more" when you have scrolled up, and who is typing.
- **Input**: your nick as the prompt, then what you type.

**Preferences > Channel switcher** chooses a tree at the left or right, a single
row of tabs at the top or bottom, or no switcher at all. These are the window's
own settings, `gui_tab_layout` and `gui_tab_pos`.

![nexchat in a terminal with a light theme](screenshots/tui-light.png)

### Small terminals

The layout gives the chat room first:

- The chat keeps about 60 columns. When there is less, the user list goes
  first, then the tree. On a very wide terminal the side panes grow a little.
- When the chat gets narrow, the time goes first and then the nick column
  shrinks. Under 28 columns of text, the nick and time move to a row of their
  own above the message.
- Under 16 rows the topic bar goes.
- Dialogs fill a small screen. A list and its page show one at a time when they
  do not fit side by side; <kbd>Esc</kbd> goes back to the list.

Every tab stays reachable with <kbd>Ctrl</kbd>+<kbd>G</kbd> and the
<kbd>Alt</kbd> keys below, even when the tree is hidden.
<kbd>Ctrl</kbd>+<kbd>L</kbd> or **View > User List** shows and hides the user
list.

## Keys worth knowing first

| Key | What it does |
|---|---|
| <kbd>F10</kbd> | Opens the menus. <kbd>Alt</kbd>+<kbd>F</kbd> opens the first menu, <kbd>Alt</kbd>+<kbd>V</kbd> opens View, and so on |
| <kbd>F1</kbd> | Help |
| <kbd>Ctrl</kbd>+<kbd>P</kbd> | The palette: every menu action, every tab and every command in one list. Type a few letters to find one |
| <kbd>Ctrl</kbd>+<kbd>G</kbd> | Go to a tab by typing part of its name |
| <kbd>Ctrl</kbd>+<kbd>F</kbd> | Find in the chat |
| <kbd>Ctrl</kbd>+<kbd>S</kbd> | The Network List |
| <kbd>Alt</kbd>+<kbd>1</kbd> ... <kbd>Alt</kbd>+<kbd>9</kbd> | Go to tab 1 to 9 |
| <kbd>Alt</kbd>+<kbd>Left</kbd> / <kbd>Alt</kbd>+<kbd>Right</kbd> | Previous / next tab |
| <kbd>Alt</kbd>+<kbd>A</kbd> | The next tab with activity |
| <kbd>Alt</kbd>+<kbd>R</kbd> / <kbd>Alt</kbd>+<kbd>E</kbd> | Reply to a message / put an emoji on one, chosen from a list |
| <kbd>PgUp</kbd> / <kbd>PgDn</kbd> | Scroll the chat |
| <kbd>Tab</kbd> | Complete a nick, channel or command |
| <kbd>Esc</kbd> | Closes whatever is open, then cancels a reply |

The formatting keys are the window's: <kbd>Ctrl</kbd>+<kbd>B</kbd> bold,
<kbd>Ctrl</kbd>+<kbd>I</kbd> italic, <kbd>Ctrl</kbd>+<kbd>U</kbd> underline,
<kbd>Ctrl</kbd>+<kbd>K</kbd> colour (it opens a colour picker),
<kbd>Ctrl</kbd>+<kbd>R</kbd> reverse and <kbd>Ctrl</kbd>+<kbd>O</kbd> back to
normal.

> [!NOTE]
> If you are used to a shell: <kbd>Ctrl</kbd>+<kbd>K</kbd> and
> <kbd>Ctrl</kbd>+<kbd>U</kbd> do not delete here. Use <kbd>Alt</kbd>+<kbd>K</kbd>
> to delete to the end of the line and <kbd>Alt</kbd>+<kbd>U</kbd> to delete to
> its start.

The full list is in [keyboard and mouse](keys.md).

## Commands and the popup

Type `/` and a list of commands opens over the input: the most used ones first,
each with what to type after it and what it does.

![The command popup open over the input in the terminal UI](screenshots/tui-commands.png)

<kbd>Up</kbd> and <kbd>Down</kbd> pick a command, <kbd>Tab</kbd> fills it in,
and a click fills it in too. <kbd>Enter</kbd> fills in a partly typed command or
sends a complete one. <kbd>Esc</kbd> closes the popup for that command. Once the
command is in, the popup shows its arguments, marks the one you are on, and
offers values for it: people, channels, settings, networks, options.

`/set gui_input_cmdhelp off` turns the popup off. All commands are in
[commands](commands.md).

## Finding text

<kbd>Ctrl</kbd>+<kbd>F</kbd> opens the find bar over the status row. Every match
is painted in the chat. <kbd>Up</kbd> or <kbd>Enter</kbd> goes to the older
match, <kbd>Down</kbd> to the newer one, and both wrap around.
<kbd>Alt</kbd>+<kbd>C</kbd>, <kbd>Alt</kbd>+<kbd>R</kbd> and
<kbd>Alt</kbd>+<kbd>A</kbd> switch the search options, such as matching case and
regular expressions.

## The mouse

The mouse works everywhere a pointer makes sense.

| Where | What the mouse does |
|---|---|
| Menus | Click to open, move over items, click one |
| Tree or tabs | Click switches, middle-click closes, right-click opens a menu, the wheel scrolls. Click the arrow beside a network to fold it |
| Chat | The wheel scrolls. Drag selects. Double-click selects a word, triple-click a line |
| A link, nick or channel in the chat | Click a link to open it, or to [see it](#pictures) if it's a picture (<kbd>Ctrl</kbd>+click while the setting `gui_url_mod` is not 0). <kbd>Ctrl</kbd>+click a channel to join it. Click a nick to select it in the user list. Right-click any of them for its menu |
| User list | Click selects (<kbd>Ctrl</kbd> adds, <kbd>Shift</kbd> selects a range), double-click runs the `gui_ulist_doubleclick` command, right-click opens the nick menu |
| Topic | Click to edit |
| Status row | Click the lag to ping, the away mark to switch away, "N more" to jump to the bottom |
| Input | Click places the caret, drag selects, right-click has cut, copy, paste and select all, the wheel goes through typed lines |
| Dividers between panes | Drag to resize the tree or the user list. Double-click to hide the pane |

What a click would act on is underlined while the pointer is over it. If your
terminal handles pointer movement badly, put `hover=0` in `tui.conf`.

## Copy and paste

- **Copy**: drag over chat text. When you let go it is copied to the system
  clipboard, while the setting `text_autocopy_text` is on. The right-click
  menus have copy items too.
- **Paste**: paste the way your terminal does it, middle-click, or use Paste in
  the input's right-click menu.
- **Your terminal's own selection**: hold <kbd>Shift</kbd> while dragging.

## Menus and dialogs

The menus hold what the window's menus hold. **View > Menu Bar** hides the bar;
<kbd>F10</kbd> still opens it. Dialogs open as a card over the screen, and
<kbd>Esc</kbd> closes them.

| Dialog | What it is |
|---|---|
| Network List | Your networks, their servers and logins. Connect, Add, Remove |
| Preferences | The settings, applied as you change them and saved when you close it |
| Channel List | The server's channels as a table. Type to filter, click a heading to sort, <kbd>Enter</kbd> or double-click to join |
| Ignore List, Friends List | People you ignore, and people you are told about when they come online |
| File Transfers | Progress, speed and time left. Accept, Resume, Abort, Clear |
| Ban List | The channel's bans. <kbd>Space</kbd> marks rows; Remove, Crop, Clear |
| URL Grabber | Links from the chat. Open, Copy, Clear, Save As |
| Mentions | Lines that mentioned you. Go to, Clear |
| Plugins and Scripts | What is loaded. Load, Unload, Reload |
| Raw Log | The lines to and from the server, as a tab under the network |
| Bouncer | **Server > Bouncer...**, described in [bouncer](bouncer.md) |

The terminal UI leaves out what a terminal already owns or cannot draw: fonts
and zoom, opacity, the tray, the spell checker and the character chart. For
notifications it rings the terminal bell and sends a desktop notification where
the terminal supports that. The terminal's title shows the name of the current
tab.

## Pictures

Click a link to a picture to see it. It reads the same formats as
[the window](window.md#pictures), and what it can't show opens in your browser.
<kbd>Ctrl</kbd>+click always opens the browser. With `/set gui_url_preview off`,
so does a click.

- In kitty, Ghostty and WezTerm the picture is sharp, and GIFs and animated
  WebPs move. Over SSH kitty and Ghostty show the first frame, and WezTerm
  isn't recognised.
- In other terminals, and inside tmux, screen or Zellij, it is drawn in coloured
  half blocks, and shows its first frame.
- <kbd>Left</kbd> and <kbd>Right</kbd>, or the wheel, go to the other pictures
  linked to in the same tab. <kbd>Space</kbd> stops one that moves, and starts it
  again.
- <kbd>Enter</kbd> opens it in your browser. Any other key, or a click, closes it.

## Themes

**View > Theme** lists the themes. Pick one and it is saved in `tui.conf`.
Preferences has the same choice, with a preview as you move through the list.
The default is `native`, which takes its colours from your terminal.

## Over SSH and in tmux

The terminal UI needs no display, so it runs on a server you reach over SSH:

```sh
ssh you@example.org
nexchat --tui
```

nexchat copies by sending the text to your terminal, with a terminal feature
called OSC 52. It does not talk to a desktop clipboard itself. If copying does
not work in your setup, for example inside tmux, hold <kbd>Shift</kbd> while
dragging and use your terminal's own copy.

A server build can leave the window out altogether: see
[building](building.md) for `-Dgui=disabled`. To stay in your channels while
nexchat is closed, see [bouncer](bouncer.md).

## What your terminal needs

| Feature | Used for |
|---|---|
| Mouse reporting (SGR mode 1006) | Clicks, drags and the wheel |
| Pointer movement reports (mode 1003) | Underlining what is under the pointer. Optional: `hover=0` turns it off |
| Bracketed paste | Pasting text as text |
| The alternate screen | Giving your terminal back as it was when you quit |
| OSC 52 | Copying to the system clipboard |
| Focus events, window title | Knowing when you look away, and showing the current tab's name in the title |

## More

How the terminal UI is built is in [the TUI design notes](tui-design.md).
