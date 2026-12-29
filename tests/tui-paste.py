#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Pasting in nexchat-tui goes to what's in front, never past an open
window into the channel behind it (several lines would be sent at once).
usage (through tui-smoke.sh): tui-paste.py NEXCHAT_TUI
"""
import importlib.util
import os
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("smoke", os.path.join(HERE, "tui-smoke.py"))
smoke = importlib.util.module_from_spec(spec)
spec.loader.exec_module(smoke)


def main():
    binary = os.path.abspath(sys.argv[1])
    tmp = tempfile.mkdtemp()
    log, portfile = os.path.join(tmp, "server.log"), os.path.join(tmp, "port")
    ircd = subprocess.Popen([sys.executable, os.path.join(HERE, "fake_ircd.py"), "--log", log,
                             "--portfile", portfile, "--demo"])
    for _ in range(50):
        if os.path.exists(portfile) and open(portfile).read().strip():
            break
        time.sleep(0.1)
    port = open(portfile).read().strip()
    cfg = os.path.join(tmp, "cfg")
    os.makedirs(cfg)
    open(os.path.join(cfg, "hexchat.conf"), "w").write("net_throttle = 0\nirc_nick1 = tester\ngui_slist_skip = 1\n")
    os.environ.pop("NO_COLOR", None)
    t = smoke.Tui([binary, "-n", "-d", cfg, f"irc://127.0.0.1:-{port}/#demo"], {"TERM": "xterm-256color"})
    fails = []

    def check(cond, what):
        print(("ok:  " if cond else "FAIL:"), what)
        if not cond:
            fails.append(what)

    def paste(s):
        t.send("\x1b[200~" + s + "\x1b[201~", 0.8)

    def leaked(s):
        return s in open(log).read() or s in t.input_line()

    try:
        check(t.wait_for("a much longer line", 8), "in #demo")
        for item, title in (("File Transfers", "╭─ File Transfers"), ("Mentions", "╭─ Mentions")):
            p = t.find("Window")
            t.click(p[0] + 1, p[1])
            if t.wait_for(item, 3):
                q = t.find(item)
                t.click(q[0] + 1, q[1])
            check(t.wait_for(title, 3), f"{item} is open")
            word = "secret-" + title[3:7].strip().lower()
            paste(f"{word}-1\n{word}-2")
            t.send("\x1b", 0.6)
            check(not leaked(word), f"a paste over {item} isn't sent, nor left in the input")

        # an open menu: nothing to type in either
        p = t.find("Window")
        t.click(p[0] + 1, p[1])
        t.wait_for("File Transfers", 3)
        paste("secret-menu-1\nsecret-menu-2")
        t.send("\x1b", 0.6)
        check(not leaked("secret-menu"), "a paste over a menu isn't sent")

        # Go to (Ctrl-G): the paste is the query
        t.send("\x07", 0.5)
        paste("heid")
        check("heid" in t.text() and "heid" not in t.input_line(), "a paste in Go to is its query")
        t.send("\x1b", 0.6)

        # find (Ctrl-F): what to look for
        t.send("\x06", 0.5)
        paste("morning")
        check("Find: morning" in t.text(), "a paste in the find bar is what it looks for")
        t.send("\x1b", 0.6)

        # and with nothing in front, the input does: only Enter sends
        paste("hello-1\n/hello-2\nhello-3\n")
        check("hello-1↵/hello-2↵hello-3" in t.input_line() and "3 lines: Enter sends them" in t.text(), "several lines wait in the input")
        t.pump(0.6)
        check("hello-1" not in open(log).read(), "and none of them is sent yet")
        t.send("\r", 0.3)
        end = time.time() + 3
        while time.time() < end and "PRIVMSG #demo :hello-3" not in open(log).read():
            t.pump(0.2)
        said = open(log).read()
        check(all(f"PRIVMSG #demo :{x}" in said for x in ("hello-1", "/hello-2", "hello-3")),
              "Enter sends them all, and a later line that begins with / is text")
        # a server that sends our lines back (echo-message): until it has, it says so
        t.send("/recv :srv CAP tester ACK :echo-message\r", 0.5)
        t.send("still going\r", 0.2)
        check(t.wait_for("sending", 3) and "still going" in t.text(), "what the server doesn't have yet is shown as being sent")
        t.send("/recv :tester!t@h PRIVMSG #demo :still going\r", 0.6)
        check("sending" not in t.text() and "still going" in t.text(), "and then as any other line")
        t.send("/recv :srv CAP tester ACK :-echo-message\r", 0.3)
        paste("\n".join(f"many-{i}" for i in range(9)))
        t.send("\r", 0.6)
        check("many-0" not in open(log).read() and "Send these 9 lines" in t.text(), "a long one asks first")
        t.send("\x1b", 0.6)
        check("many-0" not in open(log).read() and "many-0" in t.input_line(), "and no leaves it in the input")
    finally:
        if fails:
            print(t.text())
            print(open(log).read())
        t.stop()
        ircd.kill()
    sys.exit(1 if fails else 0)


main()
