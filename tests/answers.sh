#!/bin/sh
# Answers in the tab that asked (labeled-response), against the fake server:
#   a command typed in a channel goes out labelled; its answer (a batch, or
#   one line for an error) is logged in that channel, not in the server's tab
#   a command with nothing to say (ACK) says nothing
#   what is said isn't labelled; nor is anything with irc_answers_here off,
#   or on a server without labeled-response
# usage: tests/answers.sh path/to/nexchat-text
set -eu
bin=$1
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
ircd=
trap 'kill $ircd 2>/dev/null || true; rm -rf "$tmp"' EXIT

fail=0
ok() { echo "ok:   $1"; }
bad() { echo "FAIL: $1"; fail=1; }
server() { if grep -q -- "$1" "$tmp/server.log"; then ok "$2"; else bad "$2"; fi; }
no_server() { if grep -q -- "$1" "$tmp/server.log"; then bad "$2"; else ok "$2"; fi; }
# the channel's log, and the logs of every other tab. The first channel
# joined takes the server's tab, so it's the second that is a tab of its own
chan() { find "$tmp/cfg/logs" -type f -name '*#u*' 2>/dev/null | head -1; }
others() { find "$tmp/cfg/logs" -type f ! -name '*#u*' 2>/dev/null; }
in_chan() { if [ -n "$(chan)" ] && grep -q -- "$1" "$(chan)"; then ok "$2"; else bad "$2"; fi; }
not_elsewhere() { if others | xargs grep -q -- "$1" 2>/dev/null; then bad "$2"; else ok "$2"; fi; }
elsewhere() { if others | xargs grep -q -- "$1" 2>/dev/null; then ok "$2"; else bad "$2"; fi; }
dump() { echo "--- server"; grep -v '^PING\|^PONG' "$tmp/server.log" | tail -20; echo "--- client"; tail -30 "$tmp/client.log"
	for f in $(find "$tmp/cfg/logs" -type f 2>/dev/null); do echo "--- $f"; tail -12 "$f"; done; }

run () # caps, more of hexchat.conf
{
	kill $ircd 2>/dev/null || true; wait $ircd 2>/dev/null || true
	: > "$tmp/server.log"; rm -f "$tmp/port"
	python3 "$here/fake_ircd.py" --log "$tmp/server.log" --portfile "$tmp/port" --caps "$1" &
	ircd=$!
	i=0; while [ ! -s "$tmp/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
	rm -rf "$tmp/cfg"; mkdir -p "$tmp/cfg"
	printf 'net_throttle = 0\nirc_nick1 = asker\nirc_logging = 1\ntext_replay = 0\n%s\n' "$2" > "$tmp/cfg/hexchat.conf"
	{
		sleep 1; echo "/join #t"; sleep 1; echo "/join #u"; sleep 1.5
		echo "/whois bob"; echo "/whois nobody"; echo "/say said aloud"; echo "/quote FROB the knob"
		sleep 1; echo "/quit bye"; sleep 1
	} | timeout 12 "$bin" -n -d "$tmp/cfg" "irc://127.0.0.1:-$(cat "$tmp/port")/" > "$tmp/client.log" 2>&1 || true
}

# ---- the server can say which answer is whose ----
run "batch message-tags labeled-response" ""
server 'CAP REQ :.*labeled-response' "labeled-response is asked for"
server '^@label=[0-9]* whois bob' "a command typed in a channel goes out with a label"
no_server '^@label.* PRIVMSG' "what is said doesn't"
no_server '^@label.* JOIN' "nor what is typed in the server's own tab"
in_chan 'host.example' "the answer (a batch) is in the channel it was asked in"
in_chan 'End of' "to its last line"
not_elsewhere 'host.example' "and not in the server's tab"
in_chan 'No such nick' "an error (one line) is there too"
not_elsewhere 'No such nick' "and nowhere else"
server '^@label=[0-9]* FROB the knob' "a command the client doesn't know is labelled as well"
if grep -q 'ACK' "$tmp/client.log"; then bad "ACK is shown"; else ok "a command with nothing to say (ACK) says nothing"; fi
[ $fail -eq 0 ] || { dump; exit 1; }

# ---- turned off: as HexChat ----
run "batch message-tags labeled-response" "irc_answers_here = 0"
no_server '^@label' "irc_answers_here off: nothing is labelled"
elsewhere 'host.example' "and the answer is in the server's tab"
[ $fail -eq 0 ] || { dump; exit 1; }

# ---- a server without it ----
run "batch message-tags" ""
no_server '^@label' "no labeled-response: nothing is labelled"
elsewhere 'host.example' "the answer is where it always was"
[ $fail -eq 0 ] || { dump; exit 1; }

echo "answers: ok"
