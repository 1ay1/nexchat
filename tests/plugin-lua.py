#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The Lua plugin in nexchat, against fake_ircd --demo: tests/plugin-lua.lua
calls all of the API and writes what it got to a file; the /lua commands, the
screen and the server are looked at here.

    plugin-lua.py NEXCHAT_TUI LUA_PLUGIN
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
    cfg = os.path.join(tmp, "cfg")
    addons = os.path.join(cfg, "addons")
    os.makedirs(addons)
    shutil.copy(os.path.join(smoke.HERE, "plugin-lua.lua"), addons)
    with open(os.path.join(addons, "not-lua.txt"), "w") as f:
        f.write("this isn't Lua")
    other = os.path.join(tmp, "other.lua")
    with open(other, "w") as f:
        f.write('hexchat.register("other", "7", "another one")\nvalue = 500\nhexchat.print("other says " .. value + 55)\n')
    for name, text in (("syntax", "this is not lua"), ("runtime", "error('atload')"), ("nameless", "x = 1")):
        with open(os.path.join(tmp, name + ".lua"), "w") as f:
            f.write(text)
    ircd = subprocess.Popen([sys.executable, os.path.join(smoke.HERE, "fake_ircd.py"),
                             "--log", log, "--portfile", portfile, "--demo", "--timeout", "150"])
    for _ in range(50):
        if os.path.exists(portfile) and open(portfile).read().strip():
            break
        time.sleep(0.1)
    port = open(portfile).read().strip()
    t = smoke.Tui([binary, "-a", "-d", cfg, f"irc://127.0.0.1:-{port}/#demo"],
                  {"TERM": "xterm-256color", "LUATEST_OUT": out, "NEXCHAT_LIBDIR": tmp})
    fails = []

    def check(cond, what):
        print(("ok:  " if cond else "FAIL:"), what, flush=True)
        if not cond:
            fails.append(what)

    def has(path, s, secs, times=1):
        end = time.time() + secs
        while True:
            if os.path.exists(path) and open(path, errors="replace").read().count(s) >= times:
                return True
            if time.time() > end or not t.alive:
                return False
            t.pump(0.1)

    def wrote(s, times=1):
        return has(out, s + "\n", 5, times)

    def server_got(s):                      # it's sent at a pace
        return has(log, s, 15)

    def enter(line, wait=0.4):
        t.type(line, 0.1)                   # in one go with its Enter, a long line is a paste
        t.type("\r", wait)

    def says(typed, shown, what):
        enter("/clear", 0.1)
        enter(typed)
        check(t.wait_for(shown, 4), what)

    try:
        check(t.wait_for("#demo", 6) and t.wait_for("hexchat.github.io", 6), "in #demo")
        p = t.find("#demo")
        t.click(p[0] + 1, p[1])
        says(f"/load {plugin}", "Lua version", "/load the plugin")
        check(wrote("done loading"), "a script in addons/ is loaded with it")

        for name in ("asking", "lists", "contexts", "prefs", "printing"):
            enter("/clear", 0.1)
            enter(f"/luatest {name}")
            check(wrote("done " + name), f"/luatest {name}")
            if name == "contexts":
                check(t.wait_for("context print 1 true nil", 3), "context:print, of anything")
                check(t.wait_for("context emit", 3) and t.wait_for("context attrs", 3), "context:emit_print")
            if name == "printing":
                check(t.wait_for("shown by lua", 3) and "eaten" not in t.text(), "what's printed can be eaten")
                check(t.wait_for("print is hexchat.print 7", 3), "print")
        says("/luatest sending", "Lua error in", "a timer's error is told")
        check(wrote("ok a timer that unhooks itself"), "a timer that unhooks itself")
        check(wrote("ok a timer hooked by one that ended"), "and one that hooks another")
        check(server_got("PRIVMSG #demo :from lua") and server_got("PRIVMSG #demo :context command"), "commands go to the server")
        check(server_got("MODE #demo +vv alice bob") and server_got("MODE #demo +v erin"), "send_modes, two to a line")
        check(server_got("ticked 3"), "a timer goes on while it's told to")
        enter('/luawords one "two words" three')
        check(wrote("done words"), "a command's words")
        enter("/luapri")
        check(wrote("done pri"), "priorities")
        says("/luaerror", "Lua error in", "a command's error is told")
        enter("swallow this")
        enter("but not this")
        check(server_got("but not this") and "swallow this" not in open(log).read(), "what's typed can be eaten")
        enter("/recv :eve!e@h PRIVMSG #demo :lua eats")
        enter("/recv :eve!e@h PRIVMSG #demo :lua keeps")
        check(wrote("done server"), "hook_server")
        enter("/clear", 0.1)
        says("/help luatest", "Usage: /LUATEST", "/help knows a script's command")

        says("/lua list", "luatest", "/lua list")
        check("1.5" in t.text() and "plugin-lua.lua" in t.text() and "lua interpreter" in t.text(), "with versions and files")
        says("/lua exec 111*3", "333", "/lua exec, an expression")
        says("/lua exec x = 111*4", "", "/lua exec, a statement")
        says("/lua exec =x, nil", "444 nil", "and it's remembered")
        says("/lua exec )(", "Lua syntax error", "/lua exec, not Lua")
        says("/lua exec error('oh' .. 'no')", "ohno", "/lua exec, an error")
        says("/lua reset", "", "/lua reset")
        says("/lua exec =x", "nil", "and it's forgotten")
        says(f"/lua load {other}", "other says 555", "/lua load")
        says(f"/lua load {other}", "already loaded", "once is enough")
        says(f"/lua inject {other} value * 2", "1000", "/lua inject")
        says(f"/reload {other}", "other says 555", "/reload")
        says(f"/lua reload {other}", "other says 555", "/lua reload")
        enter(f"/unload {other}")
        says(f"/lua unload {other}", "Could not find a script", "/unload, and /lua unload of nothing")
        says(f"/load {other}", "other says 555", "/load")
        for name, text in (("syntax", "Lua syntax error"), ("runtime", "atload"), ("nameless", "didn't register")):
            says(f"/lua load {tmp}/{name}.lua", text, f"a script that can't be: {name}")

        says("/luaunload", "Lua error in", "a script can unload itself, and an unload hook's error is told")
        check(wrote("ok still here after unloading itself") and wrote("done unload"), "hook_unload")
        enter("/lua load plugin-lua.lua")
        check(wrote("done loading", 2), "a file in addons/ needs no path")
        enter("/lua console")
        check(t.wait_for(">>lua<<", 3), "/lua console")
        enter("111*6")
        check(t.wait_for("666", 3) and "> 111*6" in t.text(), "what's typed there is Lua")
        enter(f"/unload {os.path.basename(plugin)}")
        check(wrote("done unload", 2), "/unload the plugin")
        t.pump(0.5)
        check(t.alive, "and nexchat is still there")
        text = open(out).read()
        for line in text.splitlines():
            if line.startswith("FAIL"):
                fails.append(line)
                print(line)
        check(text.count("ok ") > 80, f"{text.count('ok ')} checks inside")
    finally:
        t.stop()
        ircd.kill()
        ircd.wait()
    if fails:
        print(t.text())
        print("".join(open(log, errors="replace").readlines()[-15:]))
    shutil.rmtree(tmp, ignore_errors=True)
    print(f"{len(fails)} failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
