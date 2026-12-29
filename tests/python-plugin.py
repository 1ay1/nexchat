#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The Python plugin in nexchat, against fake_ircd --demo: python-api.py calls
all of the module and writes what it got to a file; the screen, the server and
/py are looked at here.

    python-plugin.py NEXCHAT_TUI PYTHON_PLUGIN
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
    log, portfile, out, lib, cfg = (os.path.join(tmp, f) for f in ("server.log", "port", "out", "lib", "cfg"))
    addons = os.path.join(cfg, "addons")
    os.makedirs(addons)
    os.mkdir(lib)
    shutil.copy(plugin, lib)
    shutil.copy(os.path.join(smoke.HERE, "python-api.py"), os.path.join(addons, "api.py"))

    def script(name, text):
        with open(os.path.join(addons, name), "w") as f:
            f.write(text)
    script("aa_other.py", '__module_name__ = "other"\nother_global = 1\nimport helper\nprint("other " + helper.word)\n')
    os.mkdir(os.path.join(tmp, "path"))
    with open(os.path.join(tmp, "path", "helper.py"), "w") as f:
        f.write('word = "has its helper"\n')
    script("nameless.py", "x = 1\n")
    script("broken.py", '__module_name__ = "broken"\n1/0\n')

    ircd = subprocess.Popen([sys.executable, os.path.join(smoke.HERE, "fake_ircd.py"), "--log", log, "--portfile", portfile, "--demo"])
    for _ in range(50):
        if os.path.exists(portfile) and open(portfile).read().strip():
            break
        time.sleep(0.1)
    port = open(portfile).read().strip()
    t = smoke.Tui([binary, "-a", "-d", cfg, f"irc://127.0.0.1:-{port}/#demo"],
                  {"TERM": "xterm-256color", "PYTEST_OUT": out, "NEXCHAT_LIBDIR": lib, "PYTHONPATH": os.path.join(tmp, "path")})
    fails = []

    def check(cond, what):
        print(("ok:  " if cond else "FAIL:"), what)
        if not cond:
            fails.append(what)

    def enter(line):                       # in one go a long line is taken for a paste
        t.type(line)
        t.type("\r")

    def to_demo():
        p = t.find("#demo")
        t.click(p[0] + 1, p[1])

    def wrote(s, secs=5, times=1):
        end = time.time() + secs
        while time.time() < end:
            if os.path.exists(out) and open(out, encoding="utf-8").read().count(s) >= times:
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

    def shows(line, *what):
        """`line` typed, on a screen of its own: all of `what` comes."""
        enter("/clear")
        t.pump(0.2)
        enter(line)
        missing = [w for w in what if not t.wait_for(w, 3)]
        check(not missing, f"{line}: " + (f"no {missing}" if missing else what[0]))

    try:
        check(wrote("loaded __main__"), "addons/*.py are loaded at start")
        # said in the network's tab: the channel came to the front since
        t.wait_for("#demo", 6)
        p = t.find("Fake")
        t.click(p[0] + 1, p[1])
        check(t.wait_for("other has its helper", 3), "one that imports a module")
        check(t.wait_for("__module_name__ must be set", 2), "one without a name isn't loaded")
        check(t.wait_for("ZeroDivisionError", 2), "nor one that fails, and it says why")
        check(t.wait_for("#demo", 6), "in #demo")
        to_demo()
        t.wait_for("hexchat.github.io", 6)

        enter('/apitest one "two words" three')
        check(wrote("\ndone"), "its command ran to the end")
        check(wrote("ticked") and wrote("contexts done"), "timers")
        to_demo()                           # its tab was closed, and we're in the next one
        check(t.wait_for("half a line", 2) and t.wait_for("to stderr", 2), "print() and stderr")
        check(t.wait_for("a message", 2) and "eaten" not in t.text(), "emit_print shows, unless it's eaten")
        check(server_got("from a context"), "commands go to the server")
        check(wrote("thread in", times=2) and server_got("sent from a thread"), "threads may call")

        enter("swallow this")
        enter("but not this")
        check(server_got("but not this") and "swallow this" not in open(log).read(), "what's typed can be eaten")
        enter("/recv :eve!e@h PRIVMSG #demo :from the server, eaten")
        enter("/recv @time=2020-01-02T03:04:05.000Z :eve!e@h PRIVMSG #demo :from the server, kept")
        check(t.wait_for("server, kept", 3) and "server, eaten" not in t.text(), "and what the server says")
        check(wrote("server :eve!e@h PRIVMSG :from :from the server, eaten sud"), "hook_server")
        check(wrote("server_attrs PRIVMSG 1577934245"), "hook_server_attrs")

        shows("/pyboom", "it went boom", "Traceback")
        shows("/pyexit", "SystemExit")
        shows("/help apitest", "Usage: /apitest, to test")
        shows("/py", "UNLOAD <filename|name>")
        shows("/py list", "aa_other.py", "tests the API")
        shows("/py about", "Python interface version")
        shows("/py exec print(6*7, len('a  b'))", "42 4")
        shows("/py exec 40+4", "44")
        shows("/py exec def f(:", "SyntaxError")
        shows("/py load nope.py", "No such file")
        shows("/py unload nope", "No Python script of that name")
        shows("/py unload other", "")
        shows("/load aa_other.py", "other has its helper")
        shows("/py reload other", "other has its helper")
        shows("/reload api.py", "apitest is loaded")
        check(wrote("unloaded bye") and wrote("loaded __main__", times=2), "hook_unload, then it's back")
        shows("/unload api.py", "")
        check(wrote("unloaded bye", times=2), "/unload")
        shows("/apitest", "")
        shows("/py list", "aa_other.py")
        check("tests the API" not in t.text(), "its hooks and its line in the list are gone")

        enter("/py console")
        check(t.wait_for(">>python<<", 3), "/py console")
        enter("x = 20")
        enter("x + 3")
        check(t.wait_for(">>> x + 3", 3) and t.wait_for("23", 3), "what's typed there is run")

        # the plugin itself, and again: Python stays
        shows("/unload python", "")
        shows("/load " + os.path.join(lib, os.path.basename(plugin)), "Python interface loaded", "other has its helper")
        check(wrote("loaded __main__", times=3), "the plugin unloads and loads again")
        shows("/py exec 50+5", "55")
        check(t.alive, "and it's still there")

        text = open(out, encoding="utf-8").read()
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
        print("".join(open(log).readlines()[-15:]))
    shutil.rmtree(tmp, ignore_errors=True)
    print(f"{len(fails)} failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
