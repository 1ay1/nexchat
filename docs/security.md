# Security and privacy

How nexchat protects your connection, what it keeps on disk, and what other people can see about you.

## Encrypted connections (TLS)

TLS encrypts everything between you and the IRC server. Some labels in nexchat
still call it by its old name, SSL.

nexchat connects with TLS unless you say otherwise:

```irc
/server irc.example.org
/server -insecure irc.example.org
```

| Connection | Port used when you give none |
|---|---|
| TLS (the default) | 6697 |
| Plain, with `-insecure` | 6667 |

For a network in the Network List, the switch is **Use SSL for all the
servers**.

Each time a TLS connection is made, the server tab shows the server's
certificate (who it is for, who issued it, its dates) and the TLS version and
cipher in use. nexchat checks that the certificate is valid and that it is for
the host you connected to. If either check fails, the connection fails and the
tab says why.

## Accepting an invalid certificate

Some servers have a certificate nexchat cannot check, for example one they
signed themselves. Open the network in the Network List and turn on **Accept
invalid SSL certificates**. For one connection:

```irc
/server -ssl-noverify irc.example.org
```

With it on, nexchat connects anyway when the certificate is self-signed, has
expired, comes from an unknown issuer or is for another host name. The server
tab still shows the problem, marked "Ignored". A host that asked for TLS only
([STS](ircv3.md)) is the exception: it needs a valid certificate.

> [!WARNING]
> The connection is still encrypted, but you no longer know who is at the
> other end. Someone in between could read everything, passwords included.

## Client certificates

A client certificate identifies you to the server without a password. nexchat
looks for one each time it makes a TLS connection:

1. `certs/<network name>.pem` in your config folder, for that network only.
2. `certs/client.pem` in your config folder, for every network.

The file is in PEM format and holds both the certificate and its private key.

| System | Config folder |
|---|---|
| Linux, BSD, macOS | `~/.config/nexchat` |
| Windows | `%APPDATA%\nexchat` |

To log in with it, set the network's **Login method** to **SASL EXTERNAL
(cert)**.

## Logging in

The **Login method** of a network decides how your password is used. The SASL
methods log you in while connecting, before you join anything: PLAIN,
SCRAM-SHA-1, SCRAM-SHA-256, SCRAM-SHA-512 and EXTERNAL. The others are a
server password, a message to NickServ, Challenge Auth and your own connect
commands. See [IRCv3 and modern IRC](ircv3.md).

A server can also tell nexchat to use TLS only (STS). nexchat then reconnects
encrypted and keeps doing so for that host. This is also in
[IRCv3 and modern IRC](ircv3.md).

## Proxies

A proxy is a server your connection goes through. Set one in **Preferences >
Network > Network setup > Proxy Server**:

| Preference | Setting | Choices |
|---|---|---|
| Hostname, Port | `net_proxy_host`, `net_proxy_port` | |
| Type | `net_proxy_type` | (Disabled), Wingate, SOCKS4, SOCKS5, HTTP, Auto |
| Use proxy for | `net_proxy_use` | All connections, IRC server only, DCC only |
| Use authentication | `net_proxy_auth` | HTTP or SOCKS5 only |
| Username, Password | `net_proxy_user`, `net_proxy_pass` | |

**Auto** asks the system which proxy to use. To keep one network off the
proxy, turn on **Bypass the proxy** in that network's settings.

## What other people can see

| What | Who sees it | How to change it |
|---|---|---|
| Client name, version and a description of your system | anyone who sends you a CTCP VERSION request | `/set irc_hide_version on` |
| User name | everyone | it starts as your login name on this computer: `/set irc_user_name <name>`, or per network in the Network List |
| Real name | everyone | it starts as the word `realname`, not your name: **Preferences > Chatting > Advanced > Real name** |
| Your IP address | the person you send a file to or open a direct chat with | see [File transfers and direct chat](dcc.md) |
| That you are typing | the channel or person you type to | off by default: **Preferences > Interface > Input box > Let others see when I'm typing** |
| How far you have read | the server or bouncer, where it has read markers | no setting |
| Your IP address, to a web site | the site of an image link you click or choose to view | the image is fetched only when you click its link, choose View Image (Preview Image in the terminal) or step to it: `/set gui_url_preview off` |

Your first nick names also start as your login name. Change them in the
Network List.

nexchat can answer ident requests, which give a server your user name. This is
off by default: **Preferences > Network > Identd** (`identd_server`, port
113).

## Passwords and TLS

A login with SASL PLAIN sends the password itself. nexchat only does that over
TLS, or to a server on this computer (a bouncer). On any other connection
without TLS it goes on without logging in, and says so. The SCRAM methods never
send the password, so they work without TLS too.

## Ignoring people

**Window > Ignore List** holds the people you don't want to hear from. Each
entry is a mask, a pattern matching someone's nick and address, and says what
to ignore from it: channel messages, private messages, notices, CTCP requests,
DCC offers and invites. Adding a mask in the window ignores all of them.

By command:

```irc
/ignore <mask> <types..> <options..>
/unignore <mask> [QUIET]
```

The mask is a nick or a host mask such as `*!*@spam.example.org`. A plain
nick is turned into `nick!*@*`. With no type, `ALL` is used. `/ignore` alone
shows your list.

| Word | Kind | What it does |
|---|---|---|
| `PRIV` | type | ignores private messages |
| `CHAN` | type | ignores their messages in channels |
| `NOTI` | type | ignores notices |
| `CTCP` | type | ignores CTCP requests (version, ping and others) |
| `DCC` | type | ignores file and chat offers |
| `INVI` | type | ignores invites |
| `ALL` | type | all six of the above |
| `UNIGNORE` | type | makes the entry an exception for the types given with it: what matches is shown, even when another entry ignores it |
| `NOSAVE` | option | keeps the entry only until you quit |
| `QUIET` | option | prints no confirmation |

```irc
/ignore spammer ALL
/ignore *!*@spam.example.org PRIV NOTI NOSAVE
/unignore *!*@spam.example.org
```

The list is saved in `ignore.conf` in your config folder.

## FiSH encryption

FiSH encrypts the text of messages with Blowfish, using a key that you and
the other side both have. A key is for one channel or for one nick. It comes
with nexchat as the `fishlim` plugin. See
[Scripts and plugins](scripts.md#bundled-plugins).

| Command | What it does |
|---|---|
| `/setkey [<nick or #channel>] [<mode>:]<password>` | Sets the key. Without a nick or channel it is for the current tab. The mode is `ecb` or `cbc`. Without a mode it is ECB |
| `/delkey [<nick or #channel>]` | Deletes the key. Without a name it is the key of the current channel or private chat |
| `/keyx [<nick>]` | Agrees on a key with one person (DH1080 key exchange) and stores it. Without a nick it is the person of the current tab. It does not work for a channel |
| `/topic+ <topic>` | Sets an encrypted topic in the current channel |
| `/notice+ <nick or #channel> <notice>` | Sends an encrypted notice |
| `/msg+ <nick or #channel> <message>` | Sends an encrypted message |

```irc
/setkey #secret cbc:long-shared-password
/keyx alice
/delkey #secret
```

Once a tab has a key, what you type there is sent encrypted, `/me` included.
Your own line is shown with `[ECB]` or `[CBC]` in front, so you can see that
it was encrypted. Messages, notices and topics that arrive are decrypted when
there is a key for them. `/msg`, `/notice` and `/topic` without the `+` send
plain text.

There are two modes. CBC starts every message with 8 random bytes. ECB does
not, so the same text gives the same encrypted text every time. Use CBC when
the other side has it. `/keyx` asks for CBC and falls back to ECB when the
other side does not answer with it.

The keys are in `addon_fishlim.conf` in your config folder, by nick or channel
name only. A key for `#secret` is used on every network that has a `#secret`.

> [!WARNING]
> The keys in `addon_fishlim.conf` are encrypted with a password that is built
> into the program and is the same for everyone. Treat the file as plain text:
> whoever can read it has your keys.

What FiSH does not do:

- Both sides need the same key and a client that knows FiSH. With `/setkey`
  you have to give the other side the key some other way.
- It hides the text of a message. The server and everyone in the channel
  still see who talks to whom, where, when and how much.
- `/keyx` does not check who is at the other end. Whoever can change what
  passes between you, the server for one, can put themselves in between.
- Anyone can start a key exchange with you. nexchat answers by itself and
  stores the new key for that nick, in place of the one it had.

With OpenSSL 3 the plugin needs OpenSSL's `legacy` provider for Blowfish.
Without it the plugin does not load.

## Where passwords are kept

nexchat keeps passwords in files in your config folder. None of them is
encrypted, unless you [keep them in the keyring](#passwords-in-the-keyring).

| What | File | How |
|---|---|---|
| A network's password | `servlist.conf`, the line `P=` | plain text |
| Keys of the channels a network joins | `servlist.conf`, the lines `J=` | plain text |
| Proxy password | `hexchat.conf`, the line `net_proxy_pass` | plain text |
| Password of a bouncer elsewhere | `servlist.conf`, as the password of each of its networks | plain text |
| Password of the bouncer nexchat set up on this computer | `bouncer/password`, and `servlist.conf` for each network that goes through it | plain text |
| A network's own password, once the network goes through that bouncer | `bouncer/pass-<network>` | plain text |
| FiSH keys | `addon_fishlim.conf` | as good as plain text, see [FiSH encryption](#fish-encryption) |

A network has one password. Its **Login method** decides how it is sent: as a
server password, to NickServ or as the SASL password. There is no separate
file or line for a SASL password.

When a network goes through the bouncer on this computer, nexchat also gives
that network's login to the bouncer, which then logs in for you. See
[Bouncers](bouncer.md).

On Linux, BSD and macOS nexchat limits who can read these files:

| File | Readable by |
|---|---|
| `servlist.conf` | only you, set once when the file is first made |
| `hexchat.conf` | only you, set every time it is saved |
| `bouncer` and the files in it | only you |
| `addon_fishlim.conf` | not limited by nexchat |

> [!TIP]
> If you restored `servlist.conf` from a backup or copied it from another
> computer, check that it is still yours alone:
> `chmod 600 ~/.config/nexchat/servlist.conf`. The same command works for
> `addon_fishlim.conf`.

If nexchat copied your HexChat folder at its first start, the same passwords
are still in the HexChat folder too. See
[Coming from HexChat](coming-from-hexchat.md).

### Passwords in the keyring

On Linux and BSD, nexchat can keep passwords in the system's keyring instead:
GNOME Keyring, KWallet, KeePassXC or any other that offers the Secret Service.
Turn on **Preferences > Network > Network setup > Keep passwords in the
system's keyring**, or type `/set net_keyring on`. It is off by default,
because HexChat reads the same files and can't get a password from there.

The passwords of your networks and of the proxy then move to the keyring. The
files keep only a random number for each: the line `K=` in `servlist.conf`,
and `net_proxy_pass_id` in `hexchat.conf`. Turn it off, and the passwords go
back into the files. If the keyring is locked, nexchat asks you to unlock it
first; until you do, they stay in there.

- If the keyring is locked when nexchat starts, it asks you to unlock it. A
  network whose password can't be read is not connected without it.
- If there is no keyring, or you don't unlock it to save a password, the
  password stays in the file as plain text, and nexchat tells you.
- A copy of your config folder on another computer doesn't have these
  passwords. Type them again there, or turn the setting off before you copy.
- A program that runs as you can ask an unlocked keyring for them. The keyring
  protects them in backups, in copies of the folder and on a stolen disk.

These stay in files as they were: channel keys, FiSH keys, and what is in the
`bouncer` folder. That includes the own password of a network that goes
through the bouncer on this computer.

## What is kept on disk

- **Logs** are on by default. They are plain text files in `logs` in your
  config folder, created readable by other accounts on the computer.
- **Scrollback**, the text replayed when you reopen a tab, is on by default in
  `scrollback` in your config folder.
- **Received files** are created readable only by you.

How to turn logs and scrollback off: [Logs, scrollback and search](logging.md).
