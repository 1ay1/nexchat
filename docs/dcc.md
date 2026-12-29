# File transfers and direct chat (DCC)

How to send and receive files and chat directly with DCC, and the settings that make it work behind a router.

## What DCC is

DCC (Direct Client-to-Client) connects your nexchat straight to another
person's IRC program, with no IRC server in between. It is used to send files
and for direct chats.

> [!WARNING]
> A direct connection shows the other person your IP address, and theirs to
> you. Only use DCC with people you trust with that.

One side has to be reachable from the internet: normally the sender opens a
port and the receiver connects to it. Behind a home router that often fails
until you set it up. See [Behind a router](#behind-a-router).

## Sending a file

Right-click a nick name and choose **Send a File**, or type:

```irc
/dcc send alice
/dcc send alice /home/me/photo.jpg
/send alice
```

With no file name, nexchat asks you to choose one. You can name several files
at once. The offer waits for the other person to accept. If they don't within
180 seconds (`dcc_timeout`), it is given up.

To limit the speed of one send, in bytes per second:

```irc
/dcc send -maxcps=50000 alice /home/me/video.mkv
```

## Receiving a file

When someone offers you a file, nexchat asks whether you want it. Say yes, or
accept it later from the transfers window or with:

```irc
/dcc get alice
/dcc get alice photo.jpg
```

The file is saved in your download folder. What happens on an offer is the
setting `dcc_auto_recv` (**Preferences > Network > File transfers > Auto
accept file offers**):

| `dcc_auto_recv` | What happens |
|---|---|
| 0 | the offer is only listed: accept it yourself |
| 1 (the default) | nexchat asks you |
| 2 | the file is saved without asking |

Even with 2, nexchat asks first when a file offered on a public server points
at an address on your own network.

While it comes in, the file is called `name.size.part`. It gets its own name
when all of it is there. If there is a file of that name already, a number is
added: nothing is ever overwritten.

**Resume.** If a part of the same file is in the download folder, nexchat
continues from where it stopped (`dcc_auto_resume`, on by default).

At most 8 offers from one person wait at a time, and 64 in all. The oldest
make room.

## Where files go

**Preferences > Network > File transfers**:

| Preference | Setting | Notes |
|---|---|---|
| Download files to | `dcc_dir` | at first your Downloads folder |
| Move completed files to | `dcc_completed_dir` | empty at first |
| Put the sender's nick in the file name | `dcc_save_nick` | the file is named `nick.filename` |

Received files are created readable only by you.

## Speed limits

The same page has **Maximum File Transfer Speeds**, in bytes per second:

| Preference | Setting |
|---|---|
| One upload | `dcc_max_send_cps` |
| One download | `dcc_max_get_cps` |
| All uploads combined | `dcc_global_max_send_cps` |
| All downloads combined | `dcc_global_max_get_cps` |

## The transfers window

**Window > File Transfers** lists every send and receive with its status:
Waiting, Connecting, Active, Done, Failed or Aborted. Its buttons are
**Abort**, **Accept**, **Resume** and **Clear**. **Window > Direct Chat**
lists direct chats, with **Abort** and **Accept**.

By default the window opens by itself when a transfer starts. The switches are
under **Open the File Transfers Window**: `gui_autoopen_send` and `gui_autoopen_recv`.
A direct chat opens a tab of its own.

A transfer that moves no data for 60 seconds (`dcc_stall_timeout`) is aborted.
With `dcc_remove` on, finished and failed transfers leave the list by
themselves.

The terminal UI (`nexchat --tui`) has the same File Transfers window, with
Accept, Resume, Abort, Clear and Close. Double-click an offer to accept it.

## Direct chat

A direct chat is a conversation over a DCC connection, without a server
between you.

```irc
/dcc chat alice
```

When someone offers you one, nexchat asks whether to accept. With
`dcc_auto_chat` on, it accepts without asking.

## Behind a router

If the other person never connects, your computer is probably not reachable
from the internet. There are two ways around it.

**Passive mode** turns the connection around: the other side opens the port
and you connect to them. It works when they are reachable and you are not.

```irc
/dcc psend alice /home/me/photo.jpg
/dcc pchat alice
```

`/send` does this by itself when your address is a private one and the IRC
server's is not.

**Open a port.** Tell nexchat which ports to use, and forward those on your
router to this computer. In **Preferences > Network > Network setup > File
Transfers**:

| Preference | Setting | What it is for |
|---|---|---|
| Ask the IRC server for my address | `dcc_ip_from_server` | use it if your computer has a private address such as 192.168.x.x |
| DCC IP address | `dcc_ip` | the address to tell others, if you'd rather type it |
| First DCC listen port, Last DCC listen port | `dcc_port_first`, `dcc_port_last` | leave at zero for the full range |

DCC can also go through a proxy: see **Use proxy for** in
[Security and privacy](security.md). Nobody can connect to you through one, so
your offers are passive then, and you can't accept a passive offer.

## Commands

| Command | What it does |
|---|---|
| `/dcc` or `/dcc list` | shows the DCC list |
| `/dcc send [-maxcps=#] <nick> [file]` | sends a file |
| `/dcc psend [-maxcps=#] <nick> [file]` | sends a file in passive mode |
| `/dcc get <nick> [file]` | accepts an offered file |
| `/dcc chat <nick>` | offers a direct chat |
| `/dcc pchat <nick>` | offers a direct chat in passive mode |
| `/dcc close <send, get or chat> <nick> [file]` | stops a transfer or chat |
| `/send <nick> [<file>]` | sends a file |

```irc
/dcc close send alice photo.jpg
```
