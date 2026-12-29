#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A compiled plugin (tests/plugin-host.c) in nexchat, against fake_ircd --demo:
it calls all of the API and writes what it got to a file; the screen and the
server are looked at here.

    plugin-host.py NEXCHAT_TUI PLUGIN
"""
import os
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from importlib import import_module
smoke = import_module("tui-smoke")


def main():
    binary, plugin = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    tmp = tempfile.mkdtemp()
    log, portfile, out = (os.path.join(tmp, f) for f in ("server.log", "port", "out"))
    ircd = subprocess.Popen([sys.executable, os.path.join(smoke.HERE, "fake_ircd.py"), "--log", log, "--portfile", portfile, "--demo"])
    for _ in range(50):
        if os.path.exists(portfile) and open(portfile).read().strip():
            break
        time.sleep(0.1)
    port = open(portfile).read().strip()
    cfg = os.path.join(tmp, "cfg")
    os.makedirs(cfg)
    t = smoke.Tui([binary, "-n", "-d", cfg, f"irc://127.0.0.1:-{port}/#demo"],
                  {"TERM": "xterm-256color", "PTEST_OUT": out, "NEXCHAT_LIBDIR": tmp})
    fails = []

    def check(cond, what):
        print(("ok:  " if cond else "FAIL:"), what)
        if not cond:
            fails.append(what)

    def enter(line):                       # in one go a long line is taken for a paste
        t.type(line)
        t.type("\r")

    def wrote(s, secs=4):
        end = time.time() + secs
        while time.time() < end:
            if os.path.exists(out) and s in open(out).read():
                return True
            t.pump(0.1)
        return False

    def server_got(s, secs=12):             # it's sent at a pace
        end = time.time() + secs
        while time.time() < end:
            if s in open(log).read():
                return True
            t.pump(0.1)
        return False

    try:
        check(t.wait_for("#demo", 6) and t.wait_for("hexchat.github.io", 6), "in #demo")
        p = t.find("#demo")
        t.click(p[0] + 1, p[1])
        enter(f"/load {plugin} an argument")
        check(t.wait_for("ptest is loaded", 3), "/load, and it prints")
        enter("/ptest one \"two words\" three")
        check(wrote("done"), "its command ran to the end")
        check(t.wait_for("shown as a message", 2) and "eat me" not in t.text(), "emit_print shows, unless it's eaten")
        check("1 plain lines" in t.text(), "printf")
        check(server_got("a command from a plugin"), "commands go to the server")
        check(server_got("MODE #demo +vv alice bob") and server_got("MODE #demo +v erin"), "send_modes, two to a line")
        check(server_got("ticked") and server_got("from the pipe"), "a timer and a descriptor")
        check("to nowhere" not in open(log).read(), "a tab that's gone gets nothing")
        enter("swallow this")
        enter("but not this")
        check(server_got("but not this") and "swallow this" not in open(log).read(), "what's typed can be eaten")
        enter("/recv :eve!e@h PRIVMSG #demo :from the server, eaten")
        enter("/recv :eve!e@h PRIVMSG #demo :from the server, kept")
        enter("/ploop")
        check(t.wait_for("server, kept", 2) and "server, eaten" not in t.text(), "and what the server says")
        check(server_got("/ploop", 0.5) is False and "PLOOP" not in open(log).read(), "a command that runs itself ends")
        enter("/help ptest")
        check(t.wait_for("Usage: /ptest, to test", 2), "/help knows it")
        enter(f"/load {plugin}")
        check(t.wait_for("loaded already", 2), "once is enough")
        enter("/unload ptest")
        check(wrote("unloaded"), "/unload")
        enter("/ptest")
        t.pump(0.5)
        check(t.alive, "and it's still there")
        text = open(out).read()
        check("Open Context plugintab" in text and "Close Context plugintab" in text, "it heard of the tab")
        for line in text.splitlines():
            if line.startswith("FAIL"):
                fails.append(line)
                print(line)
        check(text.count("\nok ") > 60, f"{text.count(chr(10) + 'ok ')} checks inside")
    finally:
        t.stop()
        ircd.kill()
    if fails:
        print(t.text())
        print(open(out).read() if os.path.exists(out) else "no file from the plugin")
        print("".join(open(log).readlines()[-25:]))
    print(f"{len(fails)} failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
