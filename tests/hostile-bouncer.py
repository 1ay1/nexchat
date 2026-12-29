#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A server that says it's a bouncer (anyone can) and names its networks so
that they would add lines to servlist.conf: a connect command, which runs
at the next start, /exec and all.
1. newlines in a network's name, address, nick
2. a name so long that the file's reader would take its end for a new line
3. a nick longer than the client's room for one
usage: tests/hostile-bouncer.py path/to/nexchat-text
"""
import os, subprocess, sys, tempfile, time

binp = os.path.abspath(sys.argv[1])
here = os.path.dirname(os.path.abspath(__file__))
tmp = tempfile.mkdtemp()
cfg = os.path.join(tmp, "cfg")
os.mkdir(cfg)
conf = os.path.join(cfg, "servlist.conf")
canary = os.path.join(tmp, "canary")
fail = 0


def check(ok, what):
    global fail
    print(("ok:   " if ok else "FAIL: ") + what)
    fail += not ok


evil = r"C=exec\stouch\s" + canary.replace("\\", "/")
# "N=Evil/" + name: evil starts where a 2 KB read of the line would end
longname = "L" * (2045 - len("N=Evil/")) + evil
script = os.path.join(tmp, "script")
with open(script, "w") as f:
    f.write(":fake BATCH +l soju.im/bouncer-networks\n@batch=l ")
    f.write(r"BOUNCER NETWORK 1 name=one\n" + evil + r"\nF=8;host=h.example\n" + evil
            + r";nickname=me" + "N" * 300 + r"\r\n" + evil + ";state=connected\n")
    f.write(f"@batch=l :fake BOUNCER NETWORK 2 name={longname};state=connected\n")
    f.write(":fake BATCH -l\n:bob!b@h PRIVMSG #t :after-bouncer\n")


def run(secs):
    """one start of the client against a fresh server; what it printed"""
    port = os.path.join(tmp, "port")
    if os.path.exists(port):
        os.unlink(port)
    ircd = subprocess.Popen([sys.executable, os.path.join(here, "fake_ircd.py"), "--log",
                             os.path.join(tmp, "server.log"), "--portfile", port, "--script", script, "--caps", "batch soju.im/bouncer-networks"])
    for _ in range(50):
        if os.path.exists(port) and open(port).read().strip():
            break
        time.sleep(0.1)
    # the entry connects by itself (F=8); its address is this server's
    lines = open(conf).read().split("\n") if os.path.exists(conf) else \
        ["v=2.16.2", "", "N=Evil", "I=me", "U=me", "F=8", "D=0", "S=", "J=#t", ""]
    addr = "S=127.0.0.1/" + open(port).read().strip()
    open(conf, "w").write("\n".join(addr if l.startswith("S=") else l for l in lines))
    p = subprocess.Popen([binp, "-n", "-d", cfg], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, env=dict(os.environ, NEXCHAT_SERVLIST_SAVE="1"))
    time.sleep(secs)
    check(p.poll() is None, f"the client is still running after {secs} s")
    try:
        p.stdin.write(b"/quit\n")
        p.stdin.flush()
        out = p.communicate(timeout=5)[0]
    except (subprocess.TimeoutExpired, BrokenPipeError):
        p.kill()
        out = p.communicate()[0]
    ircd.kill()
    ircd.wait()
    return out.decode(errors="replace")


open(os.path.join(cfg, "hexchat.conf"), "w").write("net_throttle = 0\nirc_nick1 = me\ngui_slist_skip = 1\n")
out = run(3)
saved = open(conf).read()
check("after-bouncer" in out, "the client is up after the BOUNCER lines")
check("N=Evil/one" in saved and "N=Evil/LLL" in saved, "both networks are in the Network List")
check(not [l for l in saved.split("\n") if l.startswith("C=")], "no connect command in servlist.conf")
check("F=8" not in saved.split("N=Evil/", 1)[-1].split("\n"), "nor an entry that connects by itself")

# the next start reads that file, and writes back what it understood
run(3)
saved = open(conf).read()
check(not [l for l in saved.split("\n") if l.startswith("C=")], "still none after reading it back")
check(not os.path.exists(canary), "nothing was run")
if fail:
    print(out[-1500:])
    print("\n".join(l[:120] for l in saved.split("\n")))
sys.exit(1 if fail else 0)
