# Logs, scrollback and search

Where nexchat keeps scrollback and logs, how to name, search, save and clear them, and how timestamps work.

## Scrollback and logs are two things

nexchat writes what is said to disk in two ways. Both are on by default.

| | Scrollback | Logs |
|---|---|---|
| What it is for | replayed in a tab when you open it again | text files you keep and read yourself |
| Where | `scrollback/<network>/<channel>.txt` | `logs/`, named by the log mask |
| How much | the last lines only | everything, added to the end |
| Setting | `text_replay` | `irc_logging` |

Both folders are in your config folder: `~/.config/nexchat` on Linux, BSD and
macOS, `%APPDATA%\nexchat` on Windows.

## Scrollback

In **Preferences > Chatting > Logging**:

| Preference | Setting | Default |
|---|---|---|
| Start with the last conversation shown | `text_replay` | on |
| Scrollback lines | `text_max_lines` | 5000 |

With `text_replay` off, nexchat neither saves nor replays scrollback. A
scrollback file is never longer than 32000 lines.

Colors in replayed lines are removed by default. **Preferences > Interface >
Colors > Color Stripping > Scrollback** (`text_stripcolor_replay`) changes
that.

## Logs

**Preferences > Chatting > Logging > Keep logs of conversations**
(`irc_logging`) turns logs on or off for everything. To set one channel apart
from the rest, use `/chanopt` with the variable `text_logging` in that tab.

Each time a log is opened, a line starting `**** BEGIN LOGGING AT` is added.
Logs record every join and part, also when the tab groups them into one line.
History fetched from a server or bouncer is not logged a second time.

> [!NOTE]
> Logs are plain text, and other accounts on the computer can read the files.
> More in [Security and privacy](security.md).

### Naming log files

**Log filename** (`irc_logmask`) is the pattern for a log's path inside
`logs`. At first it is `%n/%c.log`: a folder for each network and a file for
each channel or person.

| Token | Stands for |
|---|---|
| `%n` | the network |
| `%c` | the channel, or the nick in a private chat |
| `%s` | the server |

Date codes from `strftime` work too, so a log can be split by time. Names are
written in lower case, and folders are made as needed.

```irc
/set irc_logmask %n/%Y-%m/%c.log
```

## Timestamps

Time formats use `strftime` codes: `%H` is the hour, `%M` the minute, `%S` the
second, `%b` the month's name, `%d` the day.

| | Preference | Setting | Default format |
|---|---|---|---|
| On screen | Interface > Appearance > Enable timestamps | `stamp_text`, `stamp_text_format` | `%H:%M ` |
| In logs | Chatting > Logging > Write the time in logs | `stamp_log`, `stamp_log_format` | `%b %d %H:%M:%S ` |

Where the server sends the time of each message, that time is shown. See
server time in [IRCv3 and modern IRC](ircv3.md).

## Finding text

<kbd>Ctrl</kbd>+<kbd>F</kbd> (**Window > Search > Search Text...**) searches
the tab you are in. It counts what it found and highlights all of it as you
type. <kbd>Return</kbd> goes to the older match,
<kbd>Shift</kbd>+<kbd>Return</kbd> to the newer.

`/lastlog` searches by command and prints the matching lines:

```irc
/lastlog word
/lastlog -a word
/lastlog -l word
```

| Flag | What it does |
|---|---|
| `-a` | search every open window, not just this one |
| `-l` | search your saved logs |
| `-s` | search a bouncer's history (soju), also from while nexchat was closed |
| `-m` | match upper and lower case exactly |
| `-r` | the text is a regular expression |
| `-h` | highlight what was found |

`-s` is explained in [the bouncer manual](bouncer.md).

## Catching up

`/catchup` sums up what was said in all your tabs since you last looked at
them, in a tab of its own:

- **To you**, first: private messages, lines with your name in them, and
  replies to you.
- Then each tab, the busiest first: who talked most, the words several people
  kept using, and the messages with a link or with reactions. A tab with five
  messages or fewer shows them all.

The tab you typed it in counts from when you last left it, so you can go to a
busy channel first and type it there. What your bouncer or server replays from
while you were away counts too. Lines from people you ignore don't, and
nexchat keeps the last 3000 of each tab.

nexchat works it out by counting, on your computer. Nothing is sent anywhere.
The words it leaves out as too common are English ones.

## The marker line

A red line marks where you stopped reading (`text_show_marker`, on by
default). **Window > Reset Marker Line** moves it to the end, and **Window >
Move to Marker Line** scrolls to it.

## Saving and clearing a tab

**Window > Save Text...** writes the text of the tab to a file you choose, as
plain text with timestamps. The suggested name is the tab's name with `.txt`.

**Window > Clear Text** empties the tab. By command:

| Command | What it does |
|---|---|
| `/clear` | clears this tab |
| `/clear ALL` | clears every tab |
| `/clear -50` | removes only the last 50 lines |
| `/clear HISTORY` | forgets what you typed (the <kbd>Up</kbd> arrow history) |

## The URL grabber

nexchat collects the links that go by. **Window > URL Grabber** lists them.
In **Preferences > Chatting > Logging > URLs**:

| Preference | Setting | Default |
|---|---|---|
| Collect links | `url_grabber` | on |
| Links to keep | `url_grabber_limit` | 100 (0 means no limit) |
| Keep a log of links | `url_logging` | off |

`/url <url>` opens a link in your browser.
