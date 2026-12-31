# Commands

How slash commands work in nexchat, and every built-in command with its arguments.

## How commands work

A line that starts with `/` is a command. Any other line is sent as a message to
the channel or person in the current tab.

```irc
/join #nexchat
/me waves hello
/msg alice are you around?
```

- Command names are not case sensitive: `/JOIN` and `/join` are the same.
- In the tables below, `<name>` is something you fill in, `[name]` is optional
  and `a|b` is a choice.
- To send a line that itself starts with a slash, double it: `//join is how you
  join` sends `/join is how you join`. `/say <text>` does the same.
- A command nexchat does not know is sent to the server as it is, when you are
  connected. That is how `/whois alice` works: the server answers it. When you
  are not connected, nexchat says the command is unknown and suggests the
  nearest name.
- Some commands need a connection or a channel. nexchat tells you when one is
  missing.
- The command character is the setting `input_command_char`. It is `/` unless
  you change it. See [settings](settings.md).

The window and the terminal UI take the same commands.

## The list that opens as you type

Type `/` and a list of commands opens over the input box, the most used ones
first, each with what to type after it and what it does. Keep typing to narrow
it. <kbd>Up</kbd> and <kbd>Down</kbd> pick a command, <kbd>Tab</kbd> fills it
in, <kbd>Esc</kbd> closes the list. Once the command is in, the list shows its
arguments and marks the one you are on.

<kbd>Enter</kbd> fills in the lit command too, when you have typed only its
beginning (`/jo` becomes `/join `) or picked one with the arrows. A second
<kbd>Enter</kbd> sends it. A command you typed in full is sent as it is, and
so is one that belongs to the server (`/who`, `/stats`, `/ns`), even where a
command of nexchat begins the same way.

Turn the list off with `/set gui_input_cmdhelp off`.

## Getting help

| Type | You get |
|---|---|
| `/help` | The names of all commands: built in, your own, and the ones plugins add |
| `/help <command>` | The usage line of one command, for example `/help join` |
| `/help -l` | The list in its long form |

## Your own commands

A user command is a short name for a longer command. They are kept in
`commands.conf` in your config folder, and edited in **Settings > User
Commands**. A user command with the same name as a built-in one runs first.

In the text of a user command, `%2` is the first word you typed after the name,
`%3` the second, and so on. `&2` is the first word and everything after it.
`%c` is the current channel, `%n` your nick, `%e` the network and `%v` the
nexchat version.

These come predefined:

| Name | Runs |
|---|---|
| `/j` | `join &2` |
| `/leave` | `part &2` |
| `/m` | `msg &2` |
| `/action` | `me &2` |
| `/ame`, `/amsg` | `allchan me &2`, `allchan say &2` |
| `/anick` | `allserv nick &2` |
| `/chat`, `/dialog` | `dcc chat %2`, `query %2` |
| `/dmsg` | `msg =%2 &3` |
| `/omsg`, `/onotice` | `msg @%c &2`, `notice @%c &2` |
| `/banlist` | `quote MODE %c +b` |
| `/umode` | `mode %n &2` |
| `/grep` | `lastlog -r -- &2` |
| `/ignall` | `ignore %2!*@* ALL` |
| `/raw` | `quote &2` |
| `/wi`, `/wii` | `quote WHOIS %2`, `quote WHOIS %2 %2` |
| `/ver`, `/version` | `ctcp %2 VERSION` |
| `/sping` | `ping` |
| `/sslserver` | `server -ssl &2` |
| `/sv` | `echo nexchat %v %m` |
| `/exit` | `quit` |
| `/kill`, `/squery`, `/wallops` | `quote KILL %2 :&3`, `quote SQUERY %2 :&3`, `quote WALLOPS :&2` |
| `/servhelp`, `/uptime` | `quote HELP`, `quote STATS u` |

## Connecting

TLS is the encryption that keeps the connection private. nexchat uses it unless
you say otherwise.

| Command | What it does |
|---|---|
| `/server [-insecure\|-ssl\|-ssl-noverify] <host> [<port>] [<password>]` | Connects in this tab. `<host>` is an address or a name from the Network List. The port is 6697 with TLS, 6667 with `-insecure`. `-ssl-noverify` encrypts but does not check the certificate |
| `/newserver [-noconnect] <hostname> [<port>]` | Connects in a new server tab and keeps this one. `-noconnect` only opens the tab |
| `/servchan [-insecure\|-ssl\|-ssl-noverify] <host> <port> <channel>` | Connects and joins a channel |
| `/reconnect [-ssl\|-ssl-noverify] [<host>] [<port>] [<password>]` | Connects to this server again, or to the host you give. `/reconnect ALL` does it for every connected server |
| `/discon` | Disconnects from the server. The tab stays open |
| `/quit [<reason>]` | Disconnects from the current server, with a goodbye message |
| `/addserver <NewNetwork> <hostname/port>` | Adds a server to a network in the Network List, and the network too if it is new |
| `/gate <host> [<port>]` | Connects through a gateway host, without TLS. The port is 23 unless you give one |
| `/url <url>` | Opens a link. An `irc://` link to a server you are already on joins its channel there |
| `/charset [<encoding>]` | Shows or changes the text encoding of this connection |
| `/id <password>` | Identifies you to NickServ, the service that guards registered nicks |
| `/register <password> [<email>]` | Makes the nick you have now your account on this network, and saves the login. See [IRCv3](ircv3.md#registering-an-account) |
| `/verify <code>` | Finishes `/register` with the code the network sent you |
| `/setname <real name>` | Changes the real name others see in `/whois`, on servers that allow it without reconnecting |
| `/displayname <name>` | Sets the name shown next to your nick, on servers that keep one. See [IRCv3](ircv3.md#display-names-statuses-and-avatars) |
| `/avatar <link>` | Sets the picture others can open for you, on the same servers |
| `/metadata [<nick or #channel>] [set <key> <text>, unset <key>, get <key>, clear]` | Shows or changes what the server keeps about you, someone or a channel |
| `/ghost <nick> [password]` | Asks NickServ to remove an old connection that holds your nick |
| `/lagcheck` | Measures the lag (the delay between you and the server) now |
| `/flushq` | Empties this server's queue of lines waiting to be sent |

## Channels

| Command | What it does |
|---|---|
| `/join <channel>` | Joins a channel. A second word is sent as the channel's password. If you are already in it, its tab comes to the front |
| `/part [<channel>] [<reason>]` | Leaves the channel you name, or the current one |
| `/cycle [<channel>]` | Leaves the channel and joins it again at once |
| `/topic [<topic>]` | Sets the topic, or shows it when you give none |
| `/names [channel]` | Lists the nicks in the channel |
| `/list` | Opens the Channel List, where you can search the server's channels and join one |
| `/invite <nick> [<channel>]` | Invites someone to a channel, the current one unless you name another |
| `/mode <#channel or nick> <+/-modes> [values]` | Changes channel or user modes (the server's on/off settings). In a channel tab you can leave the target out: `/mode +m` |

## Talking

| Command | What it does |
|---|---|
| `/say <text>` | Sends the text as it is, even when it starts with `/` |
| `/me <action>` | Sends an action, shown in the third person: `/me jumps` |
| `/msg <nick> <message>` | Sends a private message. A nick of `.` means the last person you messaged; `=nick` sends over a DCC chat |
| `/query [-nofocus] <nick> [message]` | Opens a private chat tab with someone, and sends the message if you give one. `-nofocus` opens it in the background |
| `/notice <nick/channel> <message>` | Sends a notice, a message that clients do not answer automatically |
| `/reply [<nick> [<message>]]` | Answers that person's last message here, on servers that pass replies on. With no message, you write the reply in the input box. With no nick, you pick the message from a list |
| `/delete [<nick> [<reason>]]` | Takes back your last message here, or as an operator someone else's, on servers that allow it |
| `/react [<nick>] <emoji>` | Puts an emoji on the newest message here, or on that person's last one. `+1`, `heart`, `lol`, `tada` and other names work too. See [IRCv3](ircv3.md#reactions) |
| `/unreact [<nick>] <emoji>` | Takes your emoji off again |
| `/ctcp <nick> <message>` | Asks someone's client a question. Common ones are `VERSION` and `USERINFO` |
| `/nctcp <nick> <message>` | Sends a CTCP notice (the answer side of `/ctcp`) |
| `/ping <nick \| channel>` | Measures how fast a person or channel answers. With no target it pings the server |
| `/wallchop <message>` | Sends a notice to all operators of the current channel |
| `/allchan <cmd>` | Runs a command in every channel you are in |
| `/allchanl <cmd>` | Runs a command in every channel on the current server |
| `/allserv <cmd>` | Runs a command on every server you are connected to |
| `/doat <channel,list,/network> <command>` | Runs a command in the channels you list. `#chan/Network` picks the network; either part can be left out |

## People and moderation

There is no built-in `/whois`: it goes to the server, which answers it.

| Command | What it does |
|---|---|
| `/ignore <mask> <types..> <options..>` | Stops showing what someone sends. See below. With no arguments it shows your ignore list |
| `/unignore <mask> [QUIET]` | Removes an ignore |
| `/notify [-n network1[,network2,...]] [<nick>]` | Adds someone to your friends list, so you are told when they come online. If they are on it already, removes them. With no nick it shows the list |
| `/dns <nick\|host\|ip>` | Looks up an address. Give the nick of someone in the current channel to look up that person's host |
| `/country [-s] <code\|wildcard>` | Says which country a two-letter code is: `au` is Australia. `-s` searches |
| `/userlist` | Prints the channel's users with host, op and voice state, away state and when they last spoke |
| `/uselect [-a] [-s] <nick1> <nick2> etc` | Meant to select nicks in the user list. It does nothing at present |

In `/ignore`, the mask is a nick or a host mask such as `*!*@*.example.com`.
The types are `PRIV` (private messages), `CHAN` (messages in channels), `NOTI`
(notices), `CTCP`, `DCC`, `INVI` (invites) or `ALL`. Leave the types out and
`ALL` is used. The options are `NOSAVE` (only until you quit) and `QUIET` (no
confirmation).

The commands below need operator rights in the channel. An operator (op, shown
with `@`) is someone who runs the channel.

| Command | What it does |
|---|---|
| `/op <nick>`, `/deop <nick>` | Gives or takes operator status |
| `/hop <nick>`, `/dehop <nick>` | Gives or takes half-operator status |
| `/voice <nick>`, `/devoice <nick>` | Gives or takes voice, the right to talk in a moderated channel |
| `/kick <nick> [reason]` | Removes someone from the channel. They can come back |
| `/ban <mask> [<bantype>]` | Bans everyone who matches the mask from joining. It does not remove people already inside |
| `/kickban <nick> [reason]` | Bans, then kicks |
| `/unban <mask> [<mask>...]` | Lifts bans |
| `/quiet <mask> [<quiettype>]` | Stops everyone who matches the mask from talking, on servers that have it. With no mask it asks for the quiet list |
| `/unquiet <mask> [<mask>...]` | Lifts quiets |
| `/mop`, `/mdeop` | Ops everyone, or removes op from every operator |
| `/mhop`, `/mdehop` | The same for half-operators |
| `/mkick` | Kicks everyone except you |

## Your status

| Command | What it does |
|---|---|
| `/nick <nickname>` | Changes your nick. If your first choice was in use when you connected, nexchat takes it back once it is free, unless you pick another with `/nick` or a bouncer holds the nick |
| `/away [<reason>]` | Marks you away. People who message you are told the reason |
| `/back` | Marks you back |

## Windows and display

| Command | What it does |
|---|---|
| `/clear [ALL\|HISTORY\|[-]<amount>]` | Clears the text of this tab. `ALL` clears every tab, `HISTORY` forgets the lines you typed, a number clears only that many lines |
| `/close [-m]` | Closes the current tab. `-m` closes all private chats |
| `/settab <new name>` | Renames this tab. The `tab_trunc` length limit still applies |
| `/lastlog [-a] [-l] [-s] [-h] [-m] [-r] [--] <string>` | Searches the chat and shows the matching lines in a tab of their own. See below |
| `/catchup` | Shows what you missed in every tab, summed up in a tab of its own. See [Catching up](logging.md#catching-up) |
| `/echo <text>` | Prints text that only you see |
| `/settext <new text>` | Replaces what is in the input box |
| `/setcursor [-\|+]<position>` | Moves the caret in the input box, to a position or by a number of places |
| `/splay <soundfile>` | Plays a sound file |
| `/gui [APPLY\|ATTACH\|DETACH\|SHOW\|HIDE\|FOCUS\|FLASH\|ICONIFY]` | Controls the window, mostly for scripts. `SHOW`, `HIDE`, `FOCUS` and `FLASH` act; the other words are accepted and do nothing |
| `/gui [MSGBOX <text>\|MENU TOGGLE]` | `MSGBOX` shows a message. `MENU TOGGLE` hides the menu bar, or brings it back |
| `/gui COLOR <n> [-NOOVERRIDE]` | Sets the colour of this tab's name |
| `/menu [-eX] [-i<ICONFILE>] [-k<mod>,<key>] [-m] [-pX] [-r<X,group>] [-tX] {ADD\|DEL} <path> [command] [unselect command]` | Adds or removes a menu item. For scripts |
| `/addbutton <name> <action>` | Adds a button to the row under the user list in the window. The row is not redrawn at once: the button shows the next time the window reloads its menus, for example after a change in Preferences. In a private chat tab, and in the terminal, it has no visible effect |
| `/delbutton <name>` | Removes a button from that row, with the same delay |
| `/tray -b <title> <text>` | Shows a notification. The other `/tray` forms (`-f`, `-i`, `-t`) are accepted and do nothing |

The `/lastlog` options: `-a` searches every open channel and private chat,
`-l` searches your saved log files, `-s` searches a soju bouncer's history,
`-h` highlights what was found, `-m` matches case, `-r` treats the string as a
regular expression, and `--` ends the options so you can search for a string
such as `-r`.

## Settings

| Command | What it does |
|---|---|
| `/set [-e] [-off\|-on] [-quiet] <variable> [<value>]` | Shows a setting, or changes it when you give a value. With no variable it lists them all. `*` and `?` in the name list every match. `-on` and `-off` switch a yes/no setting, `-quiet` prints nothing |
| `/chanopt [-quiet] <variable> [<value>]` | Shows or changes a setting of this channel only. With no variable it lists them |
| `/help` | See [Getting help](#getting-help) |

The `/chanopt` variables are `alert_balloon`, `alert_beep`, `alert_taskbar`,
`alert_tray`, `text_hidejoinpart`, `text_logging`, `text_scrollback` and
`text_strip`. The settings themselves are described in [settings](settings.md).

## Scripts and plugins

| Command | What it does |
|---|---|
| `/load [-e] <file>` | Loads a plugin or script. `-e` runs each line of a text file as a command |
| `/unload <name>` | Unloads a plugin or script |
| `/reload <name>` | Reloads a plugin or script |
| `/timer [-refnum <num>] [-repeat <num>] <seconds> <command>` | Runs a command after a number of seconds, once or `-repeat` times. `/timer` alone lists the timers |
| `/timer [-quiet] -delete <num>` | Removes a timer |
| `/exec [-o] <command>` | Runs a program on your computer and prints its output. `-o` sends the output to the current channel instead |
| `/execwrite [-q\|--]` | Sends data to the running program's input. `-q` hides it from the text, `--` ends the flags |
| `/execstop`, `/execcont` | Pauses the running program, and lets it go on |
| `/execkill [-9]` | Stops the running program. `-9` kills it outright |
| `/getstr <default> <command> <prompt>` | Asks for a line of text, then runs the command with it |
| `/getint <default> <command> <prompt>` | Asks for a number, then runs the command with it |
| `/getbool <command> <title> <text>` | Asks a yes/no question, then runs the command with `1` or `0` |
| `/getfile [-folder] [-multi] [-save] <command> <title> [<initial>]` | Asks for a file or folder, then runs the command with it |
| `/quote <text>` | Sends the text to the server exactly as written |
| `/recv <text>` | Handles the text as if the server had sent it |

> [!NOTE]
> The built-in `/exec` commands are not part of nexchat on Windows. There, a
> separate exec plugin can add `/exec`.

Plugins add commands of their own. The notable ones, when the plugin is loaded:

| Command | Plugin | What it does |
|---|---|---|
| `/py LOAD <filename>`, `/py UNLOAD <filename\|name>`, `/py RELOAD <filename\|name>`, `/py LIST`, `/py EXEC <command>`, `/py CONSOLE`, `/py ABOUT` | Python | Manages Python scripts and runs Python code |
| `/lua load <filename>`, `/lua unload <filename>`, `/lua reload <filename>`, `/lua exec <code>`, `/lua inject <filename> <code>`, `/lua reset`, `/lua list`, `/lua console` | Lua | Manages Lua scripts and runs Lua code |
| `/pl <perl code>` | Perl | Runs Perl code |
| `/pl_reload <filename.pl>`, `/unloadall`, `/reloadall` | Perl | Reloads one Perl script, or unloads or reloads all of them |
| `/setkey [<nick or #channel>] [<mode>:]<password>` | fishlim | Sets the encryption key for a channel or nick. Modes: `ECB`, `CBC` |
| `/delkey [<nick or #channel>]` | fishlim | Deletes that key |
| `/keyx [<nick>]` | fishlim | Agrees on a key with someone (DH1080 key exchange) |
| `/msg+ <nick or #channel> <message>`, `/notice+ <nick or #channel> <notice>`, `/topic+ <topic>` | fishlim | Sends an encrypted message or notice, or sets an encrypted topic |
| `/sysinfo [-e\|-o] [CLIENT\|OS\|CPU\|RAM\|DISK\|VGA\|SOUND\|ETHERNET\|UPTIME]` | sysinfo | Prints details about your system, or a summary with no argument |
| `/sysinfo SET <variable>` | sysinfo | Changes one of the plugin's own settings |

The checksum plugin adds no command. It prints a SHA-256 checksum for files
that arrive over DCC. More on writing and loading scripts is in
[scripts](scripts.md).

## Files and DCC

DCC sends files and chats directly between you and the other person, not
through the server. See [dcc](dcc.md).

| Command | What it does |
|---|---|
| `/dcc send [-maxcps=#] <nick> [file]` | Sends a file to someone |
| `/dcc psend [-maxcps=#] <nick> [file]` | Sends a file in passive mode |
| `/dcc get <nick>` | Accepts a file someone offered |
| `/dcc chat <nick>` | Offers a direct chat |
| `/dcc pchat <nick>` | Offers a direct chat in passive mode |
| `/dcc list` | Shows the transfers |
| `/dcc close <type> <nick> <file>` | Cancels a transfer: `/dcc close send johnsmith file.tar.gz` |
| `/send <nick> [<file>]` | Sends a file, choosing passive mode by itself when your address is a private one |

## Bouncer

A bouncer stays connected for you while nexchat is closed. The full guide is
[bouncer](bouncer.md).

| Command | What it does |
|---|---|
| `/bouncer` | Says what the current tab is connected through |
| `/bouncer SETUP [<network>...]` | Runs soju for you (it has to be installed) and moves your networks onto it |
| `/bouncer REMOVE` | Stops the bouncer nexchat runs. Every network connects directly again |
| `/bouncer LIST` | Shows what you are connected through, and its networks |
| `/bouncer ADD <name> <host>[:port] [-notls] [nick]` | Has the bouncer join a network |
| `/bouncer DEL <name>` | Has the bouncer leave a network |
| `/bouncer ON`, `/bouncer OFF` | Stays online on this network after you quit, or stops doing so |

## The rest

| Command | What it does |
|---|---|
| `/identd <port> <username>` | Sets the name the built-in ident server answers with for a port, for the next 30 seconds |
| `/debug` | Prints nexchat's internal tables of tabs and servers |
| `/killall` | Exits nexchat at once |
