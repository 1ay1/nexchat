# Quick start

From the first window to your first channel: pick a network, choose a nick, connect, join, talk, and log in automatically next time.

## IRC in two sentences

IRC (Internet Relay Chat) is group chat run by many separate **networks**, such as Libera.Chat, and each network has its own **channels**: chat rooms whose names start with `#`. Everyone there goes by a **nick**, a nickname you choose yourself.

## Start nexchat

Start nexchat from your app menu, or type `nexchat` in a terminal. If it isn't installed yet, see [Install](install.md).

This page describes the window. The terminal client (`nexchat --tui`) works the same way, with a few different labels: see "In the terminal" below.

The first thing you see is the **Network List**. It has two parts: **User Information** at the top and **Networks** below.

## Choose a nick

Under **User Information** there are four boxes. nexchat fills them in from your computer's user name, so change them to what you want to be called.

| Box | What it is |
|---|---|
| Nick name | The name others see. |
| Second choice, Third choice | Fallbacks. They start as your user name with `_` and `__` added. |
| User name | The login name sent to the server. |

To change your nick later, type `/nick` and the new one:

```irc
/nick alice_away
```

## Pick a network and connect

1. Under **Networks**, type in the **Find a network** box, for example `libera`.
2. Click the network, for example **Libera.Chat**.
3. Press **Connect**.

The network gets a tab of its own, where the server's messages appear.

The buttons beside the list are **Add**, **Remove**, **Edit...**, **Sort** and **Favor**. Favor puts a star on a network you use, and **Show favorites only** hides the rest. If your network isn't in the list, press **Add**, then **Edit...** and give it a server such as `irc.example.org/6697`.

To open the Network List again, use **HexChat > Network List** or press <kbd>Ctrl</kbd>+<kbd>S</kbd>. Tick **Skip network list on startup** if you don't want it every time.

> [!NOTE]
> On macOS the first menu is called **File**, not HexChat, and shortcuts use <kbd>Cmd</kbd> where this page says <kbd>Ctrl</kbd>. A shortcut with <kbd>Alt</kbd> and a letter does not work there (<kbd>Option</kbd> types a character): use the menu item instead.

You can also connect by typing a command. Use a name from the Network List or an address:

```irc
/server irc.libera.chat
```

## Join a channel

If you know the channel's name, type:

```irc
/join #linux
```

Some channels need a password, called a key. Put it after the name: `/join #channel key`.

There are two other ways:

- **Server > Join a Channel...** asks for the channel to join.
- **Server > Channel List** opens the Channel List. Press **Refresh** to ask the server for its channels. On a big network this takes a while. Type in **Find a channel or topic**, click a channel, and press **Join Channel**.

The channel appears in the channel switcher (the list of your networks and channels), and the user list shows who is in it.

## Talk

Type in the input box at the bottom and press <kbd>Enter</kbd>. Everyone in the channel sees it.

A line that starts with `/` is a command, not a message. When you type `/`, a list of commands and how to use them opens above the input box: <kbd>Up</kbd> and <kbd>Down</kbd> pick one, <kbd>Tab</kbd> or <kbd>Enter</kbd> fills it in, <kbd>Esc</kbd> closes the list.

```irc
/me waves hello
/help join
/help
```

`/me` says what you're doing: it shows as `* you waves hello`. `/help join` explains one command, and `/help` alone lists every command. There is more in [Commands](commands.md).

## Private messages

A private message goes to one person. Nobody else sees it.

| You do | What happens |
|---|---|
| `/query alice` | Opens a tab just for the two of you. |
| `/msg alice are you around?` | Sends one message to alice. |
| Double-click a name in the user list | Opens a private tab with that person. |
| Right-click a name | Opens that person's menu. |

When someone sends you a private message, it opens in a new tab.

## Register your nick and log in automatically

On most networks anyone can use a nick that nobody has registered. To keep yours, register it with the network. The usual way is a message to NickServ, the network's nick service:

```irc
/msg NickServ REGISTER <password> <email>
```

Read what NickServ answers: each network has its own steps.

Then let nexchat log you in every time you connect:

1. Open the Network List (<kbd>Ctrl</kbd>+<kbd>S</kbd>), click your network, and press **Edit...**.
2. Under **You on this network**, set **Login method** to **SASL PLAIN (username + password)**. SASL is a way to log in while connecting, before you join any channel. Libera.Chat and many other networks in the list are already set to it.
3. Type your password in **Password**.
4. Press **Close**. Changes are saved as you make them.

If the network doesn't use SASL, the same list has **NickServ** methods and a **Server password** method.

To log in by hand once, without saving anything:

```irc
/id mypassword
```

> [!WARNING]
> The saved password is kept in `servlist.conf` in your config folder. See [Settings and files](settings.md) and [Security](security.md).

## Join your channels automatically

In the same **Edit...** window:

1. Click the **Channels to join** tab.
2. Press **Add**. A row named `#channel` appears. Change it to your channel's name.
3. If the channel has a key, type it in the **Key (Password)** column.

These channels are joined when you connect. To connect to the network without being asked, tick **Connect when nexchat starts** under **Connection**.

## Away, leaving and quitting

| You do | What happens |
|---|---|
| `/away lunch, back at 2` | Marks you away. People who message you get your reason. |
| `/back` | Marks you back. |
| **Server > Marked Away**, or <kbd>Alt</kbd>+<kbd>A</kbd> | Switches between away and back. |
| `/part` | Leaves the channel you're in. |
| `/close`, or <kbd>Ctrl</kbd>+<kbd>W</kbd> | Leaves the channel and closes its tab. |
| `/discon` | Disconnects from this network. The tab stays open, and `/reconnect` comes back. |
| `/quit see you tomorrow` | Disconnects from this network with a goodbye message. |
| **HexChat > Quit**, or <kbd>Ctrl</kbd>+<kbd>Q</kbd> | Closes nexchat. |

If your connection drops, nexchat reconnects by itself.

## In the terminal

```sh
nexchat --tui
```

Every command on this page works the same. The menus differ a little:

| In the window | In the terminal |
|---|---|
| HexChat > Network List | **nexchat > Network List...**, also <kbd>Ctrl</kbd>+<kbd>S</kbd> |
| User Information | **User info**, the first row of the Network List |
| Connect, Edit... | <kbd>Enter</kbd> connects, <kbd>Tab</kbd> edits the network |
| Channels to join | The **Autojoin** list |
| Connect when nexchat starts | **Connect at startup** |
| Server > Join a Channel... | The same, in the **Server** menu |
| HexChat > Quit | **nexchat > Quit**, also <kbd>Ctrl</kbd>+<kbd>Q</kbd> |

The Server menu there also has **Change Nick...**. See [the terminal client](terminal.md).

## What next

- [The window](window.md) and [the terminal client](terminal.md): what each part is.
- [Keys](keys.md) and [Commands](commands.md): everything you can press and type.
- [Settings and files](settings.md): Preferences, `/set`, and where your files are.
- [Notifications](notifications.md): being told when someone mentions you.
- [Logging](logging.md): the record nexchat keeps of your chats.
- [The bouncer manual](bouncer.md): staying in your channels while your computer is off.
- [Coming from HexChat](coming-from-hexchat.md): what moved and what is new.
- [FAQ](faq.md): common questions.
