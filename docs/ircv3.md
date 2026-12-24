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

## Message times and history

**Server time.** When the server sends the time of each message, nexchat shows
that time, not the time the line arrived. It is on by default: **Preferences >
Chatting > Advanced > Use server time if supported** (`irc_cap_server_time`).

**Chat history.** On servers and bouncers that keep history (soju, Ergo),
joining a channel fetches what was said since the last line you have. It is
shown between `--- While you were away ---` and
`--- N messages you missed, up to here ---`. Scroll up past the top to load
older lines. History lines don't alert you and are not logged a second time.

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

nexchat does not use labeled-response, reactions or bot marking.

## Reference

| Capability | What it gives you |
|---|---|
| `sasl` | login while connecting |
| `sts` | the server can insist on TLS |
| `server-time`, `znc.in/server-time`, `znc.in/server-time-iso` | the real time of each message |
| `batch` | netsplits as one line; needed for history and multi-line messages |
| `draft/chathistory`, `chathistory` | missed messages on join, older lines on scrolling up |
| `message-tags` | replies and typing notices |
| `echo-message` | your own lines confirmed by the server |
| `draft/multiline` | several lines as one message (asked for only when `gui_multiline` is on) |
| `draft/message-redaction` | `/delete`, and seeing what others deleted |
| `draft/read-marker` | read position shared between your devices |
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
