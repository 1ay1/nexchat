# The window

A tour of the nexchat desktop window: its parts, menus, right-click menus, search, copying, zoom and dialogs.

![The nexchat window with a dark colour scheme](screenshots/nexchat-dark.png)

## The parts

- **Menu bar**, along the top. On macOS the menus are in the Mac's own menu bar.
- **Topic bar**: the topic of the current channel.
- **Channel tree or tabs**: every network you are on, with its channels and
  private chats. Click one to switch to it. This page calls each of them a tab,
  whichever way you show them.
- **Chat**: what is said in the current tab.
- **User list**: who is in the current channel.
- **Input box**: where you type. <kbd>Enter</kbd> sends.

The title bar reads `nick @ Network / #channel - nexchat`.

![The nexchat window with a light colour scheme](screenshots/nexchat-light.png)

> [!NOTE]
> On Linux the window needs a Wayland compositor. The compositor places the
> window, so its position is not remembered.

## Typing

Type a message and press <kbd>Enter</kbd>. <kbd>Shift</kbd>+<kbd>Enter</kbd>
starts a new line in the same message. <kbd>Tab</kbd> completes a nick, channel
or command. <kbd>Up</kbd> and <kbd>Down</kbd> bring back lines you typed before.

A line that starts with `/` is a command, and a list of commands opens as soon
as you type the slash. See [commands](commands.md).

A paste always goes into the input box first, with its lines kept as lines.
Nothing is sent until you press <kbd>Enter</kbd>, and nexchat asks before
sending more lines at once than the setting `gui_input_paste_max` allows.

When spell checking is on (the setting `gui_input_spell`) and a dictionary is
available, misspelled words are underlined. Right-click one for suggestions.

## Tree or tabs, and the View menu

**View > Channel Switcher** chooses between **Tree** (a list at the side,
channels under their network) and **Tabs**. In the tree, click the arrow beside
a network to fold its channels away.

A tree is always at the side. Choosing **Tree** while the tabs are along the
top or bottom moves the switcher to the left, and choosing **Tabs** puts them
along the bottom. For tabs down the side, or a tree on the right, choose the
place in **Settings > Preferences > Channel switcher**.

The rest of the View menu shows and hides parts of the window:

| Item | What it does |
|---|---|
| Menu Bar | Shows or hides the menu bar. <kbd>Ctrl</kbd>+<kbd>F9</kbd> brings it back |
| Topic Bar | Shows or hides the topic |
| User List | Shows or hides the user list (<kbd>Ctrl</kbd>+<kbd>F7</kbd>) |
| User List Buttons | Shows or hides the buttons under the user list |
| Mode Buttons | Shows or hides the channel mode buttons |
| Network Meters | Off, Graph, Text or Both, for the lag and send-queue meters |
| Fullscreen | Fills the screen (<kbd>F11</kbd>) |

Drag the edge between the tree and the chat, or the chat and the user list, to
make a pane wider or narrower. The sizes are remembered.

## The menus

On Linux and Windows the first menu is labelled **HexChat**. On macOS it is
**File**.

| Menu | What is in it |
|---|---|
| HexChat / File | Network List, New (Server Tab, Channel Tab), Load Plugin or Script..., Close, Quit |
| View | The items in the table above, and Channel Switcher |
| Server | Disconnect, Reconnect, Join a Channel..., Channel List, Bouncer..., Marked Away |
| Usermenu | Your own menu of commands. It is shown only when the setting `gui_usermenu` is on |
| Settings | Preferences, and the editors listed under [Settings menu](#the-settings-menu) |
| Window | The dialogs listed under [Window menu](#the-window-menu), then Reset Marker Line, Move to Marker Line, Copy Selection, Clear Text, Save Text..., Go To..., Search |
| Help | Contents, About |

Some things to know:

- **Network List** (<kbd>Ctrl</kbd>+<kbd>S</kbd>) is where you pick a network
  and connect.
- **Channel List** shows the server's channels to search and join. **Bouncer...**
  opens the window described in [bouncer](bouncer.md).
- **Marked Away** (<kbd>Alt</kbd>+<kbd>A</kbd>) marks you away, and back again.
- **Save Text...** writes the current tab's text to a file. **Clear Text**
  empties the tab.
- The marker line is drawn after the last text you have seen. **Reset Marker
  Line** puts it at the end; **Move to Marker Line** scrolls to it.
- **Help > Contents** (<kbd>F1</kbd>) opens nexchat's online manual in your
  browser.
- Closing the window quits nexchat, unless the setting `gui_tray_close` is on
  and the window can hide. Then nexchat keeps running in the tray or the Dock.

All the shortcuts are in [keyboard and mouse](keys.md).

## Right-click menus

| Right-click on | You get |
|---|---|
| A nick, in the user list or in the chat | The nick's name, then your User List Popup menu: the actions for a person. Edit it in **Settings > User List Popup** |
| A tab or tree row | Clear Text and Close. A server's row also has Reconnect and Disconnect |
| A link in the chat | Open the link, or copy it. A link to a picture also has [View Image](#pictures) |
| Other chat text | Reply and React (when the message can be replied to), Copy, Copy Line, Select All, Search Text, Clear Text and Save Text, then every menu of the menu bar as a submenu |
| The input box | Cut, Copy, Paste, Delete, Select All; formatting codes (Bold, Underline, Italic, Strikethrough, Normal) and colour codes; for a misspelled word, suggestions, Add and Ignore All |

**Reply** shows a bar over the input box. What you send next is sent as an
answer to that message. Click the bar or press <kbd>Esc</kbd> to cancel.

**React** puts an emoji on the message, or takes yours off again. More in
[IRCv3](ircv3.md#reactions).

## Pictures

Click a link to a picture to see it in the window, without a browser. GIFs and
animated WebPs move. <kbd>Ctrl</kbd>+click opens the link in your browser
instead. If the link turns out to be a page, or a kind of picture nexchat can't
show, your browser opens it.

| To | Do this |
|---|---|
| Look closer, and back | Click the picture, or turn the wheel. <kbd>+</kbd>, <kbd>-</kbd> and <kbd>0</kbd> work too, and <kbd>1</kbd> is its own size |
| Move around in it | Drag |
| See the other pictures linked to in the same tab | <kbd>Left</kbd> and <kbd>Right</kbd>, or the arrows at the sides |
| Stop one that moves, and start it again | <kbd>Space</kbd>, or **Pause** |
| Save it | <kbd>Ctrl</kbd>+<kbd>S</kbd>, or **Save** |
| Copy its link | <kbd>Ctrl</kbd>+<kbd>C</kbd>, or **Copy Link** |
| Open it in your browser | <kbd>Enter</kbd>, or **Browser** |
| Close it | <kbd>Esc</kbd>, **Close**, or a click beside it |

It shows PNG, JPEG, GIF and WebP, up to 32 MB. On Linux and BSD, JPEG needs
libjpeg-turbo's `libturbojpeg` and WebP needs `libwebpdemux`, which most
desktops have. On Windows it shows PNG and GIF only. On macOS an animated WebP
shows its first frame.

nexchat fetches a picture only when you ask for it, because its site then sees
your IP address. The last few are kept in memory, so going back to one doesn't
ask its site again. With `/set gui_url_preview off`, a click opens the browser.

## The user list

Click a nick to select it. Double-click runs the command in the setting
`gui_ulist_doubleclick`. Right-click opens the nick menu.
<kbd>Shift</kbd>+<kbd>PgUp</kbd> and <kbd>Shift</kbd>+<kbd>PgDn</kbd> move the
selection from the keyboard.

With **View > User List Buttons** on, a row of buttons sits under the list. A
button runs its command on the selected nick. Choose the buttons in
**Settings > User List Buttons**.

## Go To

<kbd>Ctrl</kbd>+<kbd>P</kbd> (**Window > Go To...**) opens a line to type in,
with your tabs under it. A few letters of a name are enough: `nex` finds
`#nexchat`. Once you type, it also finds menu items and commands.

- It opens on the tab you're in, with the others in the tree's order around it
  and how much is unread beside them.
- <kbd>Up</kbd>, <kbd>Down</kbd>, <kbd>PgUp</kbd> and <kbd>PgDn</kbd> pick a
  row, <kbd>Enter</kbd> or a click goes to it. A command is put in the input
  box, for you to finish.
- With the same channel on two networks, add the network: `libera nex`.
- <kbd>Esc</kbd>, <kbd>Ctrl</kbd>+<kbd>P</kbd> or a click outside closes it.

## Searching the text

<kbd>Ctrl</kbd>+<kbd>F</kbd> opens the find bar. If you have selected a few
words of one line in the chat, it starts with those.

- <kbd>Enter</kbd> or <kbd>Up</kbd> goes to the older match,
  <kbd>Shift</kbd>+<kbd>Enter</kbd> or <kbd>Down</kbd> to the newer one. It
  wraps around at both ends.
- The bar has buttons for previous and next, highlight all matches, match case,
  and regex (a regular expression, a pattern language for text).
- <kbd>Ctrl</kbd>+<kbd>G</kbd> and <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>G</kbd>
  are Search Next and Search Previous from anywhere.
- <kbd>Esc</kbd> closes the bar.

To search every tab or your saved logs, use `/lastlog`. See
[commands](commands.md).

## Selecting and copying

Drag over chat text to select it. Drag past the top or bottom edge and the chat
scrolls while you select. <kbd>Shift</kbd>+click extends the selection to where
you click. <kbd>Esc</kbd> clears it.

Copy with <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>C</kbd>, with
**Window > Copy Selection**, or with <kbd>Ctrl</kbd>+<kbd>C</kbd> when nothing
is selected in the input box. The right-click menu has **Copy** and
**Copy Line**.

> [!TIP]
> Autocopy: with the setting `text_autocopy_text` on, selected text goes to the
> clipboard as soon as you let go of the mouse.

On Linux, a selection can also be pasted with a middle-click, in nexchat's
input box or in another program.

## Text size

<kbd>Ctrl</kbd>+<kbd>=</kbd> makes the text larger, <kbd>Ctrl</kbd>+<kbd>-</kbd>
smaller, and <kbd>Ctrl</kbd>+<kbd>0</kbd> puts it back to 100%. Holding
<kbd>Ctrl</kbd> and turning the wheel over the chat does the same. Each step is
10%, between 50% and 300%. These work while the setting `gui_zoom_keys` is on.

## Colours and looks

nexchat starts in Clearlooks, HexChat's own look. **View > Theme** has over a
hundred others, on shelves: scenes drawn behind the chat (a skyline, falling
petals, digital rain), neon, editor schemes, old machines and more. A click uses
a theme at once.

- The search finds a theme by its name or by a word on it, such as "paper" or
  "purple". <kbd>Ctrl</kbd>+<kbd>F</kbd> goes there, and <kbd>Return</kbd> uses
  the first one found.
- The arrow keys go from theme to theme.
- **Surprise Me** picks one from the shelf you're on. **Undo** goes back to the
  one before.

Most themes have a light and a dark side; some are dark (or red) all day. Your colours
from HexChat (`colors.conf`) come along when your settings are copied; see
[coming from HexChat](coming-from-hexchat.md).

nexchat checks whether the system is set to light or dark when it starts and
each time the window gets focus.

## The Window menu

| Dialog | What it is |
|---|---|
| Ban List | The bans, exempts, invites and quiets of the current channel |
| Character Chart | A chart of characters |
| Direct Chat | Direct (DCC) chats |
| File Transfers | Files being sent and received, with their status and size. See [dcc](dcc.md) |
| Friends List | People you are told about when they come online (`/notify`) |
| Ignore List | People whose messages you do not see (`/ignore`) |
| Mentions | Lines that mentioned you, and private messages |
| Plugins and Scripts | What is loaded: name, version, file and description. See [scripts](scripts.md) |
| Raw Log | The lines that go to and come from the server |
| URL Grabber | Links that appeared in the chat |

Close any of them with <kbd>Esc</kbd> or <kbd>Ctrl</kbd>+<kbd>W</kbd>.

## The Settings menu

Under **Preferences** are editors for lists that are yours to change:

| Editor | What it holds |
|---|---|
| Auto Replace | Words that are replaced as you type them |
| CTCP Replies | What nexchat answers to CTCP questions from other clients |
| Dialog Buttons | A list of buttons for private chat tabs. The window does not draw these buttons at present |
| Keyboard Shortcuts | The keys in `keybindings.conf`. See [keys](keys.md) |
| Text Events | The wording of the lines nexchat prints |
| URL Handlers | Programs for opening links, shown in a link's right-click menu. `%s` in the command is the link, for example `firefox --private-window %s`. No shell reads the command, so `\|`, `&` and `$` do nothing in it |
| User Commands | Your own slash commands. See [commands](commands.md) |
| User List Buttons | The buttons under the user list |
| User List Popup | The right-click menu of a nick |
| Usermenu | The items of the Usermenu |

## Preferences

**Settings > Preferences** (<kbd>Ctrl</kbd>+<kbd>,</kbd>, and in the app menu
on macOS) holds every setting of the window.
Each one is described in [settings](settings.md).
