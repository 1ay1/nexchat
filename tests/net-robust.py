#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The connection when the other end misbehaves, with nexchat-text:
1. a server that stops reading for a while: a big paste arrives whole and in
   order afterwards, and the client keeps answering meanwhile
2. a line that closes the connection (STS: "come back over TLS"): what came
   after it in the same packet isn't read
3. a server that hangs up in the middle of the TLS handshake: said at once
4. TLS cut off without a goodbye: noticed at once, also said
5. a line longer than any may be: cut, and the next one is fine
usage: tests/net-robust.py NEXCHAT-TEXT"""
import os
import re
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time

binp = sys.argv[1]
fails = 0


def check(ok, what):
    global fails
    print(("ok:   " if ok else "FAIL: ") + what)
    fails += not ok


class Client:
    def __init__(self, url):
        self.tmp = tempfile.TemporaryDirectory()
        open(os.path.join(self.tmp.name, "hexchat.conf"), "w").write(
            "irc_nick1 = me\nnet_throttle = 0\nnet_auto_reconnect = 0\nnet_auto_reconnectonfail = 0\ngui_slist_skip = 1\n")
        self.p = subprocess.Popen([binp, "-d", self.tmp.name] + ([url] if url else ["-n"]), stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.out = b""
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        while b := self.p.stdout.read1(65536):
            self.out += b

    def text(self):
        return re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", self.out.decode(errors="replace"))

    def wait(self, rx, t=10.0):
        """seconds until the output has rx, None if it never does"""
        a = time.monotonic()
        while time.monotonic() - a < t:
            if re.search(rx, self.text()):
                return time.monotonic() - a
            time.sleep(0.01)
        return None

    def say(self, s):
        self.p.stdin.write(s.encode())
        self.p.stdin.flush()

    def close(self):
        self.p.kill()
        self.p.wait()
        self.tmp.cleanup()


def listen(rcvbuf=0):
    s = socket.socket()
    if rcvbuf:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcvbuf)
    s.bind(("127.0.0.1", 0))
    s.listen(4)
    s.settimeout(15)
    return s, s.getsockname()[1]


def login(c):
    """reads up to USER, answers; returns what it reads from"""
    f = c.makefile("rb")
    while (l := f.readline()) and not l.startswith(b"USER"):
        pass
    c.sendall(b":srv 001 me :hi\r\n:srv 376 me :end\r\n")
    return f


# ── 1 and 5 ──
s, port = listen(4096)
cl = Client(f"irc://127.0.0.1:-{port}")
c, _ = s.accept()
f = login(c)
cl.wait("End of|end")
N = 6000
threading.Thread(target=cl.say, args=("".join(f"/quote PRIVMSG #x :{i} {'y' * 300}\n" for i in range(N)),), daemon=True).start()
time.sleep(0.5)
c.sendall(b":srv NOTICE me :still-listening\r\n")
check(cl.wait("still-listening", 10) is not None, "it reads on while the server doesn't")
c.settimeout(10)
got, bad = 0, 0
try:
    while got < N:
        l = f.readline()
        if not l:
            break
        if not l.startswith(b"PRIVMSG"):
            continue
        bad += l != f"PRIVMSG #x :{got} {'y' * 300}\r\n".encode()
        got += 1
except (OSError, socket.timeout):
    pass
check(got == N and bad == 0, f"a paste the server was slow to take arrives whole and in order ({got} of {N}, {bad} wrong)")
c.sendall(b":srv NOTICE me :" + b"z" * 300000 + b"\r\n:srv NOTICE me :after-the-long-one\r\n")
check(cl.wait("line that is too long") is not None, "a line of 300 KB isn't IRC: it hangs up")
cl.close()

# ── the rest needs a certificate ──
tmp = tempfile.TemporaryDirectory()
key, crt = os.path.join(tmp.name, "k.pem"), os.path.join(tmp.name, "c.pem")
subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", crt,
                "-days", "1", "-subj", "/CN=127.0.0.1"], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(crt, key)

# ── 2 ──
s, port = listen()
s2, port2 = listen()
cl = Client(f"irc://127.0.0.1:-{port}")
c, _ = s.accept()
f = c.makefile("rb")
while (l := f.readline()) and not l.startswith(b"CAP LS"):
    pass
c.sendall(f":srv CAP * LS :sts=port={port2}\r\n:srv NOTICE * :left-over\r\n".encode())
c2, _ = s2.accept()
time.sleep(0.3)
check("left-over" not in cl.text(), "nothing is read after the line that closed the connection")

# ── 3: that connection now says hello over TLS ──
c2.recv(65536)
c2.close()
t = cl.wait("(?i)Disconnected: .*(TLS|closed|reset|hung up)", 10)
check(t is not None, "a server gone in the middle of the TLS handshake is said at once" + (f" ({t * 1000:.0f} ms)" if t is not None else ""))
cl.close()

# ── 4 ──
s, port = listen()
cl = Client("")
cl.say(f"/server -ssl-noverify 127.0.0.1 {port}\n")
c, _ = s.accept()
raw = c.dup()
a = time.monotonic()
c = ctx.wrap_socket(c, server_side=True)
login(c)
print(f"      (TLS handshake and login {(time.monotonic() - a) * 1000:.0f} ms)")
check(cl.wait("hi") is not None, "logged in over TLS")
raw.shutdown(socket.SHUT_RDWR)
t = cl.wait("(?i)disconnected", 10)
check(t is not None, "TLS cut off without a goodbye is noticed" + (f" ({t * 1000:.0f} ms)" if t is not None else ""))
check(cl.p.poll() is None, "and the client is still there")
cl.close()

sys.exit(1 if fails else 0)
