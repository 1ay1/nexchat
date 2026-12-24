#!/bin/sh
# Against Ergo, the real one (tests/bnc/lab.sh): what the fake server can only
# imitate.
#   labeled-response: an answer and an error in the channel they were asked in
#   chathistory: rejoining doesn't show the last line again (Ergo keeps
#   milliseconds, we ask after the whole second)
#   draft/metadata-2: a display name set, seen by someone else, listed; the
#   one of someone who joins later is asked for
# usage: tests/ergo-live.sh path/to/nexchat-text   (77 = Ergo not fetched)
set -eu
bin=$1
here=$(cd "$(dirname "$0")" && pwd)
. "$here/bnc/lab.sh"
bnc_have || { echo "ergo: not fetched (tests/bnc/fetch.sh), skipped"; exit 77; }
tmp=$(mktemp -d)
trap 'st=$?; bnc_stop; rm -rf "$tmp"; exit $st' EXIT
bnc_start "$tmp/lab"

fail=0
ok() { echo "ok:   $1"; }
bad() { echo "FAIL: $1"; fail=1; }
client() { if grep -q -- "$1" "$tmp/client.log"; then ok "$2"; else bad "$2"; fi; }
logof() { find "$tmp/cfg/logs" -type f -name "*$1*" 2>/dev/null | head -1; }
in_log() { f=$(logof "$1"); if [ -n "$f" ] && grep -q -- "$2" "$f"; then ok "$3"; else bad "$3"; fi; }
not_in_log() { f=$(logof "$1"); if [ -n "$f" ] && grep -q -- "$2" "$f"; then bad "$3"; else ok "$3"; fi; }
dump() { echo "--- client"; tail -60 "$tmp/client.log"; for f in $(find "$tmp/cfg/logs" -type f 2>/dev/null); do echo "--- $f"; tail -15 "$f"; done
	echo "--- wire"; grep -v 'PING\|PONG\| 00[2-5] \| 2[0-9][0-9] ' "$tmp/wire.log" | tail -80; }
wire() { if grep -q -- "$1" "$tmp/wire.log"; then ok "$2"; else bad "$2"; fi; }

mkdir -p "$tmp/cfg"
printf 'net_throttle = 0\nirc_nick1 = asker\nirc_user_name = asker\nirc_logging = 1\ntext_replay = 0\nirc_display_name = Asker of Things\n' > "$tmp/cfg/hexchat.conf"

# someone who is there the whole time, says a line when asked to, and writes
# down what it's told about other people (peer); and someone with a display
# name who comes into #other later (late)
cat > "$tmp/peer.py" <<'EOF'
import socket, sys, time
port, out, nick, wait, name = int(sys.argv[1]), sys.argv[2], sys.argv[3], float(sys.argv[4]), sys.argv[5]
time.sleep(wait)
s = socket.create_connection(("127.0.0.1", port)); f = s.makefile("rwb")
def w(l): f.write((l + "\r\n").encode()); f.flush()
w("CAP LS 302"); w("NICK " + nick); w("USER %s 0 * :%s" % (nick, nick))
w("CAP REQ :batch message-tags draft/metadata-2"); w("CAP END")
log = open(out, "w", buffering=1)
s.settimeout(40)
joined = False
try:
    for raw in f:
        line = raw.decode(errors="replace").rstrip()
        log.write(line + "\n")
        p = line.split(" ")
        if p[0].startswith("@"): p = p[1:]
        if p[0] == "PING": w("PONG " + p[1])
        if len(p) > 1 and p[1] == "001" and not joined:
            joined = True
            w("METADATA * SUB display-name")
            if name:
                w("METADATA * SET display-name :" + name)
            else:
                w("JOIN #live")
            w("JOIN #other")
        # asked aloud: said aloud
        if len(p) > 3 and p[1] == "PRIVMSG" and p[3] == ":say":
            w("PRIVMSG #live :" + " ".join(p[4:]))
except OSError:
    pass
EOF
python3 "$tmp/peer.py" "$ERGO_PORT" "$tmp/peer.log" peer 0 "" &
peer=$!
python3 "$tmp/peer.py" "$ERGO_PORT" "$tmp/late.log" late 5 "Late Comer" &
late=$!
# what goes over the wire between us and Ergo, written down
python3 "$here/ircproxy.py" "$tmp/pport" "$ERGO_PORT" "$tmp/wire.log" &
proxy=$!
trap 'st=$?; kill $peer $late $proxy 2>/dev/null || true; bnc_stop; rm -rf "$tmp"; exit $st' EXIT
i=0; while [ ! -s "$tmp/pport" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done

{
	sleep 1.5; echo "/join #live"; sleep 1; echo "/join #other"; sleep 1
	# asked in #other, a tab of its own
	echo "/whois peer"; echo "/whois nobody_at_all"
	sleep 0.7
	echo "/msg #live say the line before leaving"
	sleep 1
	echo "/part #live"; sleep 0.7; echo "/join #live"; sleep 2
	echo "/metadata peer"; echo "/metadata"
	sleep 0.7; echo "/displayname Changed Name"
	sleep 1; echo "/quit bye"; sleep 1
} | timeout 25 "$bin" -n -d "$tmp/cfg" "irc://127.0.0.1:-$(cat "$tmp/pport")/" > "$tmp/client.log" 2>&1 || true

caps=$(grep 'Capabilities acknowledged' "$tmp/client.log" | tr '\n' ' ')
case "$caps" in *labeled-response*) ok "Ergo: labeled-response is on";; *) bad "Ergo: labeled-response is on";; esac
wire '^C: @label=[0-9]* whois peer' "a command typed in a channel goes out with a label"
wire '^S: @label=[0-9]* :[^ ]* BATCH +[^ ]* labeled-response' "Ergo answers with a batch that carries it"
in_log '#other' 'peer' "a /whois typed in a channel is answered there"
in_log '#other' 'nobody_at_all' "and so is the error for someone who isn't there"
not_in_log 'server' 'nobody_at_all' "not in the server's tab"
# /part #live and /join #live were typed in #other: they're still #live's
in_log '#live' 'You have left channel' "leaving another channel from there is said in that channel"
not_in_log '#other' 'You have left channel\|Now talking on #live' "not where it was typed"
if grep -q 'said no' "$tmp/client.log"; then bad "not logged in: asking how persistence stands is refused aloud"
else ok "not logged in: nothing is said about persistence"; fi

wire '^S: .*batch=[^ ]* :peer![^ ]* PRIVMSG #live :the line before leaving' "rejoining: Ergo sends the last line again (asked after its whole second)"
n=$(grep -c 'the line before leaving' "$tmp/client.log" || true)
# ours going out, peer's saying it: twice; more would be the history's
[ "$n" -eq 2 ] && ok "and it isn't shown again" || bad "the last lines are shown $n times in all, want 2"
if grep -q 'asker (.*has joined\|asker (.*has left' "$tmp/client.log"; then bad "our own join and part are in the history"
else ok "our own join and part, which Ergo keeps too, aren't told to us"; fi

case "$caps" in
*draft/metadata-2*)
	ok "Ergo: draft/metadata-2 is on"
	wire '^S: .* 761 \* asker display-name' "Ergo sends what people in a channel have set as answers, when it's joined"
	n=$(grep -c 'asker .*display-name:' "$tmp/client.log" || true)
	[ "$n" -eq 2 ] && ok "which isn't said: only /metadata's list and /displayname's answer are" \
		|| bad "our display name is said $n times, want 2 (/metadata, /displayname)"
	client 'asker .*display-name:.* Asker of Things' "/metadata lists ours, set on connecting"
	client 'peer has set nothing' "and says so of someone with nothing"
	client 'asker .*display-name:.* Changed Name' "/displayname changes it"
	grep -q '761 \* asker display-name \* :Changed Name\|METADATA asker display-name .*Changed Name' "$tmp/peer.log" \
		&& ok "and someone in the channel is told" || bad "someone in the channel is told of the new display name"
	wire '^C: METADATA late SYNC' "someone who joins later is asked about"
	wire '^S: .* 76[01] [^ ]* late display-name \* :Late Comer\|^S: .*METADATA late display-name \* :Late Comer' \
		"and what they had set comes"
	if grep -q 'Late Comer' "$tmp/client.log"; then bad "what a newcomer has set is said in a tab"; else ok "quietly"; fi
	;;
*) echo "note: this Ergo has no draft/metadata-2";;
esac

[ $fail -eq 0 ] || { dump; echo "--- peer"; tail -30 "$tmp/peer.log"; exit 1; }
echo "ergo-live: ok"
