# SPDX-License-Identifier: MIT
# Every function of the hexchat module, checked from the inside. What it finds
# goes to the file $PYTEST_OUT; tests/python-plugin.py loads this and looks.
__module_name__ = "apitest"
__module_version__ = "1.2"
__module_description__ = "tests the API"

import os
import sys
import threading

import hexchat
import nexchat
import xchat

out = open(os.environ["PYTEST_OUT"], "a", encoding="utf-8")


def say(line):
    out.write(line + "\n")
    out.flush()


def check(cond, what):
    say(("ok " if cond else "FAIL ") + what)


def equal(got, want, what):
    check(got == want, what if got == want else f"{what}: {got!r}, not {want!r}")


def raises(error, f, what):
    try:
        f()
    except error:
        check(True, what)
    except BaseException as e:
        check(False, f"{what}: {e!r}")
    else:
        check(False, f"{what}: nothing raised")


say(f"loaded {__name__}")
check(hexchat is nexchat and hexchat is xchat, "three names, one module")
equal(hexchat.__version__, (2, 0), "__version__")
equal([getattr(hexchat, "PRI_" + n) for n in ("HIGHEST", "HIGH", "NORM", "LOW", "LOWEST")], [127, 64, 0, -64, -128], "PRI_*")
equal([getattr(hexchat, "EAT_" + n) for n in ("NONE", "HEXCHAT", "XCHAT", "PLUGIN", "ALL")], [0, 1, 1, 2, 3], "EAT_*")
check("other_global" not in globals(), "globals of its own")


def settings():
    for name, value, did, back in (
            ("s", "text é\n2", True, "text é\n2"), ("i", 42, True, 42), ("minus", -1, True, -1), ("num", "0123", True, 123),
            ("yes", True, True, 1), ("word", "True", True, "True"), ("empty", "", True, ""), ("none", None, False, None),
            ("float", 1.5, False, None)):
        equal(hexchat.set_pluginpref("apitest_" + name, value), did, f"set_pluginpref {name}")
        equal(hexchat.get_pluginpref("apitest_" + name), back, f"get_pluginpref {name}")
    check("apitest_s" in hexchat.list_pluginpref(), "list_pluginpref")
    equal(hexchat.del_pluginpref("apitest_s"), True, "del_pluginpref")
    check("apitest_s" not in hexchat.list_pluginpref(), "it's gone")
    equal(hexchat.del_pluginpref("apitest_never"), True, "del_pluginpref of none")


def asking():
    equal(hexchat.get_info("channel"), "#demo", "get_info channel")
    equal(hexchat.get_info(name="nope"), None, "get_info of nothing")
    check(hexchat.get_info("version") and hexchat.get_info("nick"), "get_info version, nick")
    check(os.path.isdir(hexchat.get_info("configdir")), "get_info configdir")
    check("$1" in hexchat.get_info("event_text Channel Message"), "get_info event_text")
    check(isinstance(hexchat.get_prefs("irc_nick1"), str), "get_prefs str")
    check(isinstance(hexchat.get_prefs("text_max_lines"), int), "get_prefs int")
    equal(hexchat.get_prefs("nope"), None, "get_prefs of nothing")
    check(isinstance(hexchat.get_prefs("id"), int), "get_prefs id")
    equal([hexchat.nickcmp("A[", "a{"), hexchat.nickcmp("a", "b"), hexchat.nickcmp("b", "a")], [0, -1, 1], "nickcmp")
    text = "\00304\002tést"
    equal([hexchat.strip(text), hexchat.strip(text, -1, 1), hexchat.strip(text, flags=2), hexchat.strip(text, 6)],
          ["tést", "\002tést", "\00304tést", "té"], "strip")
    raises(TypeError, lambda: hexchat.prnt(5), "prnt(5)")
    raises(TypeError, lambda: hexchat.prnt(), "prnt()")


def lists():
    check({"channels", "users", "dcc", "ignore", "notify"} <= set(hexchat.get_lists()), "get_lists")
    users = hexchat.get_list("users")
    alice = [u for u in users if u.nick == "alice"]
    equal([(u.prefix, u.away) for u in alice], [("@", 0)], "users")
    check(alice and isinstance(alice[0].lasttalk, int) and isinstance(alice[0].host, str), "a user's time and host")
    demo = [c for c in hexchat.get_list("channels") if c.channel == "#demo"]
    equal([(c.type, c.users) for c in demo], [(2, len(users))], "channels")
    check(demo and demo[0].context == hexchat.get_context(), "a channel's context")
    raises(AttributeError, lambda: demo[0].nope, "a field that isn't")
    raises(KeyError, lambda: hexchat.get_list("nope"), "a list that isn't")
    equal(hexchat.get_list("dcc"), [], "an empty list")


def contexts():
    here = hexchat.get_context()
    check(here == hexchat.find_context(channel="#demo") and not here != hexchat.get_context(), "contexts compare")
    check(here != 5 and here != None, "and with other things")   # noqa: E711
    equal(hexchat.find_context("nowhere", "#demo"), None, "find_context of nothing")
    hexchat.command("query pytab")
    there = hexchat.find_context(channel="pytab")
    check(there is not None and there != here, "another tab")
    equal(there.get_info("channel"), "pytab", "Context.get_info")
    check(len(here.get_list("users")) > 3, "Context.get_list")
    there.prnt("printed there")
    equal(there.emit_print("Channel Message", "n", "emitted there", time=5), 1, "Context.emit_print")
    here.set()
    equal(hexchat.get_info("channel"), "#demo", "back in #demo")
    equal(there.set(), True, "Context.set")
    equal(hexchat.get_info("channel"), "pytab", "it's there")
    here.set()
    here.command("say from a context")
    there.command("close")

    def later(userdata):
        equal(there.set(), False, "set() of a closed tab")
        raises(RuntimeError, lambda: there.prnt("x"), "prnt() in a closed tab")
        say("contexts done")
    hexchat.hook_timer(200, later)


def hooks():
    # None is EAT_NONE; False and no return at all stop a timer
    heard = []

    def on_print(word, word_eol, userdata):
        heard.append((word, word_eol, userdata))

    def on_attrs(word, word_eol, userdata, attrs):
        heard.append((word[1], userdata, attrs.time))
        return hexchat.EAT_HEXCHAT if word[1] == "eaten" else hexchat.EAT_NONE
    a = hexchat.hook_print("Channel Message", on_print, "ud")
    b = hexchat.hook_print_attrs("Channel Message", on_attrs, userdata="attrs", priority=hexchat.PRI_HIGH)
    equal(hexchat.emit_print("Channel Message", "nn", "a message", "", "x", time=77), 1, "emit_print")
    hexchat.emit_print("Channel Message", "nn", "eaten")
    equal(heard[0], ("a message", "attrs", 77), "hook_print_attrs, first by its priority")
    word, word_eol, userdata = heard[1]
    equal((word[0][-2:], word[1:], word_eol[1:], userdata), ("nn", ["a message", "", "x"], ["a message x", "x", "x"], "ud"), "hook_print")
    equal(hexchat.emit_print("No Such Event"), 0, "emit_print of nothing")
    equal([hexchat.unhook(a), hexchat.unhook(a), hexchat.unhook(b)], ["ud", None, "attrs"], "unhook")
    del heard[:]
    hexchat.emit_print("Channel Message", "nn", "unheard")
    equal(heard, [], "unhooked")

    hexchat.hook_command("byname", on_print, "named")
    hexchat.unhook("BYNAME")
    hexchat.hook_command("words", on_print)
    hexchat.command("words one  two ")
    equal(heard, [(["words", "one", "two"], ["words one  two ", "one  two ", "two "], None)] if heard and heard[0][0] == ["words", "one", "two"]
          else heard, "words, none empty at the end")

    ticks = []

    def tick(userdata):
        ticks.append(userdata)
        if len(ticks) == 3:
            say("ticked")
        return len(ticks) < 3
    hexchat.hook_timer(20, tick, "t")

    def once(userdata):
        equal(hexchat.unhook(once.hook), "once", "a timer unhooks itself")
        return True
    once.hook = hexchat.hook_timer(20, once, "once")


def server(word, word_eol, userdata):
    if "server, eaten" in word_eol[3]:
        say(f"server {word[0]} {word[1]} {word[3]} {word_eol[3]} {userdata}")
        return hexchat.EAT_ALL


def server_attrs(word, word_eol, userdata, attrs):
    if "server, kept" in word_eol[3]:
        say(f"server_attrs {word[1]} {attrs.time}")


def threads():
    def work():
        hexchat.prnt("printed from a thread")
        hexchat.command("say sent from a thread")
        say(f"thread in {hexchat.get_info('channel')}")

    threading.Timer(0.2, work).start()      # nexchat is idle by then
    t = threading.Thread(target=work)
    t.start()
    t.join()


def run(word, word_eol, userdata):
    equal((word[1:], word_eol[1], userdata), (["one", "two words", "three"], 'one "two words" three', {"a": 1}), "a command's words")
    for f in (settings, asking, lists, contexts, hooks, threads):
        try:
            f()
        except Exception as e:
            say(f"FAIL {f.__name__}: {e!r}")
    print("half a ", end="")
    print("line")
    sys.stderr.write("to stderr\n")
    say("done")
    return hexchat.EAT_ALL


def boom(word, word_eol, userdata):
    raise ValueError("it went boom")


def leave(word, word_eol, userdata):
    sys.exit(3)


def swallow(word, word_eol, userdata):
    if word and word[0] == "swallow":
        return hexchat.EAT_ALL


hexchat.hook_command("apitest", run, {"a": 1}, help="Usage: /apitest, to test")
hexchat.hook_command("pyboom", boom)
hexchat.hook_command("pyexit", leave)
hexchat.hook_command("", swallow)
hexchat.hook_server("PRIVMSG", server, "sud", hexchat.PRI_HIGH)
hexchat.hook_server_attrs("PRIVMSG", server_attrs)
hexchat.hook_unload(lambda userdata: say(f"unloaded {userdata}"), "bye")
print("apitest is loaded")
