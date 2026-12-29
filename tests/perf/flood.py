#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""How nexchat holds up under a busy network, without a window: a server that
sends a channel of many people, then lines as fast as they're taken, with a
PING now and then.

    flood.py NEXCHAT [--users 5000] [--lines 50000] [--check]

  users    until everybody in the channel is known
  lines    how many a second are read, parsed, logged and kept
  pong     the slowest answer to a PING sent in the middle of it all
  held     the longest the program was away from its window (NEXCHAT_SHOT_TRACE)

--check: exit 1 when a limit is passed (a slow CI machine passes them by far)."""
import argparse
import os
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time

ap = argparse.ArgumentParser()
ap.add_argument("binary")
ap.add_argument("--users", type=int, default=5000)
ap.add_argument("--lines", type=int, default=50000)
ap.add_argument("--check", action="store_true")
a = ap.parse_args()

s = socket.socket()
s.bind(("127.0.0.1", 0))
s.listen(1)
got = {}
sent, answered = {}, {}
done = threading.Event()


def reader(c):
    try:
        for l in c.makefile("rb"):
            l = l.decode(errors="replace").strip()
            if l.startswith("PONG"):
                k = l.split()[-1].lstrip(":")
                answered[k] = time.monotonic()
                if k == "users":
                    got["users"].set()
                if k == "end":
                    done.set()
            elif l.startswith("PING"):
                c.sendall(f":srv PONG srv {l[5:]}\r\n".encode())
            elif l.startswith("USER"):
                got["user"].set()
            elif l.startswith("JOIN"):
                got["join"].set()
    except OSError:
        pass


def ping(c, k):
    sent[k] = time.monotonic()
    c.sendall(f"PING :{k}\r\n".encode())


def serve():
    for k in ("user", "join", "users"):
        got[k] = threading.Event()
    c, _ = s.accept()
    c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    threading.Thread(target=reader, args=(c,), daemon=True).start()
    got["user"].wait(10)
    c.sendall(b":srv 001 me :hi\r\n:srv 005 me PREFIX=(ov)@+ CHANTYPES=# NETWORK=Flood :are supported\r\n:srv 376 me :end\r\n")
    got["join"].wait(10)
    out = [":me!u@h JOIN #flood"]
    names = [f"{'@' if i % 50 == 0 else ''}n{(i * 7919) % a.users:05d}x" for i in range(a.users)]
    for i in range(0, len(names), 40):
        out.append(f":srv 353 me = #flood :{' '.join(names[i:i + 40])}")
    out.append(":srv 366 me #flood :End")
    c.sendall(("\r\n".join(out) + "\r\n").encode())
    ping(c, "users")
    got["users"].wait(60)
    got["t0"] = time.monotonic()
    step = 500
    for i in range(0, a.lines, step):
        c.sendall("".join(f":n{(j * 31) % a.users:05d}x!u@some.host.example PRIVMSG #flood :line {j} with a few words, https://example.org/{j} and more\r\n"
                          for j in range(i, i + step)).encode())
        if i % 5000 == 0:
            ping(c, f"p{i}")
    ping(c, "end")
    done.wait(120)
    got["t1"] = time.monotonic()


threading.Thread(target=serve, daemon=True).start()
with tempfile.TemporaryDirectory() as tmp:
    open(os.path.join(tmp, "hexchat.conf"), "w").write("gui_slist_skip = 1\nirc_nick1 = me\nnet_throttle = 0\nirc_logging = 1\n")
    env = dict(os.environ, NEXCHAT_SHOT=os.path.join(tmp, "x.png"), NEXCHAT_SHOT_MS="60000", NEXCHAT_SHOT_TRACE="1")
    p = subprocess.Popen([a.binary, "-n", "-a", "-d", tmp, f"irc://127.0.0.1:-{s.getsockname()[1]}/#flood"], env=env,
                         stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    err = []
    threading.Thread(target=lambda: err.extend(p.stderr), daemon=True).start()
    ok = done.wait(90)
    time.sleep(0.2)     # serve() writes down when that was
    cpu = subprocess.run(["ps", "-o", "time=,rss=", "-p", str(p.pid)], capture_output=True, text=True).stdout.split()
    p.terminate()
    p.wait()

if not ok or "t1" not in got:
    print("flood: it never answered the last PING")
    sys.exit(1)
users = answered["users"] - sent["users"]
took = got["t1"] - got["t0"]
pong = max(answered[k] - sent[k] for k in sent if k.startswith("p") and k in answered)
held = max([float(m.group(1)) for l in err if (m := re.match(r"held ([\d.]+)", l))] or [0])
print(f"users {users * 1000:.0f} ms for {a.users}, lines {a.lines / took:.0f}/s, pong {pong * 1000:.0f} ms, held {held:.0f} ms, cpu {cpu[0] if cpu else '?'}, "
      f"{int(cpu[1]) // 1024 if len(cpu) > 1 else '?'} MB")
if a.check and (users > 5 or a.lines / took < 2000 or held > 1000):
    print("flood: too slow")
    sys.exit(1)
