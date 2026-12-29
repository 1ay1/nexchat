#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""No process to connect with (fork fails): said so, not "connecting" for
ever, and /discon after it doesn't kill the client (kill(0) is the
whole process group).
macOS only: there a limit of 1 process stops fork() but not threads; on
Linux it stops both, and as root neither.
usage: tests/connect-fail.py path/to/nexchat-text
"""
import os, subprocess, sys, tempfile, time

if sys.platform != "darwin" or os.getuid() == 0:
    print("connect-fail: skipped (macOS, not root)")
    sys.exit(77)

import resource    # Windows has none

cfg = tempfile.mkdtemp()
open(os.path.join(cfg, "hexchat.conf"), "w").write("gui_slist_skip = 1\nirc_nick1 = me\n")
p = subprocess.Popen([os.path.abspath(sys.argv[1]), "-n", "-a", "-d", cfg], stdin=subprocess.PIPE,
                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True,
                     preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_NPROC, (1, 1)))
time.sleep(1)
for l in ("/server 127.0.0.1 1", "/discon", "/echo still-here", "/killall"):
    try:
        p.stdin.write((l + "\n").encode())
        p.stdin.flush()
    except BrokenPipeError:
        break
    time.sleep(0.5)
try:
    out = p.communicate(timeout=5)[0].decode(errors="replace")
except subprocess.TimeoutExpired:
    p.kill()
    out = p.communicate()[0].decode(errors="replace")

fail = 0
for ok, what in ((os.strerror(35) in out, "the reason is shown"),
                 ("still-here" in out, "the client survives /discon"),
                 (p.returncode == 0, "and quits normally")):
    print(("ok:   " if ok else "FAIL: ") + what)
    fail += not ok
if fail:
    print("exit:", p.returncode)
    print(out[-1500:])
sys.exit(1 if fail else 0)
