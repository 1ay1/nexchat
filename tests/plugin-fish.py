#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""FiSHLiM in nexchat, against fake_ircd --demo with echo-message: nothing goes
out in the clear, nobody's key is replaced by who has no business with it, and
each message is shown once.

    plugin-fish.py NEXCHAT_TUI FISHLIM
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
    binary, plugin = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    tmp = tempfile.mkdtemp()
    log, portfile = (os.path.join(tmp, f) for f in ("server.log", "port"))
    ircd = subprocess.Popen([sys.executable, os.path.join(smoke.HERE, "fake_ircd.py"), "--log", log, "--portfile", portfile, "--demo",
                             "--caps", "message-tags server-time batch echo-message"])
    for _ in range(50):
        if os.path.exists(portfile) and open(portfile).read().strip():
            break
        time.sleep(0.1)
    port = open(portfile).read().strip()
    cfg = os.path.join(tmp, "cfg")
    os.makedirs(cfg)
    t = smoke.Tui([binary, "-n", "-d", cfg, f"irc://127.0.0.1:-{port}/#demo"], {"TERM": "xterm-256color", "NEXCHAT_LIBDIR": tmp})
    fails = []

    def check(cond, what):
        print(("ok:  " if cond else "FAIL:"), what)
        if not cond:
            fails.append(what)

    def enter(line):
        t.type(line)
        t.type("\r")

    def server_got(s, secs=12):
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
        enter(f"/load {plugin}")
        check(t.wait_for("plugin loaded", 3), "/load")
        enter("/setkey #demo cbc:sesame")
        check(t.wait_for("Stored key for #demo", 3), "/setkey")

        enter("walrus at dawn")
        check(server_got("PRIVMSG #demo :+OK "), "what's typed goes out encrypted")
        t.pump(1)
        check(t.text().count("walrus at dawn") == 1, "and is shown once, though the server sends it back")
        enter("/me hums quietly")
        check(server_got("ACTION +OK "), "/me too")
        t.pump(1)
        check(t.text().count("hums quietly") == 1, "once")

        # in someone else's name; and again, from history
        sent = re.search(r"PRIVMSG #demo :(\+OK \S+)", open(log).read()).group(1)
        enter(f"/recv @msgid=zz :bob!b@h PRIVMSG #demo :{sent}")
        t.pump(0.5)
        check(t.text().count("walrus at dawn") == 2, "what others say is decrypted")
        enter("/recv :fake BATCH +h chathistory #demo")
        enter(f"/recv @batch=h;msgid=zz :bob!b@h PRIVMSG #demo :{sent}")
        enter("/recv :fake BATCH -h")
        t.pump(0.5)
        check(t.text().count("walrus at dawn") == 2, "history is still history when it's decrypted")

        nick = re.search(r"^NICK :?(\S+)", open(log).read(), re.M).group(1)
        key = "A" * 181
        enter(f"/recv :#demo!x@h NOTICE {nick} :DH1080_INIT {key} CBC")
        enter(f"/recv :bob!b@h NOTICE #demo :DH1080_INIT {key} CBC")
        t.pump(1.5)
        check("DH1080_FINISH" not in open(log).read(), "no new key for a channel, or by way of one")
        enter(f"/recv :bob!b@h NOTICE {nick} :DH1080_INIT {key} CBC")
        check(server_got("NOTICE bob :DH1080_FINISH "), "a person gets an answer")

        with open(os.path.join(cfg, "addon_fishlim.conf"), "w") as f:
            f.write("[#demo]\nkey=+OK !\n")
        enter("nobody may read this")
        check(t.wait_for("not sent", 3), "a key that can't be used: it says so")
        os.remove(os.path.join(cfg, "addon_fishlim.conf"))
        enter("in the open again")
        check(server_got("PRIVMSG #demo :in the open again"), "without a key it's plain")
        text = open(log).read()
        check("nobody may read" not in text and "walrus" not in text and "hums" not in text, "nothing went out in the clear")
        check(t.alive, "and it's still there")
    finally:
        t.stop()
        ircd.kill()
    if fails:
        print(t.text())
        print("".join(open(log).readlines()[-25:]))
    print(f"{len(fails)} failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
