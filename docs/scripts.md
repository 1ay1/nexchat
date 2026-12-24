# Scripts and plugins

How to load plugins and scripts in nexchat, and how scripts written for HexChat keep working.

## Plugins and scripts

A plugin is a compiled library that adds something to nexchat. A script does
the same, but is a text file in a scripting language, run by the plugin for
that language. Scripts can be written in Python, Perl and Lua. Plugins are
written in C.

Both use the same programming interface (API): the commands, events and
settings of nexchat that a plugin or script can reach.

## Languages

Each language is a plugin of its own, and a package can be built without it.
This is what each package is built with:

| Language | File endings | Linux (Arch package) | Flatpak | macOS app | Windows |
|---|---|---|---|---|---|
| Python 3 | `.py` | yes | yes | no | yes |
| Lua | `.lua`, `.luac` | yes (LuaJIT) | yes (Lua 5.3) | no | yes (LuaJIT) |
| Perl | `.pl` | yes | no | no | no |
| C (compiled plugins) | `.so`, `.dylib` on macOS, `.dll` on Windows | yes | yes | yes | yes |

On Arch the interpreters are optional dependencies of the package. Install
`python` and `python-cffi` for Python scripts, `luajit` for Lua scripts and
`perl` for Perl scripts.

When you build nexchat yourself, all three are on. `-Dwith-python=false`,
`-Dwith-lua=false` and `-Dwith-perl=false` leave one out. See
[Building](building.md).

If `/load` answers `Unknown file type`, the plugin for that language is not
loaded.

## Where to put them

Put plugins and scripts in the `addons` folder in your config folder:

| System | Folder |
|---|---|
| Linux, BSD, macOS | `~/.config/nexchat/addons` |
| Windows | `%APPDATA%\nexchat\addons` |

If you used HexChat, the first start of nexchat copied its folder, scripts in
`addons` included. See [Coming from HexChat](coming-from-hexchat.md).

nexchat looks for its own bundled plugins in the folder named by the
environment variable `NEXCHAT_LIBDIR` (or `HEXCHAT_LIBDIR`) when it is set.

### Loaded at start

When nexchat starts, it loads its bundled plugins and then every compiled
plugin in `addons` (`.so`, `.dylib` or `.dll`). Each language plugin then
loads its own scripts from `addons`: files ending in `.py`, in `.lua` or
`.luac`, and in `.pl`.

A plugin that fails prints `AutoLoad failed for:` with the file and the
reason. To keep a script that does not start by itself, put it in another
folder and load it by hand.

> [!NOTE]
> **Window > Plugins and Scripts** shows what got loaded. A bundled plugin
> that is not in the list can be loaded with `/load` and its full path.

## Loading and unloading

From the menus: **Load Plugin or Script...** asks for a file, and **Window >
Plugins and Scripts** is the window for what is loaded.

By command:

| Command | What it does |
|---|---|
| `/load [-e] <file>` | loads a plugin or script |
| `/unload <name>` | unloads it |
| `/reload <name>` | reloads it, for example after you edited a script |

```irc
/load ~/.config/nexchat/addons/hello.py
/load hello.py
/reload hello.py
/unload hello.py
```

`<file>` is a file name or a path, and its ending decides which plugin loads
it. A name with no folder is looked for in `addons`. `~` stands for your home
folder. Perl is the exception: give a Perl script its path, because a bare
name is not looked for in `addons`.

`<name>` is the file name of what you loaded, as in the examples. A compiled
plugin can also be given by the name it registered, without a file ending.

`/load -e <file>` is something else: it runs each line of a text file as a
command.

## Commands of each language

Each language plugin adds a command of its own. `/load`, `/unload` and
`/reload` do the same for a file with the right ending.

Python, `/py`:

| Command | What it does |
|---|---|
| `/py load <filename>` | loads a script |
| `/py unload <filename or name>` | unloads it, by file name or by its `__module_name__` |
| `/py reload <filename or name>` | reloads it |
| `/py list` | lists the loaded scripts |
| `/py exec <command>` | runs one line of Python |
| `/py console` | opens a tab named `>>python<<`: what you type there is run as Python |
| `/py about` | shows the version of the Python plugin |

Lua, `/lua` (write the second word in lower case):

| Command | What it does |
|---|---|
| `/lua load <filename>` | loads a script |
| `/lua unload <filename>` | unloads it |
| `/lua reload <filename>` | reloads it |
| `/lua list` | lists the loaded scripts |
| `/lua exec <code>` | runs Lua code |
| `/lua inject <filename> <code>` | runs Lua code inside a loaded script |
| `/lua reset` | starts the interpreter of `exec` and the console again |
| `/lua console` | opens a tab named `>>lua<<`: what you type there is run as Lua |

Perl:

| Command | What it does |
|---|---|
| `/pl <perl code>` | runs Perl code |
| `/pl_reload <filename.pl>` | reloads a script |
| `/unloadall` | unloads all Perl scripts |
| `/reloadall` | reloads all Perl scripts |

## The HexChat API, under both names

The API is HexChat's, unchanged. Scripts and plugins written for HexChat run
as they are, and each name has a nexchat twin that is the same thing:

| Language | HexChat name | nexchat name |
|---|---|---|
| Python | `import hexchat` | `import nexchat` |
| Perl | `HexChat::` (and `Xchat::`) | `Nexchat::` |
| Lua | the `hexchat` table | the `nexchat` table |
| C | `hexchat-plugin.h` | `nexchat-plugin.h` |

Compiled plugins built for HexChat 2.16 load as they are.

To build a C plugin, `pkg-config` gives the compiler flags:

```sh
pkg-config --cflags nexchat-plugin
```

`pkg-config hexchat-plugin` works too, unless your package was built with
`-Dinstall-hexchat-compat=false`. The Arch package is, so that it can sit next
to HexChat.

## Writing your own

Because the API is unchanged, the HexChat scripting documentation applies to
nexchat as it stands:

- [Python interface](https://hexchat.readthedocs.org/en/latest/script_python.html)
- [Perl interface](https://hexchat.readthedocs.org/en/latest/script_perl.html)
- [Lua interface](https://hexchat.readthedocs.org/en/latest/script_lua.html)
- [Plugin interface for C](https://hexchat.readthedocs.org/en/latest/plugins.html)

> [!TIP]
> Keep `import hexchat` in a script you want to share: it then runs in both
> HexChat and nexchat.

The three scripts below do the same thing. Each one registers itself and adds
a command, `/hello`, that prints one line. Save one in `addons`, load it, and
type `/hello`.

### Python

Save as `hello.py`. A Python script must set `__module_name__`. The version
and the description are optional.

```python
__module_name__ = "hello"
__module_version__ = "1.0"
__module_description__ = "Adds /hello"

import hexchat

def hello(word, word_eol, userdata):
    hexchat.prnt("Hello from Python")
    return hexchat.EAT_ALL

hexchat.hook_command("hello", hello, help="Usage: /hello")
```

```irc
/load hello.py
/hello
```

### Lua

Save as `hello.lua`. `hexchat.register` takes a name, a version and a
description.

```lua
hexchat.register("hello", "1.0", "Adds /hello")

hexchat.hook_command("hello", function(word, word_eol)
    hexchat.print("Hello from Lua")
    return hexchat.EAT_ALL
end, "Usage: /hello")
```

```irc
/load hello.lua
/hello
```

### Perl

Save as `hello.pl`.

```perl
use strict;
use warnings;

HexChat::register("hello", "1.0", "Adds /hello");

HexChat::hook_command("hello", sub {
    HexChat::print("Hello from Perl");
    return HexChat::EAT_ALL;
});
```

```irc
/load ~/.config/nexchat/addons/hello.pl
/hello
```

In all three, returning `EAT_ALL` tells nexchat that the command is dealt
with, so nothing else handles `/hello`.

### C plugins

The header is `hexchat-plugin.h`. `nexchat-plugin.h` includes it and adds
`NEXCHAT_` names for the constants and `nexchat_` names for the types. The
functions keep their `hexchat_` names in both.

nexchat calls one function when it loads the plugin, and the plugin must
export it under this name:

```c
int hexchat_plugin_init (hexchat_plugin *plugin_handle, char **name,
                         char **description, char **version, char *arg);
```

It fills in the name, the description and the version, and returns 1 to stay
loaded. If it returns 0, nexchat closes the plugin. A plugin without it is
refused with `No hexchat_plugin_init symbol`. `hexchat_plugin_deinit` is
optional and is called when the plugin is unloaded.

## Bundled plugins

These come with nexchat and are loaded at start when the package has them.

| Plugin | Built on | Commands | What it does |
|---|---|---|---|
| `checksum` | all systems | none | Prints the SHA-256 checksum of a file you received over DCC. When you offer a file, it sends that file's checksum as a message |
| `exec` | Windows only | `/exec [-o] <command>` | Runs a command with `cmd.exe` and shows what it prints. With `-o` the output is sent to the channel |
| `fishlim` | all systems | `/setkey`, `/delkey`, `/keyx`, `/topic+`, `/notice+`, `/msg+` | FiSH encryption of messages. See [FiSH encryption](security.md#fish-encryption) |
| `lua` | all systems | `/lua` | Runs Lua scripts |
| `perl` | all systems | `/pl`, `/pl_reload`, `/unloadall`, `/reloadall` | Runs Perl scripts |
| `python` | all systems | `/py` | Runs Python scripts |
| `sysinfo` | all systems | `/sysinfo [-e\|-o] [<item>]`, `/sysinfo set <variable> [<value>]` | Shows details about your computer |
| `winamp` | Windows only | `/winamp [PAUSE\|PLAY\|STOP\|NEXT\|PREV\|START]` | Controls Winamp, or shows what it is playing |

"All systems" means the plugin can be built everywhere. Which script plugins
a package has is in [Languages](#languages).

For `/sysinfo`, `<item>` is one of `client`, `os`, `cpu`, `memory`,
`storage`, `vga`, `sound`, `ethernet` and `uptime`. Without an item it shows a
summary. The variables of `/sysinfo set` are `announce` and `hide_<item>`, for
example `hide_os`. Without a value it shows the current setting.

> [!WARNING]
> In a channel or a private chat, `/sysinfo` says the result to the others,
> because `announce` is on at first. `/sysinfo -e` shows it only to you, and
> `/sysinfo -o` always sends it.
