#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Logging in where the server isn't what it says, and who may start a DCC.
- SCRAM: a server that knows the password is let in, with a name that needs
  escaping; one that says 903 without proving it, or asks for 2 billion rounds,
  isn't
- 902 ends the login: CAP END is sent, no waiting for the server to give up
- STS over a certificate that was accepted though invalid: no policy kept, and
  a host with a policy needs a valid one
- DCC ACCEPT nobody asked for doesn't start a download
usage: tests/login-robust.py NEXCHAT-TEXT"""
import base64, hashlib, hmac, os, re, socket, ssl, subprocess, sys, tempfile, threading, time

binp = sys.argv[1]
fail = 0


def check(ok, what, detail=""):
    global fail
    print(("ok:   " if ok else "FAIL: ") + what + ("" if ok else f"\n      {detail}"))
    fail |= not ok


class Server:
    """One connection, kept in `lines`; `on(line, send)` answers."""

    def __init__(self, on, tls=None):
        self.on, self.tls, self.lines = on, tls, []
        self.s = socket.socket()
        self.s.bind(("127.0.0.1", 0))
        self.s.listen(2)
        self.port = self.s.getsockname()[1]
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                c, _ = self.s.accept()
                if self.tls:
                    c = self.tls.wrap_socket(c, server_side=True)
                send = lambda l, c=c: c.sendall((l + "\r\n").encode())
                for l in c.makefile("rb"):
                    l = l.decode(errors="replace").strip()
                    self.lines.append(l)
                    self.on(l, send)
            except (OSError, ssl.SSLError):
                pass

    def saw(self, rx, t=8):
        end = time.monotonic() + t
        while time.monotonic() < end:
            if any(re.search(rx, l) for l in list(self.lines)):
                return True
            time.sleep(0.02)
        return False


class Client:
    def __init__(self, port, login=0, user="me", password="secret", flags=0, cfg=None, conf=""):
        self.dir = cfg or tempfile.mkdtemp()
        with open(os.path.join(self.dir, "hexchat.conf"), "w") as f:
            f.write("net_throttle = 0\nirc_nick1 = me\nnet_auto_reconnect = 0\nnet_auto_reconnectonfail = 0\n" + conf)
        with open(os.path.join(self.dir, "servlist.conf"), "w") as f:
            f.write(f"v=2.16.2\n\nN=net\nU={user}\nP={password}\nL={login}\nF={flags}\nD=0\nS=127.0.0.1/{port}\n\n")
        self.out = b""
        self.p = subprocess.Popen([binp, "-n", "-d", self.dir, "irc://net"], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        while b := self.p.stdout.read1(65536):
            self.out += b

    def saw(self, text, t=8):
        end = time.monotonic() + t
        while time.monotonic() < end:
            if text.encode() in self.out:
                return True
            time.sleep(0.02)
        return False

    def stop(self):
        self.p.kill()
        self.p.wait()
        return self.out.decode(errors="replace")[-1500:]


def caps(l, send, mech, extra=""):
    if l.startswith("CAP LS"):
        send(f":srv CAP * LS :sasl={mech}{extra}")
    elif l.startswith("CAP REQ"):
        send(f":srv CAP me ACK :{l.split(':', 1)[1]}")
    elif l.startswith("CAP END"):
        send(":srv 001 me :hi")
        send(":srv 376 me :end")


def scram(password, honest=True, rounds=4096):
    st = {}
    salt = b"0123456789ab"

    def on(l, send):
        caps(l, send, "SCRAM-SHA-256")
        if not l.startswith("AUTHENTICATE "):
            return
        data = l.split(" ", 1)[1]
        if data == "SCRAM-SHA-256":
            send("AUTHENTICATE +")
        elif data == "*":
            send(":srv 906 me :aborted")
        elif "first" not in st:
            st["first"] = base64.b64decode(data).decode()[3:]
            st["nonce"] = st["first"].split("r=", 1)[1] + "srv"
            st["sf"] = f"r={st['nonce']},s={base64.b64encode(salt).decode()},i={rounds}"
            st["t"] = time.monotonic()
            send("AUTHENTICATE " + base64.b64encode(st["sf"].encode()).decode())
        elif data != "+" and "final" not in st:
            st["final"] = base64.b64decode(data).decode()
            bare, proof = st["final"].rsplit(",p=", 1)
            salted = hashlib.pbkdf2_hmac("sha256", password.encode(), salt, rounds)
            auth = ",".join([st["first"], st["sf"], bare]).encode()
            ckey = hmac.digest(salted, b"Client Key", "sha256")
            sig = hmac.digest(hashlib.sha256(ckey).digest(), auth, "sha256")
            st["ok"] = bytes(a ^ b for a, b in zip(ckey, sig)) == base64.b64decode(proof)
            v = hmac.digest(hmac.digest(salted, b"Server Key", "sha256"), auth, "sha256")
            if honest:
                send("AUTHENTICATE " + base64.b64encode(b"v=" + base64.b64encode(v)).decode())
            else:
                send(":srv 903 me :welcome")
        elif data == "+":
            send(":srv 903 me :welcome")
    return on, st


SCRAM_SHA_256, SASL_PLAIN = 12, 6

on, st = scram("secret")
s = Server(on)
c = Client(s.port, SCRAM_SHA_256, user="a,b=c")
check(s.saw("^CAP END"), "SCRAM: logs in", s.lines)
check(st.get("ok") and st["first"].startswith("n=a=2Cb=3Dc,"), "SCRAM: a name with , and = is escaped", st)
c.stop()

on, st = scram("secret", honest=False)
s = Server(on)
c = Client(s.port, SCRAM_SHA_256)
check(c.saw("didn't prove"), "SCRAM: 903 without the server's proof is refused", c.out[-800:])
check(c.saw("Disconnected", 5) and not any(l.startswith("CAP END") for l in s.lines), "SCRAM: ...and it's left", s.lines)
c.stop()

on, st = scram("secret", rounds=2000000000)
s = Server(on)
c = Client(s.port, SCRAM_SHA_256)
check(s.saw(r"^AUTHENTICATE \*", 5), "SCRAM: 2 billion rounds are refused, at once", s.lines)
c.stop()


def locked(l, send):
    caps(l, send, "PLAIN")
    if l == "AUTHENTICATE PLAIN":
        send("AUTHENTICATE +")
    elif l.startswith("AUTHENTICATE "):
        send(":srv 902 me :You must use a nick assigned to you")


s = Server(locked)
c = Client(s.port, SASL_PLAIN)
check(s.saw("^CAP END", 5), "902 ends the login", s.lines)
c.stop()

# STS and a certificate nobody vouches for
tmp = tempfile.mkdtemp()
key, crt = os.path.join(tmp, "k.pem"), os.path.join(tmp, "c.pem")
subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", crt,
                "-days", "1", "-subj", "/CN=elsewhere"], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(crt, key)
USE_SSL, ALLOW_INVALID = 4, 32
s = Server(lambda l, send: caps(l, send, "PLAIN", " sts=duration=3600"), tls=ctx)
c = Client(s.port, flags=USE_SSL | ALLOW_INVALID)
check(s.saw("^CAP END"), "an invalid certificate can be accepted", c.out[-800:])
time.sleep(0.2)
c.stop()
kept = os.path.join(c.dir, "sts.conf")
check(not os.path.exists(kept) or "127.0.0.1" not in open(kept).read(), "...but what it says about STS isn't kept")
with open(kept, "w") as f:
    f.write(f"127.0.0.1 {s.port} {int(time.time()) + 3600}\n")
s.lines.clear()
c = Client(s.port, flags=USE_SSL | ALLOW_INVALID, cfg=c.dir)
check(c.saw("self-signed certificate"), "with an STS policy it isn't accepted", c.out[-800:])
check(not s.lines, "...and nothing is said to it", s.lines)
c.stop()

# a DCC offer nobody has accepted
peer = socket.socket()
peer.bind(("127.0.0.1", 0))
peer.listen(1)
peer.settimeout(2)
pport = peer.getsockname()[1]


def dcc(l, send):
    if l.startswith("USER"):
        send(":srv 001 me :hi")
        send(":srv 376 me :end")
        send(f":friend!u@h PRIVMSG me :\x01DCC SEND file.txt 2130706433 {pport} 5\x01")
        for who in ("mallory", "friend"):
            send(f":{who}!u@h PRIVMSG me :\x01DCC ACCEPT file.txt {pport} 1\x01")
        send("PING :end")


s = Server(dcc)
c = Client(s.port, conf="dcc_auto_recv = 0\n")
check(s.saw("^PONG"), "DCC: the offer was read", s.lines)
try:
    peer.accept()
    came = True
except socket.timeout:
    came = False
check(not came, "DCC: an ACCEPT that wasn't asked for starts nothing")
c.stop()

print("login-robust: " + ("FAILED" if fail else "ok"))
sys.exit(1 if fail else 0)
