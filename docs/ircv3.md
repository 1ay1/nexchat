# IRCv3 and modern IRC

What nexchat does with IRCv3, the modern additions to IRC, and how to use each feature.

## What IRCv3 is

IRCv3 is a set of additions to the IRC protocol, such as logging in before you
join, exact times on messages, history, replies and typing notices. Each
addition is called a capability, and when you connect, nexchat and the server
agree on the ones they both have.

You don't switch capabilities on by hand. nexchat asks for every one it knows
that the server offers. A feature the server doesn't have is simply not there.
A few features that change how you look to others are off until you turn them
on in Preferences.

## Logging in with SASL

SASL logs you in to your account while you connect, before you join any
channel. It is set per network: open the network in the Network List, choose a
**Login method** and fill in **Password**.

| Login method | What it uses |
|---|---|
| SASL PLAIN (username + password) | your user name and password |
| SASL SCRAM-SHA-1, SCRAM-SHA-256, SCRAM-SHA-512 | your user name and password |
| SASL EXTERNAL (cert) | a client certificate, no password |

With the password methods, nexchat only asks for SASL when a password is
filled in. If the server lists the methods it accepts and yours is not one of
them, SASL is not used. Where the certificate file goes is in
[Security and privacy](security.md).

## Encryption the server insists on (STS)

A server can say "only talk to me over TLS" (TLS is the encryption also known
as SSL). nexchat obeys:

- Connected in plain text to such a server, it drops the connection and comes
  back encrypted. The server tab says
  `* <host> asks for TLS (STS): reconnecting on port <port>`.
- It remembers this for as long as the server asked, in `sts.conf` in your
  config folder. Later plain connections to that host go over TLS straight
  away: `* <host> requires TLS (STS): using port <port>`.
- Such a host needs a valid certificate, even with **Accept a bad
  certificate** on. If its certificate went bad and you trust it anyway,
  delete the host's line from `sts.conf` while nexchat is closed.

## Message times and history

**Server time.** When the server sends the time of each message, nexchat shows
that time, not the time the line arrived. It is on by default: **Preferences >
Chatting > Advanced > Use the server's clock** (`irc_cap_server_time`).
With it off, new lines get your own clock's time. Missed messages the server
replays keep the time they were said.

**Chat history.** On servers and bouncers that keep history (soju, Ergo),
joining a channel fetches what was said since the last line you have. It is
shown between `--- While you were away ---` and
`--- N messages you missed, up to here ---`. Scroll up past the top to load
older lines. History lines don't alert you and are not logged a second time.
A line you already have is not shown twice, also where the server sends it
again.

Where the server sends them, the history also has what happened between the
messages, at the time it happened: who joined, left or was kicked, new nicks,
topics and modes, and the reactions people put on messages. None of it changes
who is in the channel now. Your own joins and parts are left out. Joins and
parts you have hidden stay hidden, and
where they are grouped into one line, they are in the history too. To see
only what was said (and the reactions to it), turn off **Preferences >
Chatting > Advanced > Show joins, topics and modes in missed messages**
(`irc_history_events`).

Turn it off in **Preferences > Chatting > Advanced > Get missed messages from
the server on join**, or:

```irc
/set irc_chathistory off
```

More about history and bouncers: [the bouncer manual](bouncer.md).

## Replies, long messages and deleting

**Replies.** Point at a message for its Reply button, or type `/reply`:

```irc
/reply
/reply alice
/reply alice yes, that works
```

`/reply` alone lets you choose the message from a list. With a nick, it
answers that person's last message here. With no text, you write the reply in
the input box. On a server that doesn't pass replies on, the text is sent as an
ordinary line starting with the nick. To see what other people's replies
answer, turn on **Preferences > Interface > Input box > Show what replies
answer** (`gui_replies`).

**Messages of several lines.** With **Send several lines as one message**
(`gui_multiline`) on, <kbd>Shift</kbd>+<kbd>Enter</kbd> starts a new line and
the lines go out as one message where the server allows it. Elsewhere each line
is sent on its own. It is off by default and takes effect on the next connect.

**Deleting.** On servers that allow it, `/delete` takes back your last message
in this channel or private chat. An operator can delete someone else's.

```irc
/delete
/delete alice spam
```

When anyone deletes a message, a line says who deleted it and quotes what it
was. On other servers `/delete` answers "This server can't delete messages."

## Reactions

A reaction is an emoji someone puts on a message. nexchat shows it after the
message it belongs to, with who put it there:

```text
alice | is the release out yet?   👍 bob, carol  🎉 dave
```

Four or more people with the same emoji are shown as a count. A reaction to
a message that has scrolled out of what nexchat keeps is shown as a line of
its own.

To react, right-click a message and choose **React**, or type `/react`:

```irc
/react +1
/react alice heart
/unreact alice heart
```

In the terminal, <kbd>Alt</kbd>+<kbd>E</kbd> (or **Server > React to a
Message**) lists the messages here: choose one, then the emoji. A right-click
on a nick has **React** too, for that person's last message.

`/react` with only an emoji is for the newest message here. With a nick first,
it is for that person's last message. You can type the emoji itself or a name
for it:

| Name | Emoji | Name | Emoji |
|---|---|---|---|
| `+1` | 👍 | `-1` | 👎 |
| `heart` | ❤️ | `lol` | 😂 |
| `tada` | 🎉 | `eyes` | 👀 |
| `check` | ✅ | `x` | ❌ |
| `fire` | 🔥 | `thanks` | 🙏 |
| `sad` | 😢 | `wow` | 😮 |
| `think` | 🤔 | `wave` | 👋 |
| `100` | 💯 | `rocket` | 🚀 |
| `clap` | 👏 | | |

Choosing **React** with an emoji you already put there takes it off again.
Reactions need a server that passes them on. Elsewhere `/react` answers "This
server doesn't pass reactions on." To hide other people's reactions, turn off
**Preferences > Interface > Input box > Show reactions** (`gui_reactions`).

## Private messages you missed

On servers and bouncers that keep history, nexchat asks on connecting who
wrote to you in private since you were last there. Each of them gets a tab,
marked as unread, with what was said. The first time on a network it looks
back one week.

This uses the same setting as channel history: `irc_chathistory`. When you
were last on each network is kept in `lastseen.conf` in your config folder.

## Registering an account

An account is what lets you keep your nick and log in with SASL. To make the
nick you have now your account on this network:

```irc
/register correct-horse-battery me@example.org
```

The email is optional where the network doesn't need one. Some networks mail
you a code first:

```irc
/verify 123456
```

Once the network says the account is yours, nexchat saves the login in the
Network List (login method SASL) and uses it every time you connect. This
happens only when no password was set for that network yet.

On a network without account registration, `/register` asks NickServ instead.
NickServ answers with a notice, and the login is not saved for you: put the
password in the Network List yourself.

> [!WARNING]
> The password is what you type after `/register`, so it stays in the input
> box's history until nexchat is closed. Passwords saved in the Network List
> are stored as plain text, unless you keep them in the keyring: see
> [Security and privacy](security.md#where-passwords-are-kept).

## Answers where you asked

In HexChat the answer to `/whois`, `/who` or a failed command lands in the
server's tab, wherever you typed it. On a server that can tell which answer
belongs to which command, nexchat shows it in the tab you typed in. Type this
in a channel:

```irc
/whois nobody
```

and the answer is right there, under what you were reading:

```text
* nobody :No such nick/channel
```

This goes for every command you type in a channel or private chat, also the
ones nexchat doesn't know and passes on. What you say is not affected, and a
message about a channel is still shown in that channel. Ergo and soju are
servers that can do this.

To have answers in the server's tab as before, turn off **Preferences >
Chatting > Advanced > Show a command's answer in the tab it was typed in**
(`irc_answers_here`).

## Display names, statuses and avatars

Some servers keep a few things people say about themselves: a display name,
pronouns, a status, a homepage and a link to a picture (an avatar). nexchat
shows them like this:

- The display name follows the nick in the user list, in a quieter colour.
- A right-click on a nick shows the display name, pronouns and status at the
  top of the menu.
- The same menu has **View Avatar** when
  the person has one. The picture is fetched only when you choose that.
- `/whois` lists what the server adds to it.

To see everything about someone, or a channel, or yourself:

```irc
/metadata alice
/metadata #nexchat
/metadata
```

To set your own:

```irc
/displayname Alice Liddell
/avatar https://example.org/alice.png
/metadata set pronouns she/her
/metadata set status back on Monday
/metadata unset status
```

`/displayname` and `/avatar` last until you disconnect, unless the network
remembers them for your account. To have them set every time you connect, on
every network that keeps them, fill in **Preferences > Chatting > Advanced >
Display name** and **Avatar link** (`irc_display_name`, `irc_avatar`).

A channel operator can set a channel's the same way:
`/metadata #channel set url https://example.org`.

> [!NOTE]
> A display name is whatever its owner typed. The nick is what the server
> vouches for, which is why messages are still shown under the nick.

To not ask the server for any of this, turn off **Preferences > Chatting >
Advanced > Show the names and statuses people set** (`irc_metadata`). It takes
effect on the next connect. On a server without it, `/metadata` answers "This
server doesn't keep display names, avatars and the like."

A bouncer can offer this while the network behind it has no such thing. Then
the network answers "Unknown command" once, nexchat stops asking for the rest
of the connection, and you are not shown the error.

## Typing notices

All three are off until you turn them on, in **Preferences > Interface >
Input box**:

| Preference | Setting | What it does |
|---|---|---|
| Show who is typing | `gui_typing_show` | "alice is typing..." under the input box |
| Also say in the chat when someone starts and stops typing | `gui_typing_chat` | lines in the tab, and in its log |
| Let others see when I'm typing | `gui_typing_send` | tells the channel or person you're typing to |

```irc
/set gui_typing_send off
```

## Read markers

On a server or bouncer with read markers, nexchat tells it how far you have
read each channel and private chat. Read a channel on your phone and it is not
unread on your computer. There is no setting for this: it is used whenever the
server has it.

## Smaller things you will notice

- **Sent lines are confirmed.** Where the server echoes your messages back, a
  line it doesn't have yet is faint.
- **Netsplits are one line.** When servers split or rejoin, each channel gets
  one line naming everyone, not a quit or join line per person.
- **People stay up to date.** Away status, account names, changed hosts and
  changed real names arrive as they happen.
- **Friends list.** nexchat uses the server's `MONITOR` list where there is
  one, else `WATCH`, else it asks now and then. See
  [Alerts and notifications](notifications.md).
- **UTF-8.** A server that announces `UTF8ONLY` is always talked to in UTF-8.
- **Renamed channels.** When a channel is renamed, its tab, its log and its
  place in your auto-join list follow, and a line says who renamed it.
- **Bots.** Someone who says they are a bot has `bot` after their name, in
  the user list and next to what they say.
- **Answers in the right place.** A private answer from a bot to something
  you asked in a channel is shown in that channel.
- **Messages for operators only.** `/msg @#channel text` reaches only the
  channel's operators. Such a message is shown in the channel and starts with
  `(to @#channel)`, yours and other people's.
- **Away from the first second.** If the connection drops while you are
  away, you are marked away again before you rejoin, not after.
- **Your real name.** `/setname New Name` changes the name `/whois` shows,
  without reconnecting.
- **Nothing sent in vain.** Typing notices, replies and reactions are not
  sent to a server that says it drops them.

## Reference

| Capability | What it gives you |
|---|---|
| `sasl` | login while connecting |
| `sts` | the server can insist on TLS |
| `server-time`, `znc.in/server-time`, `znc.in/server-time-iso` | the real time of each message |
| `batch` | netsplits as one line; needed for history and multi-line messages |
| `draft/chathistory`, `chathistory` | missed messages on join, older lines on scrolling up, private messages you missed |
| `draft/event-playback` | joins, parts, topics, modes and reactions in that history (asked for only when history is on) |
| `message-tags` | replies, reactions and typing notices |
| `echo-message` | your own lines confirmed by the server |
| `draft/multiline` | several lines as one message (asked for only when `gui_multiline` is on) |
| `draft/message-redaction` | `/delete`, and seeing what others deleted |
| `draft/read-marker` | read position shared between your devices |
| `draft/channel-rename` | a renamed channel keeps its tab |
| `draft/account-registration` | `/register` and `/verify` |
| `draft/pre-away` | away before you are seen (asked for only when you reconnect away) |
| `labeled-response` | a command's answer in the tab it was typed in |
| `draft/metadata-2` | display names, pronouns, statuses and avatars (asked for only when `irc_metadata` is on) |
| `away-notify` | who is away, as it changes |
| `account-notify`, `account-tag`, `extended-join` | which account someone is logged in to |
| `chghost`, `setname` | changed hosts and real names without a quit and join |
| `invite-notify` | invites to a channel |
| `multi-prefix`, `userhost-in-names` | fuller user lists on join |
| `extended-monitor` | more from the server's friends list |
| `cap-notify` | capabilities the server adds or drops while you're connected |
| `solanum.chat/identify-msg` | whether the sender is logged in |
| `twitch.tv/membership` | asked for where the server offers it |
| `soju.im/bouncer-networks`, `soju.im/bouncer-networks-notify`, `soju.im/search`, `draft/persistence` | bouncer features: see [the bouncer manual](bouncer.md) |

These are not capabilities, but nexchat reads them from the server too:

| What the server says | What nexchat does with it |
|---|---|
| `+draft/react`, `+draft/unreact` | reactions on messages |
| `+draft/reply` | replies |
| `+typing` | typing notices |
| `+draft/channel-context` | a private answer shown in the channel it is about |
| `bot` on a message, `BOT` in the server's features | `bot` in the user list and next to the bot's messages |
| `CLIENTTAGDENY` in the server's features | does not send what the server drops |
| `MSGREFTYPES` in the server's features | asks for history by time where the server can't find a message by its id |
| `METADATA` | what someone or a channel says about itself, as it changes |
| a message to `@#channel` | shown in the channel, saying whom it was for |
| `FAIL`, `WARN`, `NOTE` | errors and notes from the server, in plain words |
