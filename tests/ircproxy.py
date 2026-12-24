#!/usr/bin/env python3
"""A TCP proxy that writes down both directions (C: / S:), for looking at
what a real server says. usage: ircproxy.py LISTEN_PORTFILE UPSTREAM_PORT LOG"""
import socket, sys, threading

portfile, up, logpath = sys.argv[1], int(sys.argv[2]), sys.argv[3]
srv = socket.socket(); srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", 0)); srv.listen(1); srv.settimeout(30)
open(portfile, "w").write(str(srv.getsockname()[1]))
log = open(logpath, "w", buffering=1, encoding="utf-8")
c, _ = srv.accept()
u = socket.create_connection(("127.0.0.1", up))

def pump(a, b, tag):
    buf = b""
    try:
        while True:
            d = a.recv(4096)
            if not d:
                break
            b.sendall(d)
            buf += d
            while b"\n" in buf:
                l, buf = buf.split(b"\n", 1)
                log.write(tag + l.decode(errors="replace").rstrip("\r") + "\n")
    except OSError:
        pass
    try:
        b.shutdown(socket.SHUT_WR)
    except OSError:
        pass

t = threading.Thread(target=pump, args=(u, c, "S: "), daemon=True); t.start()
pump(c, u, "C: ")
t.join(2)
