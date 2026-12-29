#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Nothing a stranger sends reaches the terminal as something it obeys: nicks,
topics and messages with escape sequences in them (a clipboard write, a
title), in the chat, the tree, the user list, notifications and the title.

    tui-hostile.py NEXCHAT_TUI
"""
import os
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from importlib import import_module
smoke = import_module("tui-smoke")

ESC, C1 = "\x1b]52;c;UFdO\x07", "\u009d52;c;UFdO\u009c"
SCRIPT = "".join(line + "\n" for line in (
    f":evil{ESC}!e@h PRIVMSG {{nick}} :tester, hello {ESC}",
    f":sly{C1}!s@h PRIVMSG {{nick}} :tester, hello {C1}",
    f":evil{ESC}!e@h PRIVMSG #t :tester: in the channel {ESC} {C1}",
    f":evil{ESC}!e@h JOIN #t",
    f":evil{ESC}!e@h TOPIC #t :a topic {ESC} {C1}",
    f":evil{ESC}!e@h NOTICE {{nick}} :{ESC}",
    f":irc.test 372 {{nick}} :- {ESC} {C1}",
    f":evil{ESC}!e@h KICK #t bob{ESC} :{ESC}",
))


def main():
    tmp = tempfile.mkdtemp()
    script, portfile, cfg = (os.path.join(tmp, n) for n in ("script", "port", "cfg"))
    open(script, "w", newline="").write(SCRIPT)
    os.makedirs(cfg)
    open(os.path.join(cfg, "hexchat.conf"), "w").write(
        "net_throttle = 0\nirc_nick1 = tester\ngui_slist_skip = 1\ngui_autoopen_dialog = 1\ninput_balloon_priv = 1\ninput_balloon_hilight = 1\n")
    ircd = subprocess.Popen([sys.executable, os.path.join(smoke.HERE, "fake_ircd.py"), "--log", os.path.join(tmp, "log"),
                             "--portfile", portfile, "--script", script])
    end = time.time() + 5
    while time.time() < end and not (os.path.exists(portfile) and open(portfile).read().strip()):
        time.sleep(0.05)
    t = smoke.Tui([os.path.abspath(sys.argv[1]), "-n", "-d", cfg, f"irc://127.0.0.1:-{open(portfile).read().strip()}/#t"],
                  {"TERM": "foot", "COLORTERM": "truecolor"})   # foot: notifications go out as OSC 777
    raw = bytearray()
    feed = t.stream.feed
    t.stream.feed = lambda data: (raw.extend(data), feed(data))

    came = t.wait_for("in the channel", 15)
    for n in "23456":        # every tab: its name goes into the title
        t.send("\x1b" + n, 0.5)
    t.stop()
    ircd.kill()

    titles = re.findall(rb"\x1b\]0;([^\x07\x1b]*)\x07", bytes(raw))
    checks = {
        "the messages came": came,
        "their tabs were opened": any(b"evil" in x for x in titles) and any(b"sly" in x for x in titles),
        "no escape sequence of theirs": b"\x1b]52;c;UFdO" not in raw,
        "none as a C1 character": "\u009d".encode() not in raw,
    }
    for what, good in checks.items():
        print("ok:  " if good else "FAIL:", what)
    if not checks["their tabs were opened"]:
        print(titles)
    return 0 if all(checks.values()) else 1


sys.exit(main())
