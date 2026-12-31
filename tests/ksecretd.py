#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Becomes KDE's ksecretd with its wallet made and open, the way PAM starts it
at a login: the wallet's key comes in a pipe and the environment over a socket,
so there's no dialog. For tests/keyring.sh, which gives it folders of its own."""
import os
import socket

key, key_in = os.pipe()
os.write(key_in, bytes(range(56)))
os.close(key_in)
path = os.path.join(os.environ["XDG_RUNTIME_DIR"], "kwallet.socket")
listening = socket.socket(socket.AF_UNIX)
listening.bind(path)
listening.listen(1)
with socket.socket(socket.AF_UNIX) as c:       # it waits in the queue until ksecretd takes it
    c.connect(path)
    c.sendall("".join(f"{k}={v}\n" for k, v in os.environ.items() if "\n" not in v).encode())
for fd in (key, listening.fileno()):
    os.set_inheritable(fd, True)
os.environ["PAM_KWALLET5_LOGIN"] = path
os.execvp("ksecretd", ["ksecretd", "--pam-login", str(key), str(listening.fileno())])
