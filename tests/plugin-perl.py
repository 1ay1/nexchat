#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""tests/plugin-perl.pl in nexchat, against fake_ircd --demo.

    plugin-perl.py NEXCHAT_TUI PERL_PLUGIN
"""
import os
import shutil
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
    cfg, lib = os.path.join(tmp, "cfg"), os.path.join(tmp, "lib")
    os.makedirs(os.path.join(cfg, "addons"))
    os.makedirs(lib)
    shutil.copy(plugin, os.path.join(lib, "perl.so"))
    script = os.path.join(cfg, "addons", "ptest.pl")
    shutil.copy(os.path.join(smoke.HERE, "plugin-perl.pl"), script)
    with open(os.path.join(cfg, "servlist.conf"), "w") as f:
        f.write("v=1\n\nN=Tést\nF=8\nS=irc.example.org/6697\nJ=#a\nJ=#b,key\n\n")
    with open(os.path.join(tmp, "bad.pl"), "w") as f:
        f.write("HexChat::register('bad', 1);\nthis is not (perl\n")
    t = smoke.Tui([binary, "-a", "-d", cfg, f"irc://127.0.0.1:-{port}/#demo"],
                  {"TERM": "xterm-256color", "PTEST_OUT": out, "NEXCHAT_LIBDIR": lib})
    fails = []

    def check(cond, what):
        print(("ok:  " if cond else "FAIL:"), what)
        if not cond:
            fails.append(what)

    def has(path, s, secs=12):
        end = time.time() + secs
        while time.time() < end:
            if os.path.exists(path) and s in open(path, encoding="utf-8", errors="replace").read():
                return True
            t.pump(0.1)
        return False

    def enter(line):
        t.type(line)
        t.type("\r")

    try:
        check(t.wait_for("#demo", 8) and t.wait_for("hexchat.github.io", 8), "in #demo")
        check(has(out, "register"), "the script in addons/ is loaded")
        p = t.find("#demo")
        t.click(p[0] + 1, p[1])
        enter("/ptest a b c")
        check(has(out, "done"), "/ptest ran to the end")
        check(has(out, "timer over") and has(out, "unhooked by itself") and has(out, "fd flags"), "timers and descriptors")
        text = t.text()
        for s in ("one line", "two parts", "k=007", "second", "emitted é", "half a line", "careful"):
            check(s in text, f"on screen: {s}")
        check(has(log, "PRIVMSG #demo :from perl ☺") and has(log, "PRIVMSG #demo :formatted"), "said")
        check(has(log, "MODE #demo +vv alice bob") and has(log, "MODE #demo +v carol"), "send_modes")
        enter("/recv :eve!e@h PRIVMSG #demo :swallow me")
        enter("/recv :eve!e@h PRIVMSG #demo :not from the server")
        enter("/recv :eve!e@h PRIVMSG #demo :but this")
        check(t.wait_for("but this", 3) and not [l for l in t.text().splitlines() if "eve" in l and ("swallow" in l or "not from" in l)],
              "print and server hooks eat")
        enter("/pinner")
        check(t.wait_for("from an inner package", 3), "a hook by name, from an inner package")
        enter("/pdie")
        check(t.wait_for("on purpose", 3), "a die is said")
        enter("/pexit")
        check(t.wait_for("can't exit", 3) and t.alive, "exit ends only the callback")
        enter("/pl my @a = (6 * 7, 'x'); @a")
        check(t.wait_for("42, x", 3), "/pl")
        enter(f"/load {tmp}/bad.pl")
        check(t.wait_for("syntax error", 3), "a bad script says why")
        enter("/reload ptest.pl")
        check(has(out, "register") and t.alive, "/reload")
        enter("/unload")
        enter("/pinner")
        enter("/pself")
        check(has(out, "shut down") and has(out, "still here") and t.alive, "a script can unload itself")
        enter("/load ptest.pl")
        check(has(out, "register"), "and be loaded again")
        enter("/unload ptest.pl")
        check(has(out, "shut down"), "/unload, and it's told")
        enter("/ptest a b c")
        t.pump(0.5)
        check("done" not in open(out).read(), "its commands are gone")
        enter("/unload perl")
        t.pump(0.5)
        enter(f"/load {lib}/perl.so")
        check(has(out, "register") and t.alive, "Perl itself, unloaded and loaded again")
        for line in open(out, encoding="utf-8", errors="replace").read().splitlines():
            if line.startswith("FAIL"):
                fails.append(line)
                print(line)
    finally:
        t.stop()
        ircd.kill()
    if fails:
        print(t.text())
        print(open(out).read() if os.path.exists(out) else "nothing from the script")
    print(f"{len(fails)} failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
