# Keyboard and mouse

Every keyboard shortcut and mouse action in the nexchat window and the terminal UI, and how to change the keys.

## Reading the tables

The **Window** column is the desktop window. The **Terminal** column is
`nexchat --tui`. "same" means the terminal uses the window's key. A dash means
this page has no key for it there: use the menus instead, or in the terminal
the palette (<kbd>Ctrl</kbd>+<kbd>P</kbd>), which lists every menu action.

On macOS, <kbd>Cmd</kbd> works wherever this page says <kbd>Ctrl</kbd>.
<kbd>Option</kbd> is <kbd>Alt</kbd> only with keys that type nothing (arrows,
Delete, Return): with a letter or a digit it types that key's character, so
use the menus for those shortcuts. The other exceptions are in
[macOS](#macos) below.

A "tab" here is one channel, private chat or server, whether you show them as
tabs or as a tree.

## Moving between tabs

| Action | Window | Terminal |
|---|---|---|
| Previous / next tab | <kbd>Ctrl</kbd>+<kbd>PgUp</kbd> / <kbd>Ctrl</kbd>+<kbd>PgDn</kbd> | same |
| Go to tab 1 to 9 | <kbd>Alt</kbd>+<kbd>1</kbd> ... <kbd>Alt</kbd>+<kbd>9</kbd> | same |
| Go to the tab with new activity | <kbd>Alt</kbd>+<kbd>&#96;</kbd> | <kbd>Alt</kbd>+<kbd>&#96;</kbd> or <kbd>Alt</kbd>+<kbd>A</kbd> |
| Previous / next tab, second way | - | <kbd>Alt</kbd>+<kbd>Left</kbd> / <kbd>Alt</kbd>+<kbd>Right</kbd> |
| Pick a tab by typing its name | <kbd>Ctrl</kbd>+<kbd>P</kbd> | <kbd>Ctrl</kbd>+<kbd>G</kbd> |
| Move this tab left / right | <kbd>Alt</kbd>+<kbd>Left</kbd> / <kbd>Alt</kbd>+<kbd>Right</kbd> | - |
| Move this network's tabs left / right | <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>PgUp</kbd> / <kbd>PgDn</kbd> | - |
| New server tab | <kbd>Ctrl</kbd>+<kbd>T</kbd> | - |
| Close this tab | <kbd>Ctrl</kbd>+<kbd>W</kbd> | same |

In the window a tab only changes places with a neighbour of the same network,
and a server's own tab does not move. The terminal keeps the tabs in a fixed
order.

> [!NOTE]
> <kbd>Alt</kbd>+<kbd>A</kbd> and <kbd>Alt</kbd>+<kbd>Left</kbd>/<kbd>Right</kbd>
> mean different things in the two: in the window <kbd>Alt</kbd>+<kbd>A</kbd>
> marks you away.

## The input box

| Action | Window | Terminal |
|---|---|---|
| Send the line | <kbd>Enter</kbd> | same |
| Start a new line in the same message | <kbd>Shift</kbd>+<kbd>Enter</kbd> or <kbd>Alt</kbd>+<kbd>Enter</kbd> | same |
| Earlier / later line you typed | <kbd>Up</kbd> / <kbd>Down</kbd> | same |
| Move by a word | <kbd>Ctrl</kbd>+<kbd>Left</kbd> / <kbd>Right</kbd> | - |
| Start / end of the line | <kbd>Home</kbd> / <kbd>End</kbd> | - |
| Delete the word before the caret | <kbd>Ctrl</kbd>+<kbd>Backspace</kbd> (also with <kbd>Alt</kbd>) | - |
| Delete to the end / to the start of the line | - | <kbd>Alt</kbd>+<kbd>K</kbd> / <kbd>Alt</kbd>+<kbd>U</kbd> |
| Select while moving | <kbd>Shift</kbd> with any move key | - |
| Select all | <kbd>Ctrl</kbd>+<kbd>A</kbd> | - |
| Cut / copy / paste | <kbd>Ctrl</kbd>+<kbd>X</kbd> / <kbd>C</kbd> / <kbd>V</kbd> | right-click menu, or paste in your terminal |
| Undo / redo | <kbd>Ctrl</kbd>+<kbd>Z</kbd> / <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>Z</kbd> | - |
| Reply to a message / react to one | its Reply button / right-click, **React** | <kbd>Alt</kbd>+<kbd>R</kbd> / <kbd>Alt</kbd>+<kbd>E</kbd> |
| Cancel a reply, close what is open | <kbd>Esc</kbd> | same |

In the window, when the input holds several lines, <kbd>Up</kbd> and
<kbd>Down</kbd> first move between those lines. <kbd>Ctrl</kbd>+<kbd>C</kbd>
copies what is selected in the input box, or the chat's selection when nothing
is selected there. <kbd>Esc</kbd> cancels a reply first, then closes the find
bar, then clears the selection.

## Completion and the command list

| Action | Window | Terminal |
|---|---|---|
| Complete a nick, channel or command | <kbd>Tab</kbd> | same |
| Pick in the command list (opens when you type `/`) | <kbd>Up</kbd> / <kbd>Down</kbd> | same |
| Fill in the picked command | <kbd>Tab</kbd>, or <kbd>Enter</kbd> on a partly typed one or one picked with the arrows | <kbd>Tab</kbd>, or <kbd>Enter</kbd> on a partly typed one |
| Close the command list | <kbd>Esc</kbd> | same |

The command list is described in [commands](commands.md).

## Scrolling

| Action | Window | Terminal |
|---|---|---|
| Scroll a page up / down | <kbd>PgUp</kbd> / <kbd>PgDn</kbd> | same |
| Scroll one line up / down | <kbd>Shift</kbd>+<kbd>Up</kbd> / <kbd>Shift</kbd>+<kbd>Down</kbd> | - |
| Jump to the top / bottom | <kbd>Ctrl</kbd>+<kbd>Home</kbd> / <kbd>Ctrl</kbd>+<kbd>End</kbd> | same |
| Select the previous / next nick in the user list | <kbd>Shift</kbd>+<kbd>PgUp</kbd> / <kbd>Shift</kbd>+<kbd>PgDn</kbd> | same |
| Set the marker line here | <kbd>Ctrl</kbd>+<kbd>M</kbd> | - |
| Go to the marker line | <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>M</kbd> | - |

The marker line is the line drawn after the last text you have seen.

## Search

| Action | Window | Terminal |
|---|---|---|
| Open the find bar | <kbd>Ctrl</kbd>+<kbd>F</kbd> | same |
| Older match | <kbd>Enter</kbd> or <kbd>Up</kbd> | same |
| Newer match | <kbd>Shift</kbd>+<kbd>Enter</kbd> or <kbd>Down</kbd> | <kbd>Down</kbd> |
| Search Next / Search Previous, from anywhere | <kbd>Ctrl</kbd>+<kbd>G</kbd> / <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>G</kbd> | - |
| Switch the search options | buttons on the bar | <kbd>Alt</kbd>+<kbd>C</kbd>, <kbd>Alt</kbd>+<kbd>R</kbd>, <kbd>Alt</kbd>+<kbd>A</kbd> |
| Go back to the input box, bar still open | <kbd>Tab</kbd> | - |
| Close the find bar | <kbd>Esc</kbd> | same |

Searching wraps around at both ends.

## Windows and menus

| Action | Window | Terminal |
|---|---|---|
| Network List | <kbd>Ctrl</kbd>+<kbd>S</kbd> | same |
| Preferences | <kbd>Ctrl</kbd>+<kbd>,</kbd> | - |
| Open the menus with the keyboard | <kbd>F10</kbd> | <kbd>F10</kbd>, or <kbd>Alt</kbd>+<kbd>F</kbd> for the first menu, <kbd>Alt</kbd>+<kbd>V</kbd> for View and so on |
| Every action, tab and command in one list | <kbd>Ctrl</kbd>+<kbd>P</kbd> (**Go To**) | same (the palette) |
| Show / hide the menu bar | <kbd>Ctrl</kbd>+<kbd>F9</kbd> | - |
| Show / hide the user list | <kbd>Ctrl</kbd>+<kbd>F7</kbd> | <kbd>Ctrl</kbd>+<kbd>L</kbd> |
| Full screen | <kbd>F11</kbd> | - |
| Help | <kbd>F1</kbd> | <kbd>F1</kbd> |
| Mark yourself away / back | <kbd>Alt</kbd>+<kbd>A</kbd> | - |
| Close a dialog | <kbd>Esc</kbd> or <kbd>Ctrl</kbd>+<kbd>W</kbd> | <kbd>Esc</kbd> |
| Quit | <kbd>Ctrl</kbd>+<kbd>Q</kbd> | same |

In the window's Network List, <kbd>Up</kbd> and <kbd>Down</kbd> pick a network,
<kbd>Enter</kbd> connects to it, and typing searches for a network by name.

In the window, <kbd>F9</kbd> by itself does nothing: its default binding runs
`/gui MENU TOGGLE`, which has no effect. <kbd>Ctrl</kbd>+<kbd>F9</kbd> is the
key that shows and hides the menu bar.

## Formatting codes

These put a formatting code into the input box. Text after the code is
formatted when it is sent.

| Code | Window | Terminal |
|---|---|---|
| Bold | <kbd>Ctrl</kbd>+<kbd>B</kbd> | same |
| Italic | <kbd>Ctrl</kbd>+<kbd>I</kbd> | same |
| Underline | <kbd>Ctrl</kbd>+<kbd>U</kbd> | same |
| Colour | <kbd>Ctrl</kbd>+<kbd>K</kbd> | <kbd>Ctrl</kbd>+<kbd>K</kbd>, which opens a colour picker |
| Reverse | <kbd>Ctrl</kbd>+<kbd>R</kbd> | same |
| Back to normal | <kbd>Ctrl</kbd>+<kbd>O</kbd> | same |

In the window, right-click the input box for the same codes, plus
strikethrough and a list of colours that inserts the colour code with its
number.

## Zoom

| Action | Window |
|---|---|
| Larger / smaller text | <kbd>Ctrl</kbd>+<kbd>=</kbd> / <kbd>Ctrl</kbd>+<kbd>-</kbd> |
| Back to 100% | <kbd>Ctrl</kbd>+<kbd>0</kbd> |
| Zoom with the mouse | <kbd>Ctrl</kbd>+wheel over the chat |

Each step is 10%, from 50% to 300%. The keys work while the setting
`gui_zoom_keys` is on. In the terminal, use your terminal's own zoom.

## macOS

- <kbd>Cmd</kbd>+<kbd>M</kbd> and <kbd>Cmd</kbd>+<kbd>H</kbd> are left to the
  system (minimize, hide), and so are keys with <kbd>Ctrl</kbd>+<kbd>Cmd</kbd>.
- The marker line keys are <kbd>Ctrl</kbd>+<kbd>M</kbd> and
  <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>M</kbd>, with the real Control key.
- <kbd>Cmd</kbd>+<kbd>Left</kbd> / <kbd>Right</kbd> go to the start and end of
  the line. <kbd>Ctrl</kbd>+<kbd>Left</kbd> / <kbd>Right</kbd> move by a word.
- The menus are in the Mac's menu bar. Quit, About, Preferences and Fullscreen
  are where Mac apps usually have them.

## Mouse in the window

| Where | Action | What happens |
|---|---|---|
| A tab or tree row | Click | Switches to it |
| The arrow beside a network in the tree | Click | Folds or unfolds its channels |
| A tab or tree row | Middle-click | Closes it, while `gui_tab_middleclose` is on |
| A tab or tree row | Right-click | Menu: Clear Text, Close, and for a server Reconnect and Disconnect |
| The tabs or tree | Wheel | Scrolls them. Switches tabs instead while `gui_tab_scrollchans` is on |
| Chat text | Drag | Selects. Drag past the top or bottom to scroll while selecting |
| Chat text | <kbd>Shift</kbd>+click | Extends the selection to there |
| A link | Click | Opens it. A link to a picture shows [the picture](window.md#pictures) |
| A link | <kbd>Ctrl</kbd>+click | Opens it in the browser, a picture too |
| A nick: beside a message, or named in one | Point | It is underlined and the pointer becomes a hand |
| A nick in the chat | Click | Selects that person in the user list and opens the nick menu |
| A channel name in the chat (`#nexchat`) | Click | Goes to that channel, joining it if you are not in it |
| A link, a nick, a channel name or other chat text | Right-click | The menu for that thing |
| The chat | Wheel | Scrolls |
| A nick in the user list | Click | Selects it |
| A nick in the user list | Double-click | Runs the command in the setting `gui_ulist_doubleclick` |
| A nick in the user list | Right-click | The nick menu |
| The input box | Click, drag | Places the caret, selects |
| The input box | Right-click | Cut, Copy, Paste, Delete, Select All, spelling, formatting codes |
| The input box | Middle-click | Pastes what is selected anywhere on the desktop (Linux only) |
| The edge between two panes | Drag | Resizes the tree or the user list |

Releasing the mouse after a selection makes it available to a middle-click on
Linux. It also goes to the clipboard while the setting `text_autocopy_text` is
on. The menus are listed in [the window](window.md).

## Mouse in the terminal

| Where | Action | What happens |
|---|---|---|
| A tree row or tab | Click / middle-click / right-click | Switches / closes / opens its menu |
| Chat text | Drag | Selects and copies |
| Chat text | Double-click / triple-click | Selects a word / a line |
| A link | Click | Opens it. A link to a picture shows [the picture](terminal.md#pictures) |
| A link | <kbd>Ctrl</kbd>+click | Opens it in the browser, a picture too. While the setting `gui_url_mod` is not 0, this does what a click does otherwise |
| A channel name | <kbd>Ctrl</kbd>+click | Joins it |
| A nick, link, channel or text | Right-click | The menu for that thing |
| The chat | Middle-click | Pastes the selection |
| A nick in the user list | Click / double-click / right-click | Selects / runs `gui_ulist_doubleclick` / nick menu |
| The topic | Click | Edits it |
| The status row | Click | Lag: pings. Away: switches away. "N more": jumps to the bottom |
| The input | Click, drag / right-click / middle-click / wheel | Caret and selection / edit menu / paste / typed-line history |
| A pane divider | Drag / double-click | Resizes / hides the pane |
| Anything | <kbd>Shift</kbd>+drag | Your terminal's own selection |

More in [the terminal UI guide](terminal.md).

## Changing the keys

In the window, **Settings > Keyboard Shortcuts** edits the keys that are
bindings: the tab, scroll and formatting keys in the tables above. They are
saved in `keybindings.conf` in your config folder. The terminal UI reads the
same file, so one set of keys works in both. A binding with a modifier a
terminal cannot send is skipped there.

Each binding in the file is four lines:

```text
ACCEL=<Primary>Page_Up
Change Page
D1:-1
D2:Relative
```

`<Primary>` is <kbd>Ctrl</kbd>. `<Alt>` and `<Shift>` are the other modifiers.
The second line is the action, and `D1` and `D2` are its two values (`D2!`
means "none"). The actions are:

| Action | What it does |
|---|---|
| Run Command | Runs the command in `D1` |
| Change Page | Goes to tab number `D1`; `auto` is the tab with activity; with `D2:Relative`, `D1` is a step such as `-1` |
| Insert in Buffer | Puts the text of `D1` into the input box |
| Set Buffer | Replaces the input box with `D1` |
| Scroll Page | `Up`, `Down`, `Top`, `Bottom`, or a number of lines such as `+1` |
| Last Command, Next Command | Earlier and later typed lines |
| Complete nick/command | Completion |
| Change Selected Nick | Next nick in the user list, or with `Up` the previous one |
| Check For Replace | Applies your Auto Replace list to the word just typed |
| Move front tab left, Move front tab right | Moves the current tab |
| Move tab family left, Move tab family right | Moves a network's tabs |
| Push input line into history | Stores the line without sending it and empties the box |

> [!WARNING]
> If the file's layout is broken, for example a `D1` or `D2` line is missing,
> none of its bindings are loaded, nexchat says there was an error loading the
> key bindings, and the default keys are used. A binding with a modifier or
> action nexchat does not know is skipped by itself.

Keys that are not bindings, such as <kbd>Ctrl</kbd>+<kbd>F</kbd> or
<kbd>Ctrl</kbd>+<kbd>S</kbd>, are fixed, but a binding on the same key is tried
first. An open menu, the find bar and the command list take their own keys
before the bindings.
