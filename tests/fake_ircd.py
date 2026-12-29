#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Tiny fake IRC server for smoke tests.

Accepts one client, does the registration dance, lets it join any channel,
echoes a canned reply to PRIVMSGs and logs every client line to --log.
Exits when the client sends QUIT or disconnects.
"""
import argparse
import datetime
import socket
import sys

p = argparse.ArgumentParser()
p.add_argument("--port", type=int, default=0)
p.add_argument("--log", required=True)
p.add_argument("--portfile", required=True)
p.add_argument("--demo", action="store_true",
               help="fill joined channels with users and chatter (for screenshots)")
p.add_argument("--showcase", action="store_true",
               help="a believable network for the README screenshot: "
                    "several channels with their own people and conversation")
p.add_argument("--timeout", type=int, default=60)
p.add_argument("--script",
               help="a file of raw lines sent after the first JOIN ({nick} is the client's nick)")
p.add_argument("--script-after",
               help="send --script after this channel's JOIN instead of the first")
p.add_argument("--caps", default="",
               help="capabilities to offer (echo-message makes it echo our PRIVMSGs back)")
p.add_argument("--isupport", default="",
               help="more 005 tokens, e.g. soju.im/FILEHOST=http://127.0.0.1:8766/upload")
p.add_argument("--targets", default="",
               help="nicks CHATHISTORY TARGETS answers with (who wrote while we were away)")
p.add_argument("--history-pages", type=int, default=0,
               help="answer CHATHISTORY BEFORE with this many pages of 3 older lines")
p.add_argument("--after-lines", type=int, default=0,
               help="CHATHISTORY AFTER: this many missed lines in all, sent a page (the"
                    " limit asked for) at a time, each with a msgid")
p.add_argument("--after-events", action="store_true",
               help="every other one of them isn't a message: someone joining (draft/event-playback)")
p.add_argument("--after-inclusive", action="store_true",
               help="CHATHISTORY AFTER a timestamp sends the lines of that second again (a server"
                    " that keeps milliseconds, asked in whole seconds)")
p.add_argument("--no-msgid", action="store_true",
               help="the missed lines carry no msgid")
p.add_argument("--metadata-unknown", action="store_true",
               help="draft/metadata-2 is offered, and METADATA is an unknown command: a bouncer"
                    " that passes it on to a network without it")
p.add_argument("--metadata-own-keys", action="store_true",
               help="draft/metadata-2 with keys of the server's own only (soju): a METADATA SUB"
                    " of any other key is refused, one FAIL a key")
a = p.parse_args()

DEMO_USERS = ["~founder", "&admin", "@alice", "@carol", "%helper", "+bob", "+dave",
              "erin", "frank", "grace", "heidi", "ivan", "judy", "mallory", "oscar"]


def demo_chatter(nick, chan):
    c = "\x03"
    b = "\x02"
    return [
        f":alice!a@example.org PRIVMSG {chan} :morning everyone",
        f":bob!b@example.org PRIVMSG {chan} :hey {nick}, did you try the new build?",
        f":carol!c@example.org PRIVMSG {chan} :\x01ACTION waves\x01",
        f":dave!d@example.org PRIVMSG {chan} :{c}04red{c} {c}03green{c} {c}12blue{c} and {b}bold{b} text",
        f":erin!e@example.org PRIVMSG {chan} :see https://hexchat.github.io for docs",
        f":newbie!n@example.org JOIN {chan}",
        f":frank!f@example.org PART {chan} :bye",
        f":alice!a@example.org MODE {chan} +v erin",
        f":grace!g@example.org PRIVMSG {chan} :a much longer line to show how wrapping works in the text box when the message is wider than the window, it should wrap and indent nicely under the nick column",
        f":bob!b@example.org NOTICE {nick} :private notice to you",
        f":heidi!h@example.org PRIVMSG {nick} :hi, this is a query",
    ]


def demo_names(nick):
    return " ".join(["@" + nick] + DEMO_USERS)


# --showcase: each channel has a topic, people and a conversation. Each
# line carries a server-time tag (IRCv3) for its HH:MM, so the timestamps
# read like a real afternoon instead of all being the same minute.
SHOWCASE = {
    "#nexchat": {
        "topic": "HexChat, continued | Be kind, be patient",
        "setter": "maya",
        "users": ["~maya", "@rin", "@tobias", "%kestrel", "+lena", "+dmitri", "ana", "felix",
                  "guest_4821", "jonas", "kai", "marguerite", "noor", "priya", "sam", "theo",
                  "ugo", "wren", "yusuf", "zoe"],
        "lines": [
            ("13:57", ":wren!wren@home.example PRIVMSG #nexchat :morning all"),
            ("13:58", ":kai!kai@tokyo.example PRIVMSG #nexchat :evening from tokyo \U0001f319"),
            ("14:02", ":lena!lena@berlin.example PRIVMSG #nexchat :just built it on my mac, the global menu bar is a nice touch"),
            ("14:02", ":tobias!tobias@tobias.dev PRIVMSG #nexchat :Cmd-, opens preferences too \u2014 feels native"),
            ("14:03", ":dmitri!dmitri@spb.example PRIVMSG #nexchat :does it still read my old \x02colors.conf\x02?"),
            ("14:03", ":rin!rin@staff.nexchat PRIVMSG #nexchat :dmitri: yes, HexChat configs are copied over on first start, and the palette follows dark mode unless you picked your own"),
            ("14:04", ":ana!ana@lisbon.example JOIN #nexchat"),
            ("14:04", ":kestrel!kestrel@moderator PRIVMSG #nexchat :welcome ana \x0303o/\x03"),
            ("14:05", ":ana!ana@lisbon.example PRIVMSG #nexchat :hi! is fishlim still bundled?"),
            ("14:05", ":maya!maya@staff.nexchat PRIVMSG #nexchat :\x01ACTION nods \u2014 FiSHLiM, Sysinfo and Checksum ship in the app bundle\x01"),
            ("14:06", ":felix!felix@cafe.example PRIVMSG #nexchat :zooming with ctrl+scroll keeps the nick column straight now \U0001f44c"),
            ("14:07", ":theo!theo@mobile.example QUIT :Ping timeout: 240 seconds"),
            ("14:07", ":lena!lena@berlin.example PRIVMSG #nexchat :startup is quick too, and \x0310NEXCHAT_TIMING=1\x03 shows where the time goes"),
            ("14:08", ":tobias!tobias@tobias.dev PRIVMSG #nexchat :\x0304\x02heads up:\x02\x03 please test the new build and file issues on github"),
            ("14:08", ":noor!noor@uni.example PRIVMSG #nexchat :scripts too? my old perl stuff uses HexChat:: everywhere"),
            ("14:09", ":rin!rin@staff.nexchat PRIVMSG #nexchat :noor: both HexChat:: and Nexchat:: work, same for python and lua"),
            ("14:09", ":rin!rin@staff.nexchat MODE #nexchat +v ana"),
            ("14:10", ":marguerite!m@paris.example PRIVMSG #nexchat :the tree on the left + user list on the right, exactly how I like it"),
            ("14:10", ":jonas!jonas@oslo.example PRIVMSG #nexchat :\x0312\x1fhttps://github.com/1ay1/nexchat/issues\x1f\x03 is where bugs go, right?"),
            ("14:11", ":kestrel!kestrel@moderator PRIVMSG #nexchat :jonas: yep"),
            ("14:11", ":priya!priya@sf.example PRIVMSG #nexchat :{nick}: how does it follow dark mode, polling?"),
        ],
    },
    "#gtk": {
        "topic": "GTK development | https://docs.gtk.org | No support for GTK 2",
        "setter": "ebassi",
        "users": ["@ebassi", "@mclasen", "+otte", "alice", "bilal", "cora", "gwen"],
        "lines": [
            ("13:51", ":otte!otte@gnome PRIVMSG #gtk :the new renderer handles that path fine"),
            ("13:52", ":bilal!bilal@gnome PRIVMSG #gtk :anyone seen popovers misplaced on multi-monitor macOS?"),
        ],
    },
    "#linux": {
        "topic": "Linux support | Ask, don't ask to ask | No distro wars",
        "setter": "op",
        "users": ["@op", "+helper", "user1", "user2", "user3"],
        "lines": [
            ("13:40", ":helper!h@help PRIVMSG #linux :try journalctl -b -1 to see the previous boot"),
        ],
    },
}
SHOWCASE_QUERY = [
    ("13:58", ":rin!rin@staff.nexchat PRIVMSG {nick} :hey, can you look at the release checklist when you get a sec?"),
    ("13:59", ":rin!rin@staff.nexchat PRIVMSG {nick} :no rush"),
]


# the connection-time lines a client prints itself ("Now talking on",
# the topic) carry no tag; stamp them at the start of the scene
SHOWCASE_JOIN_TIME = "13:56"
# 333's topic time: a fixed date, so the README screenshot doesn't carry
# the day it was taken
SHOWCASE_TOPIC_SET = 1767225600   # 2026-01-01


def showcase_join(chan):
    """the channel a showcase JOIN gets: (topic, setter, names, lines)"""
    c = SHOWCASE.get(chan.lower())
    if not c:
        return (f"Welcome to {chan}", "op", [], [])
    return (c["topic"], c["setter"], c["users"], c["lines"])


def tagged(when, line):
    """a server-time tag (IRCv3) for HH:MM today, so the client stamps
    the line with that time instead of now"""
    h, m = map(int, when.split(":"))
    t = datetime.datetime.now(datetime.timezone.utc).astimezone()
    t = t.replace(hour=h, minute=m, second=0, microsecond=0).astimezone(datetime.timezone.utc)
    return "@time=" + t.strftime("%Y-%m-%dT%H:%M:%S.000Z") + " " + line

srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", a.port))
srv.listen(1)
srv.settimeout(a.timeout)
with open(a.portfile, "w") as f:
    f.write(str(srv.getsockname()[1]))

conn, _ = srv.accept()
conn.settimeout(a.timeout)
log = open(a.log, "w", buffering=1, encoding="utf-8")  # not the system's (cp1252 on Windows)
nick = "*"
echo = False
negotiating = held = False
meta = False        # draft/metadata-2 was asked for
# target -> {key: value}: what people say about themselves, and what METADATA SET stored
metadata = {"bob": {"display-name": "Bob the Builder", "avatar": "https://example.org/bob.png"}}
answer = None       # the lines answering a labelled command (labeled-response), else None
batches = 0
buf = b""


def send(line):
    # bytes go out as they are (tests send broken UTF-8 on purpose)
    if answer is not None:
        answer.append(line)
        return
    if isinstance(line, bytes):
        conn.sendall(line + b"\r\n")
    else:
        conn.sendall((line + "\r\n").encode())


def with_tag(tag, line):
    """line with one more message tag (a line that is in a batch already
    stays in that one)"""
    if isinstance(line, bytes):
        line = line.decode(errors="replace")
    if line.startswith("@"):
        if tag.startswith("batch=") and "batch=" in line.split(" ", 1)[0]:
            return line
        return "@" + tag + ";" + line[1:]
    return "@" + tag + " " + line


def flush_answer(label):
    """labeled-response: one line carries the label, several go in a batch
    that does, none is an ACK"""
    global answer, batches
    lines, answer = answer, None
    if not lines:
        send(f"@label={label} :fake ACK")
    elif len(lines) == 1:
        send(with_tag(f"label={label}", lines[0]))
    else:
        batches += 1
        ref = f"lr{batches}"
        send(f"@label={label} :fake BATCH +{ref} labeled-response")
        for l in lines:
            send(with_tag(f"batch={ref}", l))
        send(f":fake BATCH -{ref}")


try:
    while True:
        data = conn.recv(4096)
        if not data:
            break
        buf += data
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            line = raw.decode(errors="replace").rstrip("\r")
            log.write(line + "\n")
            label = None
            if line.startswith("@"):
                tags, _, line = line.partition(" ")
                for t in tags[1:].split(";"):
                    if t.startswith("label="):
                        label = t[6:]
                if label is not None:
                    answer = []
            parts = line.split(" ")
            cmd = parts[0].upper()
            if cmd == "CAP" and len(parts) > 1 and parts[1] == "LS":
                negotiating = True
                caps = (a.caps + " server-time").strip() if a.showcase else a.caps
                send(f":fake CAP * LS :{caps}")
            elif cmd == "CAP" and len(parts) > 2 and parts[1] == "REQ":
                send(f":fake CAP * ACK {' '.join(parts[2:])}")
                if "echo-message" in line:
                    echo = True
                if "draft/metadata-2" in line:
                    meta = True
            elif cmd == "PRIVMSG" and echo:
                send(f":{nick}!u@h {line}")
            elif cmd == "WHOIS" and len(parts) > 1:
                who = parts[1]
                if who == "nobody":
                    send(f":fake 401 {nick} {who} :No such nick/channel")
                else:
                    send(f":fake 311 {nick} {who} user host.example * :Real Name")
                    for k, v in metadata.get(who, {}).items():
                        send(f":fake 760 {nick} {who} {k} * :{v}")
                    send(f":fake 318 {nick} {who} :End of /WHOIS list.")
            elif cmd == "METADATA" and a.metadata_unknown:
                send(f":fake 421 {nick} METADATA :Unknown command")
            elif cmd == "METADATA" and len(parts) >= 3:
                target = nick if parts[1] == "*" else parts[1]
                sub = parts[2].upper()
                have = metadata.setdefault(target, {})
                if sub == "SUB":
                    if a.metadata_own_keys:
                        for key in parts[3:]:
                            send(f":fake FAIL METADATA KEY_INVALID {key} :Invalid key")
                    else:
                        send(f":fake 770 {nick} {' '.join(parts[3:])}")
                elif sub == "SET" and len(parts) >= 4:
                    key = parts[3]
                    value = " ".join(parts[4:])[1:] if len(parts) > 4 else ""
                    if value:
                        have[key] = value
                        send(f":fake 761 {nick} {target} {key} * :{value}")
                    else:
                        have.pop(key, None)
                        send(f":fake 766 {nick} {target} {key} :key not set")
                elif sub in ("LIST", "GET", "SYNC"):
                    batches += 1
                    ref = f"md{batches}"
                    send(f":fake BATCH +{ref} metadata {target}")
                    for key in (parts[3:] if sub == "GET" else list(have)):
                        if key not in have:
                            send(f"@batch={ref} :fake 766 {nick} {target} {key} :key not set")
                        elif sub == "SYNC":
                            send(f"@batch={ref} :fake METADATA {target} {key} * :{have[key]}")
                        else:
                            send(f"@batch={ref} :fake 761 {nick} {target} {key} * :{have[key]}")
                    send(f":fake BATCH -{ref}")
            elif cmd == "CHATHISTORY" and len(parts) >= 3 and parts[1].upper() == "TARGETS":
                send(":fake BATCH +ht draft/chathistory-targets")
                for who in a.targets.split():
                    send(f"@batch=ht :fake CHATHISTORY TARGETS {who} 2026-01-01T10:02:00.000Z")
                send(":fake BATCH -ht")
            elif cmd == "CHATHISTORY" and len(parts) >= 3 and parts[1].upper() == "BEFORE":
                # scrolled up: --history-pages pages of older lines, then none
                target = parts[2]
                send(f":fake BATCH +hb chathistory {target}")
                if a.history_pages > 0:
                    page = a.history_pages
                    a.history_pages -= 1
                    for i in range(3):
                        t = f"2025-12-{page:02d}T10:0{i}:00.000Z"
                        send(f"@batch=hb;time={t} :older!u@h PRIVMSG {target} :older-p{page}-{i}")
                send(":fake BATCH -hb")
            elif cmd == "CHATHISTORY" and len(parts) >= 5 and parts[1].upper() == "AFTER" and a.after_lines:
                # missed lines m0..mN-1, a page at a time from the msgid (or the
                # start, for a timestamp) as many as asked
                target, ref, limit = parts[2], parts[3], int(parts[4])
                start = 0
                if ref.startswith("msgid=m"):
                    start = int(ref.split("=m", 1)[1]) + 1
                elif ref.startswith("timestamp=2026-01-02T"):
                    # line n is n seconds into that day
                    h, m, s = ref.split("T", 1)[1][:8].split(":")
                    start = int(h) * 3600 + int(m) * 60 + int(s) + (0 if a.after_inclusive else 1)
                send(f":fake BATCH +ha chathistory {target}")
                for n in range(start, min(start + limit, a.after_lines)):
                    t = "2026-01-02T%02d:%02d:%02d.000Z" % (n // 3600 % 24, n // 60 % 60, n % 60)
                    mid = "" if a.no_msgid else f";msgid=m{n}"
                    if a.after_events and n % 2:
                        send(f"@batch=ha;time={t}{mid} :passerby{n}!u@h JOIN {target}")
                    else:
                        send(f"@batch=ha;time={t}{mid} :bob!u@h PRIVMSG {target} :missed-{n}")
                send(":fake BATCH -ha")
            elif cmd == "CHATHISTORY" and len(parts) >= 3:
                # three old lines in a batch, the middle one naming us
                target = parts[2]
                send(f":fake BATCH +h1 chathistory {target}")
                peer = "old1" if target.startswith("#") else target
                for t, who, msg in [("2026-01-01T10:00:00.000Z", peer, "history-line-one"),
                                    ("2026-01-01T10:01:00.000Z", "old2" if target.startswith("#") else peer, f"history mention {nick}"),
                                    ("2026-01-01T10:02:00.000Z", "old3" if target.startswith("#") else peer, "history-line-three")]:
                    send(f"@batch=h1;time={t} :{who}!u@h PRIVMSG {target if target.startswith('#') else nick} :{msg}")
                send(":fake BATCH -h1")
            elif cmd == "NICK":
                nick = parts[1]
            elif cmd == "USER" and negotiating:
                held = True         # as every server: the welcome waits for CAP END
            elif cmd == "USER" or (cmd == "CAP" and line.upper().startswith("CAP END") and held):
                negotiating = held = False
                send(f":fake 001 {nick} :Welcome to the fake network {nick}")
                net = "Libera.Chat" if a.showcase else "Fake"
                send(f":fake 005 {nick} CHANTYPES=# PREFIX=(qaohv)~&@%+ CHANMODES=b,k,l,imnpst NETWORK={net} :are supported")
                if a.isupport:
                    send(f":fake 005 {nick} {a.isupport} :are supported")
                send(f":fake 376 {nick} :End of MOTD")
                if a.showcase:
                    for when, l in SHOWCASE_QUERY:
                        send(tagged(when, l.format(nick=nick)))
            elif cmd == "PING":
                send(f":fake PONG fake {parts[1] if len(parts) > 1 else ''}")
            elif cmd == "AWAY":
                if len(parts) > 1 and parts[1].lstrip(":"):
                    send(f":fake 306 {nick} :You have been marked as being away")
                else:
                    send(f":fake 305 {nick} :You are no longer marked as being away")
            elif cmd == "JOIN":
                for chan in parts[1].split(","):
                    if a.showcase:
                        topic, setter, users, lines = showcase_join(chan)
                        at = SHOWCASE_JOIN_TIME
                        set_at = SHOWCASE_TOPIC_SET
                        send(tagged(at, f":{nick}!u@h JOIN {chan}"))
                        send(tagged(at, f":fake 332 {nick} {chan} :{topic}"))
                        send(tagged(at, f":fake 333 {nick} {chan} {setter} {set_at}"))
                        send(f":fake 353 {nick} = {chan} :{' '.join(['@' + nick] + users)}")
                        send(f":fake 366 {nick} {chan} :End of NAMES")
                        for when, l in lines:
                            send(tagged(when, l.format(nick=nick)))
                        continue
                    send(f":{nick}!u@h JOIN {chan}")
                    if a.demo:
                        send(f":fake 332 {nick} {chan} :Welcome to {chan} | be nice | https://example.org")
                        send(f":fake 333 {nick} {chan} alice 1700000000")
                        send(f":fake 353 {nick} = {chan} :{demo_names(nick)}")
                    else:
                        send(f":fake 332 {nick} {chan} :fake topic")
                        send(f":fake 353 {nick} = {chan} :@{nick} bob")
                    send(f":fake 366 {nick} {chan} :End of NAMES")
                    if meta:
                        # what the people here say about themselves
                        send(f":fake BATCH +mj metadata {chan}")
                        for k, v in metadata.get("bob", {}).items():
                            send(f"@batch=mj :fake METADATA bob {k} * :{v}")
                        send(":fake BATCH -mj")
                    if a.script and (not a.script_after or a.script_after == chan):
                        with open(a.script, "rb") as f:
                            for l in f.read().splitlines():
                                # {nick} filled in; everything else byte for byte
                                send(l.replace(b"{nick}", nick.encode()))
                        a.script = None
                    if a.demo:
                        for l in demo_chatter(nick, chan):
                            send(l)
            elif cmd == "PART" and len(parts) >= 2:
                for chan in parts[1].split(","):
                    send(f":{nick}!u@h PART {chan} :bye")
            elif cmd == "MODE" and len(parts) == 2 and parts[1].startswith("#"):
                send(f":fake 324 {nick} {parts[1]} +nt")
            elif cmd == "MODE" and len(parts) == 3 and parts[2] in ("+b", "b"):
                if a.demo:
                    send(f":fake 367 {nick} {parts[1]} *!*@spam.example alice 1700000000")
                    send(f":fake 367 {nick} {parts[1]} troll!*@* bob 1710000000")
                send(f":fake 368 {nick} {parts[1]} :End of Channel Ban List")
            elif cmd == "LIST":
                send(f":fake 321 {nick} Channel :Users  Name")
                if a.demo:
                    for chan, users, topic in [("#nexchat", 16, "Welcome to #nexchat | be nice"),
                                               ("#help", 42, "Ask your question, then wait"),
                                               ("#linux", 1203, "Linux support | no distro wars"),
                                               ("#offtopic", 7, "")]:
                        send(f":fake 322 {nick} {chan} {users} :{topic}")
                send(f":fake 323 {nick} :End of /LIST")
            elif cmd == "PRIVMSG" and not a.demo:
                target = parts[1]
                send(f":bob!b@h PRIVMSG {target} :pong-reply")
            elif cmd == "QUIT":
                send(":fake ERROR :Closing link")
                raise SystemExit(0)
            if label is not None:
                flush_answer(label)
except (socket.timeout, ConnectionError):
    pass
finally:
    conn.close()
    log.close()
