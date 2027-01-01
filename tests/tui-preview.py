#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Pictures in the TUI (gui_url_preview): click a link to one, or right-click it,
Preview Image, and the picture shows in a card, drawn in half blocks ▀
(each cell two pixels, true colour); Esc closes it. Nothing is fetched
before you ask. A link that isn't an image says why. In a terminal that
draws pictures itself (TERM says kitty) it's sent to it instead, and moves.

A local HTTP server serves a 2x2 PNG (red, green / blue, white) and a
text file named like an image (NEXCHAT_HTTPGET_ALLOW_LOCAL lets the core
fetch from loopback).

    tui-preview.py NEXCHAT_TUI
"""
import http.server
import os
import re
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib
from base64 import b64decode

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from importlib import import_module
smoke = import_module("tui-smoke")


def png(w, h, pixels):
    """pixels: rows of (r, g, b)"""
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    raw = b"".join(b"\0" + b"".join(bytes(p) for p in row) for row in pixels)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


IMG = png(2, 2, [[(255, 0, 0), (0, 255, 0)], [(0, 0, 255), (255, 255, 255)]])
hits = []


class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        hits.append(self.path)
        if self.path == "/cat.png":
            body, ctype = IMG, "image/png"
        elif self.path == "/fake.png":
            body, ctype = b"just text", "text/plain"
        elif self.path == "/moving.gif":
            body, ctype = open(os.path.join(smoke.HERE, "pictures", "moving.gif"), "rb").read(), "image/gif"
        else:
            self.send_response(404)
            self.end_headers()
            return
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a):
        pass


class Kitty(smoke.Tui):
    """A terminal of 10x20 pixel cells that knows kitty's graphics protocol:
    what it holds, and what it shows where."""
    def __init__(self, argv, env):
        super().__init__(argv, env)
        smoke.fcntl.ioctl(self.fd, smoke.termios.TIOCSWINSZ, struct.pack("HHHH", smoke.ROWS, smoke.COLS, smoke.COLS * 10, smoke.ROWS * 20))
        self.held, self.shown, self.placed = {}, {}, []
        self.sending, self.rest, self.bad = None, b"", []
        text, self.stream = self.stream, self
        self.text_stream = text

    def feed(self, data):
        data = self.rest + data
        # whole commands only: what's left waits for more
        cut = data.rfind(b"\x1b_G")
        self.rest = b""
        if cut >= 0 and b"\x1b\\" not in data[cut:]:
            data, self.rest = data[:cut], data[cut:]
        elif data.endswith((b"\x1b", b"\x1b_")):
            cut = data.rfind(b"\x1b")
            data, self.rest = data[:cut], data[cut:]
        for i, part in enumerate(re.split(rb"\x1b_G(.*?)\x1b\\", data, flags=re.S)):
            if i % 2:
                self.graphics(part)
            else:
                self.text_stream.feed(part)

    def graphics(self, command):
        keys, _, payload = command.partition(b";")
        k = dict(x.split("=") for x in keys.decode().split(","))
        if k.get("q") != "2" or len(payload) > 4096:
            self.bad.append(keys)
        if "m" in k:
            if self.sending is None:
                self.sending = [k, b""]
            self.sending[1] += payload
            if k["m"] == "0":
                (first, data), self.sending = self.sending, None
                data, w, h = b64decode(data, validate=True), int(first["s"]), int(first["v"])
                if len(data) != w * h * int(first["f"]) // 8:
                    self.bad.append(keys)
                self.held[first["i"]] = (w, h, data)
        elif k["a"] == "p":
            if k["i"] not in self.held:
                self.bad.append(keys)
            c = self.screen.cursor
            self.shown[k["i"]] = (c.x, c.y)
            self.placed.append(k["i"])
        elif k["a"] == "d":
            self.shown.pop(k["i"], None)
            if k["d"] == "I":
                self.held.pop(k["i"], None)
        else:
            self.bad.append(keys)


def main():
    binary = os.path.abspath(sys.argv[1])
    httpd = http.server.HTTPServer(("127.0.0.1", 0), H)
    hport = httpd.server_address[1]
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{hport}"

    tmp = tempfile.mkdtemp()
    log, portfile = os.path.join(tmp, "server.log"), os.path.join(tmp, "port")
    script = os.path.join(tmp, "script.irc")
    open(script, "w").write(f":alice!a@h PRIVMSG #demo :look {base}/cat.png ok\n"
                            f":bob!b@h PRIVMSG #demo :and {base}/fake.png too\n"
                            f":bob!b@h PRIVMSG #demo :this one moves ({base}/moving.gif).\n")
    ircds = []

    def ircd():
        if os.path.exists(portfile):
            os.remove(portfile)
        ircds.append(subprocess.Popen([sys.executable, os.path.join(smoke.HERE, "fake_ircd.py"), "--log", log,
                                       "--portfile", portfile, "--demo", "--script", script]))
        for _ in range(50):
            if os.path.exists(portfile) and open(portfile).read().strip():
                break
            time.sleep(0.1)
        return open(portfile).read().strip()
    port = ircd()
    cfg = os.path.join(tmp, "cfg")
    os.makedirs(cfg)
    open(os.path.join(cfg, "hexchat.conf"), "w").write(
        "net_throttle = 0\nirc_nick1 = tester\ngui_slist_skip = 1\ngui_url_preview = 1\n")
    for k in ("NO_COLOR", "TMUX", "STY", "ZELLIJ", "SSH_CONNECTION", "SSH_TTY", "TERM_PROGRAM"):
        os.environ.pop(k, None)
    # the browser: it only writes down what it was asked for
    opened = os.path.join(tmp, "opened")
    os.mkdir(os.path.join(tmp, "bin"))
    with open(os.path.join(tmp, "bin", "open" if sys.platform == "darwin" else "xdg-open"), "w") as f:
        f.write(f'#!/bin/sh\necho "$1" >> "{opened}"\n')
        os.fchmod(f.fileno(), 0o755)
    os.environ["PATH"] = os.path.join(tmp, "bin") + ":" + os.environ["PATH"]
    smoke.COLS, smoke.ROWS = 120, 36
    t = smoke.Tui([binary, "-n", "-d", cfg, f"irc://127.0.0.1:-{port}/#demo"],
                  {"TERM": "xterm-256color", "COLORTERM": "truecolor", "NEXCHAT_HTTPGET_ALLOW_LOCAL": "1"})
    fails = []

    def check(cond, what):
        print(("ok:  " if cond else "FAIL:"), what)
        if not cond:
            fails.append(what)

    def preview(name):
        p = t.find(f"{base}/{name}")
        if not p:
            return False
        t.click(p[0] + 3, p[1], button=2)
        if not t.wait_for("Preview Image", 2):
            return False
        q = t.find("Preview Image")
        t.click(q[0] + 1, q[1])
        return True

    try:
        t.pump(2.0)
        check(t.wait_for("cat.png", 5), "the image link is in the chat")
        check(not hits, "nothing fetched before asking")
        check(preview("cat.png"), "right-click → Preview Image")
        ok = False
        for _ in range(30):
            t.pump(0.2)
            if "▀" in t.text():
                ok = True
                break
        check(ok, "the picture shows, in half blocks")
        check("/cat.png" in hits, "fetched when asked")
        # its colours: scaled up, so red at the top left and blue at the bottom left.
        # A slow runner can catch the picture half drawn: wait for the blue.
        def corners():
            cells = [(y, x, c) for y, row in t.screen.buffer.items() for x, c in row.items() if c.data == "▀"]
            if not cells:
                return None
            return (min(cells, key=lambda v: (v[0], v[1]))[2], max(cells, key=lambda v: (v[0], -v[1]))[2])
        cs = corners()
        for _ in range(25):
            if cs and cs[1].bg == "0000ff":
                break
            t.pump(0.2)
            cs = corners()
        if cs:
            c0, c1 = cs
            check(c0.fg == "ff0000", f"red at the top left (got {c0.fg})")
            check(c1.bg == "0000ff", f"blue at the bottom left (got {c1.bg})")
        t.send(b"\x1b", 0.5)
        check("▀" not in t.text(), "Esc closes it")
        check(preview("fake.png"), "a link named like an image")
        check(t.wait_for("can't show it", 4), "says it can't show what isn't an image")
        t.send(b"\x1b[D", 0.4)
        check(t.wait_for("1/3", 4) and t.wait_for("▀", 4), "Left goes to the tab's picture before it")
        t.send(b"\x1b", 0.4)

        def click_on(name, button=0, count=1):
            p = t.find(f"{base}/{name}")
            for _ in range(count if p else 0):
                t.click(p[0] + 3, p[1], button=button, t=0.05)
        n = len(hits)
        click_on("cat.png", count=2)
        check(t.wait_for("▀", 4), "a click on a picture's link shows it, a double click too")
        check(len(hits) == n, "one that was seen before isn't fetched again")
        t.pump(0.5)
        t.click(60, 18, button=65)
        check(t.wait_for("2/3", 4), "the wheel goes to the next")
        t.click(60, 18, button=64)
        check(t.wait_for("1/3", 4), "and back")
        t.click(60, 18)
        check(t.find("Esc close") is None, "a click closes it")
        check(not os.path.exists(opened), "the browser had nothing to do")
        click_on("fake.png")
        t.pump(1.0)
        check(t.find("Esc close") is None and os.path.exists(opened) and open(opened).read() == f"{base}/fake.png\n", "but what isn't a picture is the browser's")
        click_on("cat.png", button=16)
        t.pump(1.0)
        check(t.find("Esc close") is None and open(opened).read().endswith(f"{base}/cat.png\n"), "and so is Ctrl+click")
        screen = t.text()
        t.stop()

        t = Kitty([binary, "-n", "-d", cfg, f"irc://127.0.0.1:-{ircd()}/#demo"],
                  {"TERM": "xterm-kitty", "COLORTERM": "truecolor", "NEXCHAT_HTTPGET_ALLOW_LOCAL": "1"})

        def until(f):
            for _ in range(50):
                if f():
                    return True
                t.pump(0.1)
            return False
        check(t.wait_for("moving.gif", 8), "in a terminal that draws pictures")
        t.pump(0.5)
        check(preview("cat.png") and until(lambda: t.shown), "the picture is sent to it")
        check([v for v in t.held.values()] == [(2, 2, bytes([255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255]))], "every pixel as it is")
        t.pump(0.2)
        x, y = next(iter(t.shown.values()), (0, 0))
        top, foot = t.find("╭─ " + base), t.find("Esc close")
        check(top and foot and top[1] == y - 1 and foot[1] == y + 1 and top[0] < x, "in the card's empty cells")
        check("▀" not in t.text(), "no half blocks")
        was, n = (x, y), len(t.placed)
        t.screen.resize(24, 80)
        smoke.fcntl.ioctl(t.fd, smoke.termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 800, 480))
        check(until(lambda: len(t.placed) > n and t.shown), "a smaller terminal: it's put there again")
        t.pump(0.3)
        x, y = next(iter(t.shown.values()), (0, 0))
        top, foot = t.find("╭─ " + base), t.find("Esc close")
        check((x, y) != was and top and foot and top[1] == y - 1 and foot[1] == y + 1 and top[0] < x, "in the card, where that is now")
        check(len(t.held) == 1, "and not sent again")
        t.send(b"\x1b[C", 0.3)
        check(t.wait_for("can't show it", 4) and not t.shown and not t.held, "Right: the terminal forgets it")
        t.send(b"\x1b[C", 0.3)
        check(until(lambda: len(set(t.placed[1:])) > 1), "the next one moves")
        check(until(lambda: len(t.placed) > len(set(t.placed)) + 2) and len(t.shown) == 1, "over and over, a frame at a time")
        t.send(b" ", 0.3)
        n = len(t.placed)
        t.pump(0.6)
        check(len(t.placed) == n, "Space stops it")
        t.send(b"\x1b", 0.4)
        check(not t.shown and not t.held, "Esc takes it off, and out of the terminal's memory")
        check(not t.bad, f"every command was right (got {t.bad[:3]})")
        screen = t.text()
        t.stop()

        t = Kitty([binary, "-n", "-d", cfg, f"irc://127.0.0.1:-{ircd()}/#demo"],
                  {"TERM": "xterm-kitty", "COLORTERM": "truecolor", "NEXCHAT_HTTPGET_ALLOW_LOCAL": "1", "SSH_CONNECTION": "::1 1 ::1 22"})
        check(t.wait_for("moving.gif", 8), "over SSH")
        t.pump(0.5)
        check(preview("moving.gif") and until(lambda: t.shown), "the picture is sent as well")
        t.pump(1.0)
        check(len(t.held) == 1 and len(t.placed) == 1, "but only its first frame")
        check(not t.bad, f"every command was right there too (got {t.bad[:3]})")
    finally:
        screen = t.text()
        t.stop()
        for i in ircds:
            i.terminate()
        httpd.shutdown()

    if fails:
        print("--- screen\n" + screen)
        sys.exit(1)
    print("tui-preview: ok")


if __name__ == "__main__":
    main()
