#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Stay online, a bouncer with a self-signed certificate: the password isn't
sent until the user trusts that certificate, and trusting one address
doesn't carry over to another. A fake soju, so no real one is needed.
usage (through tui-smoke.sh): tui-bouncer-cert.py NEXCHAT_TUI
"""
import importlib.util
import os
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("smoke", os.path.join(HERE, "tui-smoke.py"))
smoke = importlib.util.module_from_spec(spec)
spec.loader.exec_module(smoke)


def soju(ctx, seen):
    """a TLS server that looks like soju; every line it gets goes in seen"""
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    s.listen(8)

    def one(c):
        try:
            c = ctx.wrap_socket(c, server_side=True)
            for l in c.makefile("rb"):
                l = l.decode(errors="replace").strip()
                seen.append(l)
                if l.startswith("CAP LS"):
                    # in two parts, as real ones do; soju's cap in the last
                    c.sendall(b":fake CAP * LS * :server-time batch\r\n"
                              b":fake CAP * LS :soju.im/bouncer-networks sasl=PLAIN\r\n")
                elif l.startswith("CAP END"):
                    c.sendall(b":fake 001 nxcheck :hi\r\n" if "PASS secret123" in seen
                              else b":fake 464 * :Invalid password\r\n")
                elif l.startswith("QUIT"):
                    break
            c.close()
        except OSError as e:
            seen.append(f"({e})")

    def loop():
        while True:
            c, _ = s.accept()
            threading.Thread(target=one, args=(c,), daemon=True).start()

    threading.Thread(target=loop, daemon=True).start()
    return s.getsockname()[1]


def main():
    if not shutil.which("openssl"):
        print("tui-bouncer-cert: skipped (needs openssl)")
        sys.exit(77)
    binary = os.path.abspath(sys.argv[1])
    tmp = tempfile.mkdtemp()
    key, crt = os.path.join(tmp, "k.pem"), os.path.join(tmp, "c.pem")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", crt,
                    "-days", "1", "-subj", "/CN=bnc.example"], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(crt, key)
    seen, seen2 = [], []
    port, port2 = soju(ctx, seen), soju(ctx, seen2)

    cfg = os.path.join(tmp, "cfg")
    os.makedirs(cfg)
    open(os.path.join(cfg, "hexchat.conf"), "w").write("gui_slist_skip = 1\nirc_nick1 = dee\n")
    os.environ.pop("NO_COLOR", None)
    t = smoke.Tui([binary, "-n", "-a", "-d", cfg], {"TERM": "xterm-256color"})
    fails = []

    def check(cond, what):
        print(("ok:  " if cond else "FAIL:"), what)
        if not cond:
            fails.append(what)

    def click_text(s, dx=1, wait=5):
        t.wait_for(s, wait)
        p = t.find(s)
        if p:
            t.click(p[0] + dx, p[1])
        return p is not None

    def field(label, s):
        p = t.find(label)
        t.click(p[0] + 12, p[1])
        t.send("\x15", 0.2)     # Ctrl-U: what was there
        t.type(s + "\t", 0.5)

    try:
        t.pump(1.5)
        click_text("Server")
        click_text("Bouncer…", 2)
        t.wait_for("╭─ ", 5)
        if not t.wait_for("I have a bouncer", 3):
            click_text("[ Use another bouncer... ]", 2)
        check(click_text("[ I have a bouncer ]", 2), "Stay online: I have a bouncer")
        check(t.wait_for("Address", 5), "its page")
        field("Address", f"127.0.0.1:{port}")
        field("User name", "ayush")
        # only the lines after the password was typed matter
        field("Password", "secret123")
        check(t.wait_for("wasn't sent: if", 10), "it's soju, and its certificate is pointed out")
        check("It's soju" in t.text(), "  what it is is known without logging in")
        check("CAP LS 302" in seen and not any("secret123" in l for l in seen), "the password wasn't sent")
        check(click_text("trust this certificate", 2), "the box to trust it")
        check(t.wait_for("the login works", 10), "ticked: checked, and the login works")
        check("PASS secret123" in seen, "  now it was sent")

        # another address: another certificate, not vouched for
        field("Address", f"127.0.0.1:{port2}")
        check(t.wait_for("wasn't sent: if", 10), "another address: asked again")
        check(seen2 and not any("secret123" in l for l in seen2), "  and it didn't get the password")
    finally:
        if fails:
            print(t.text())
            print(seen, seen2)
        t.stop()
    sys.exit(1 if fails else 0)


main()
