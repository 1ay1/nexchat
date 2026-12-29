#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The core hooks the TUI used to stub out, against fake_ircd --demo:

  * joins/parts in a row fold into one line (irc_group_joinpart)
  * /lastlog fills (lastlog) and goes there; -r takes a regex
  * /settext and /setcursor reach the input line (scripts use these)
  * /MENU items show in the menu bar and run their command
  * highlights and private messages become OSC 9 notifications
  * replies: Alt-R / /reply pick a message, the bar on the input, Enter
    sends it with +draft/reply
  * reactions; a bot's messages marked; a display name in the user list
  * Alt+Enter: a message of several lines; Alt-J: to the marker line

    tui-hooks.py NEXCHAT_TUI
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


def main():
    binary = os.path.abspath(sys.argv[1])
    tmp = tempfile.mkdtemp()
    log, portfile = os.path.join(tmp, "server.log"), os.path.join(tmp, "port")
    script = os.path.join(tmp, "script.irc")
    open(script, "w").write(
        ":a1!u@h JOIN #demo\n:a2!u@h JOIN #demo\n:a3!u@h JOIN #demo\n"
        ":frank!f@example.org PART #demo :gone\n:a2!u@h QUIT :bye\n"
        ":mallory!m@example.org PRIVMSG {nick} :psst private\n"
        "@msgid=m1 :alice!a@example.org PRIVMSG #demo :the first question\n"
        "@msgid=m2 :bob!b@example.org PRIVMSG #demo :a second thought\n")
    ircd = subprocess.Popen([sys.executable, os.path.join(smoke.HERE, "fake_ircd.py"), "--log", log,
                             "--portfile", portfile, "--demo", "--script", script,
                             "--caps", "message-tags"])
    for _ in range(50):
        if os.path.exists(portfile) and open(portfile).read().strip():
            break
        time.sleep(0.1)
    port = open(portfile).read().strip()
    cfg = os.path.join(tmp, "cfg")
    os.makedirs(cfg)
    open(os.path.join(cfg, "hexchat.conf"), "w").write(
        "net_throttle = 0\nirc_nick1 = tester\ngui_slist_skip = 1\nirc_group_joinpart = 1\n"
        "input_balloon_hilight = 1\ninput_balloon_priv = 1\ngui_focus_omitalerts = 0\ngui_replies = 1\n"
        "gui_multiline = 1\n")
    os.environ.pop("NO_COLOR", None)
    # a plain terminal: no tmux passthrough (pyte can't parse it), OSC 9
    for k in ("TMUX", "VTE_VERSION", "TERM_PROGRAM"):
        os.environ.pop(k, None)
    t = smoke.Tui([binary, "-n", "-d", cfg, f"irc://127.0.0.1:-{port}/#demo"], {"TERM": "xterm-256color"})
    raw = []
    feed = t.stream.feed

    def rec(d):
        raw.append(d)
        feed(d)
    t.stream.feed = rec
    fails = []

    def check(cond, what):
        print(("ok:  " if cond else "FAIL:"), what)
        if not cond:
            fails.append(what)

    def run(cmd):
        t.type(cmd, 0.3)
        t.send(b"\r", 0.6)

    try:
        t.pump(2.0)
        check(t.wait_for("#demo", 5), "in #demo")
        check(t.wait_for("a1, a3 joined", 5), "joins fold into one line, a2 (came and went) dropped")
        check("frank left" in t.text(), "...with the part on it")
        check(t.text().count("a1") <= 2, "a1 isn't on a line of its own")

        # notifications (OSC 9 under a plain TERM)
        out = b"".join(raw).decode("utf-8", "replace")
        check(re.search(r"\x1b\]9;Highlighted message from: bob", out) is not None, "a highlight notifies (OSC 9)")
        check(re.search(r"\x1b\]9;Private message from: mallory[^\x1b]*psst private", out) is not None,
              "a private message notifies")
        # the demo's URL is an OSC 8 link, closed after it
        check("\x1b]8;;https://hexchat.github.io\x1b\\" in out, "a URL is an OSC 8 link")
        check(out.count("\x1b]8;;https://hexchat.github.io\x1b\\") <= out.count("\x1b]8;;\x1b\\"),
              "every link is closed")

        # /lastlog
        run("/lastlog green")
        check(t.wait_for("Message (lastlog)", 3), "/lastlog goes to (lastlog)")
        check(t.wait_for("red green blue", 3), "with the line that matched")
        check("morning everyone" not in t.text(), "and not the others")
        run("/lastlog -r morn[a-z]+g\\b")
        check(t.wait_for("morning everyone", 3), "-r: a regex")
        run("/lastlog -r (")
        check(t.wait_for("missing", 3) or t.wait_for("parenthes", 1), "a bad regex says why")
        t.send(b"\x07", 0.3)
        t.type("#demo", 0.3)
        t.send(b"\r", 0.5)
        check(t.wait_for("Message #demo", 3), "back in #demo")

        # the input line from scripts
        run("/settext héllo wörld")
        end = time.time() + 3
        while "héllo wörld" not in t.input_line() and time.time() < end:
            t.pump(0.2)
        check("héllo wörld" in t.input_line(), "/settext fills the input line")
        t.send(b"\r", 0.4)   # sent: the line is empty again
        # typing a command replaces the line: all three run later, from timers.
        # Long enough that none fires while another is being typed (a slow
        # runner types slowly too); the last says the cursor has been set
        run("/timer 8 settext abcdef")
        run("/timer 10 setcursor 2")
        run("/timer 10 echo CURSOR-IS-SET")
        end = time.time() + 20
        while "abcdef" not in t.input_line() and time.time() < end:
            t.pump(0.2)
        check(t.wait_for("CURSOR-IS-SET", 20), "timers run in the order they're due")
        t.type("X", 0.3)
        end = time.time() + 3
        while "X" not in t.input_line() and time.time() < end:
            t.pump(0.2)
        check("abXcdef" in t.input_line(), f"/setcursor counts characters ({t.input_line().strip()!r})")
        t.send(b"\r", 0.4)

        # /MENU
        run('/menu add "Tools"')
        run('/menu add "Tools/Say it" "echo MENU-RAN"')
        check(t.wait_for(" Tools ", 2), "a /MENU top level shows in the bar")
        p = t.find(" Tools ")
        t.click(p[0] + 2, p[1])
        check(t.wait_for("Say it", 2), "with its item")
        q = t.find("Say it")
        t.click(q[0] + 1, q[1])
        check(t.wait_for("MENU-RAN", 3), "clicking it runs its command")
        run('/menu del "Tools"')
        for _ in range(10):
            if " Tools " not in t.text().splitlines()[0]:
                break
            t.pump(0.2)
        check(" Tools " not in t.text().splitlines()[0], "/menu del takes it away")

        # replies: Alt-R picks a recent message, the bar says who, Esc drops
        # it, Enter sends with +draft/reply
        t.send(b"\x1br", 0.5)
        check(t.wait_for("Reply to", 2), "Alt-R: the reply picker")
        check("bob: a second thought" in t.text(), "newest first, with who said it")
        t.type("first", 0.3)
        t.send(b"\r", 0.5)
        check(t.wait_for("↳ alice: the first question", 3), "the bar on the input says who")
        t.send(b"\x1b", 0.4)
        check(t.wait_until(lambda: "↳" not in t.text(), 3), "Esc: not replying any more")
        run("/reply alice")
        check(t.wait_for("↳ alice: the first question", 3), "/reply alice: her last message")
        run("sure thing")
        check(t.wait_until(lambda: "@+draft/reply=m1 PRIVMSG #demo :sure thing" in open(log).read(), 3), "Enter sends it as a reply")
        check(t.wait_until(lambda: "↳" not in t.text(), 3), "and the bar goes")

        # reactions: after the message they're for, with who; /react sends ours
        run("/recv @+draft/react=+1;+draft/reply=m2 :alice!a@example.org TAGMSG #demo")
        check(t.wait_for("a second thought   +1 alice", 3), "a reaction shows after its message, with who")
        run("/recv @+draft/react=+1;+draft/reply=m2 :carol!c@example.org TAGMSG #demo")
        check(t.wait_for("+1 alice, carol", 3), "a second person's joins it")
        run("/react bob tada")
        sent = open(log).read()
        check("@+draft/react=\U0001F389;+draft/reply=m2 TAGMSG #demo" in sent, "/react bob tada: the emoji, on his last message")
        t.pump(0.5)
        check(re.search(r"\+1 alice, carol\s+\S+\s+tester", t.text()) is not None and "reacted" not in t.text(),
              "ours is on the line too, not a line of its own")
        # Alt-E: which message, then which emoji
        t.send(b"\x1be", 0.4)
        check("React to" in t.text(), "Alt-E: the messages there are to react to")
        t.send(b"\r", 0.4)
        check("React with" in t.text() and "Thumbs up" in t.text(), "Enter on one: what to put on it")
        t.send(b"\r", 0.6)
        sent = open(log).read()
        check(re.search("@\\+draft/react=\U0001F44D;\\+draft/reply=\\S+ TAGMSG #demo", sent) is not None and "React with" not in t.text(),
              "Enter on an emoji puts it there")

        # a bot says so next to what it says, and its line is still its own
        run("/recv @bot;msgid=b1 :erin!e@example.org PRIVMSG #demo :beep, build 42 passed")
        check(t.wait_for("beep, build 42 passed", 3) and re.search(r"erin bot\b.*beep, build 42 passed", t.text()) is not None,
              "a bot's message has \"bot\" after its name")
        run("/recv @+draft/react=+1;+draft/reply=b1 :alice!a@example.org TAGMSG #demo")
        check(t.wait_for("build 42 passed   +1 alice", 3), "and a reaction still finds it")
        # the name someone gave themselves follows the nick in the user list (draft/metadata-2)
        run("/recv :fake METADATA carol display-name * :Caz")
        check(t.wait_for("carol Caz", 3), "a display name follows the nick in the user list")
        run("/recv :fake METADATA carol display-name * :")
        t.pump(0.5)
        check("carol Caz" not in t.text(), "and goes when it's taken back")

        # several lines in one message (gui_multiline): Alt+Enter, shown ↵
        t.type("line one", 0.2)
        t.send(b"\x1b\r", 0.3)
        t.type("line two", 0.2)
        check("line one↵line two" in t.input_line(), "Alt+Enter: a new line in the message")
        t.send(b"\r", 0.6)
        sent = open(log).read()
        check("PRIVMSG #demo :line one" in sent and "PRIVMSG #demo :line two" in sent, "sent as its lines")

        # Alt-J: to the marker line (back from (lastlog), what came since is new)
        for _ in range(4):
            t.send(b"\x1b[5~", 0.2)   # PgUp, away from it
        t.send(b"\x1bj", 0.4)
        check("─ new ─" in t.text() or "nothing unread" in t.status_line(), "Alt-J: to the marker line")
    finally:
        screen = t.text()
        t.stop()
        ircd.terminate()

    if fails:
        print("--- screen\n" + screen)
        sys.exit(1)
    print("tui-hooks: ok")


if __name__ == "__main__":
    main()
