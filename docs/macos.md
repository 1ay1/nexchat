# nexchat on macOS

What nexchat needs on a Mac and how it behaves there: the menu bar, Cmd shortcuts, notifications, the Dock and the terminal.

## What it needs

| | |
|---|---|
| Mac | Apple Silicon. There is no Intel build: [build from source](building.md). |
| macOS | 11 or later. |
| Admin rights | Not needed. |

## Installing

One line installs or updates it:

```sh
curl -fsSL https://1ay1.github.io/nexchat/install.sh | sh
```

The script puts `nexchat.app` in `/Applications` (or `~/Applications` if it can't write there) and a `nexchat` command in `~/.local/bin`. There is a Homebrew cask too: `brew install --cask 1ay1/nexchat/nexchat`. [Install](install.md) has the details, updating and removing.

> [!NOTE]
> The app is not notarised yet. Notarising is Apple's check of an app from outside the App Store, and it is on the roadmap. If you download the `.dmg` yourself and drag the app to Applications, open it the first time with a right-click on nexchat and Open. The install script clears the mark macOS puts on downloaded apps, so there it opens normally.

## The menu bar

nexchat's menus are in the Mac's menu bar at the top of the screen, not inside the window.

- About, Preferences, Quit and Fullscreen are where every Mac app has them.
- There is an Edit menu after File, with Undo, Redo, Cut, Copy, Paste and Select All.
- The first menu is called File. Close closes the window in front.

The first time nexchat runs on a Mac, it sets two things the Mac way: the menu bar inside the window is hidden, and closing the window doesn't quit nexchat.

## Keys

Shortcuts that use <kbd>Ctrl</kbd> on other systems use <kbd>Cmd</kbd> on a Mac, and the menus show them that way. <kbd>Ctrl</kbd> still works too, so the shortcuts in [keys](keys.md) can be typed as written.

| Keys | What they do |
|---|---|
| <kbd>Cmd</kbd>+<kbd>C</kbd>, <kbd>Cmd</kbd>+<kbd>X</kbd>, <kbd>Cmd</kbd>+<kbd>V</kbd> | Copy, cut, paste. |
| <kbd>Cmd</kbd>+<kbd>A</kbd> | Select all. |
| <kbd>Cmd</kbd>+<kbd>Z</kbd>, <kbd>Shift</kbd>+<kbd>Cmd</kbd>+<kbd>Z</kbd> | Undo, redo. |
| <kbd>Cmd</kbd>+<kbd>W</kbd> | Close the window in front. |
| <kbd>Cmd</kbd>+<kbd>M</kbd>, <kbd>Cmd</kbd>+<kbd>H</kbd> | Minimize and hide. These belong to macOS. |
| <kbd>Ctrl</kbd>+<kbd>M</kbd>, <kbd>Shift</kbd>+<kbd>Ctrl</kbd>+<kbd>M</kbd> | Reset the marker line, move to it. These stay on <kbd>Ctrl</kbd>, because <kbd>Cmd</kbd>+<kbd>M</kbd> minimizes. |

Shortcuts with <kbd>Ctrl</kbd> and <kbd>Cmd</kbd> held together are left to macOS as well, full screen among them.

Shortcuts written with <kbd>Alt</kbd> are shown with the Option sign in the menus. <kbd>Option</kbd> with a character key is not treated as <kbd>Alt</kbd>: it types the character macOS gives that key.

## Drawing

The window is drawn on the GPU with Metal, Apple's graphics interface. If Metal can't be used, nexchat draws on the CPU instead. It is drawn at the screen's full resolution on Retina displays.

## Light and dark

nexchat follows the system's Appearance setting and checks it again each time its window comes to the front. To fix it, set "Light or dark" in Preferences > Theme to Light or Dark instead of System.

## Choosing files

When nexchat asks for a file or a folder, you get the usual macOS open or save panel.

## Notifications

Notifications go to Notification Center.

- Click one to open the chat it is about.
- You can answer from the notification. The reply is sent to that chat and the window stays where it is.
- When you switch to a chat, or come back to the window with that chat in front, its notifications are taken down.

Which messages notify you is set in Preferences > Alerts. See [notifications](notifications.md).

## The Dock

- The Dock icon carries a number: your unread private messages and mentions.
- "Bounce the Dock icon" in Preferences > Alerts makes the icon bounce for the kinds of message you tick: channel, private, highlight.
- With the window closed, click the Dock icon to bring it back.

## The menu bar icon

nexchat can also sit in the right side of the menu bar. These are in Preferences > Alerts, under Menu Bar:

| Setting | What it does |
|---|---|
| Show nexchat in the menu bar | Shows the icon. |
| Keep running when the window is closed | Closing the window keeps you connected. Bring it back from the Dock icon or with Show Window in the icon's menu. |
| Mark yourself away while the window is hidden | Sets you away when you hide the window, and back when you show it. |
| Light up on channel, private or highlighted messages | Which messages change the icon. |

The icon shows the number of messages for you next to it. It doesn't blink. Its menu lists the chats with new messages, and has Away and Back, Pause Notifications, the Network List, Preferences and Quit.

Preferences has one more Mac setting, under Away: "Away while the screen is locked" marks you away when the screen locks or the Mac sleeps, and back when you unlock it.

## Links

`irc://` and `ircs://` links open in nexchat.

## Secure connections

To check a server's TLS certificate, the app uses the certificates macOS itself trusts, the same ones Safari uses. You don't need Homebrew or anything else installed for that.

## In a terminal

The install script writes a `nexchat` command, so you can start it from a shell. `nexchat --tui` runs the same client inside the terminal, with the same networks and settings:

```sh
nexchat --tui
```

Without the `nexchat` command, use the full path:

```sh
/Applications/nexchat.app/Contents/MacOS/nexchat --tui
```

See [the terminal client](terminal.md).

## Where things are

Settings, logs and scripts are in `~/.config/nexchat`, the same place as on Linux. `nexchat -u` prints the folder. [Settings and files](settings.md) lists what is in it.

## What is not there yet

- A notarised app (see Installing).
- An Intel build.
- The downloaded app has no Lua, Perl or Python script plugins. Build from source for those. See [scripts](scripts.md).
- `--existing`, which hands a link or command to a nexchat that is already running. It needs D-Bus, which the Mac build doesn't use.
- Screen readers can't read the window. The terminal client works with your terminal's.

More in [Questions and troubleshooting](faq.md).
