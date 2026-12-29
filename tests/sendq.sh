#!/bin/sh
# SPDX-License-Identifier: MIT
# How long what you type waits to go out (the send queue, net_throttle on as
# it is by default), against the fake server through a proxy that times every
# line. Joins six channels at once, then says a line in the last: each
# channel's MODE, WHO, CHATHISTORY and MARKREAD are in the queue by then.
#   the message goes out within a second of being typed
#   nothing is held back while logging in
#   the queue never sends faster than the server is known to take
#   what was missed comes before who is in the channel, once lines wait
# usage: tests/sendq.sh path/to/nexchat-text
set -eu
bin=$1
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
ircd= proxy=
trap 'kill $ircd $proxy 2>/dev/null || true; rm -rf "$tmp"' EXIT

fail=0
ok() { echo "ok:   $1"; }
bad() { echo "FAIL: $1"; fail=1; }
# the time (s) of the first line the client sent that matches
at() { grep -m1 -- " C: $1" "$tmp/wire.log" | awk '{print $1}'; }
before() { awk -v a="${1:-999}" -v b="$2" 'BEGIN { exit !(a + 0 < b + 0) }'; }
dump() { echo "--- wire (client)"; grep ' C: ' "$tmp/wire.log" | grep -v 'PONG' | head -70; echo "--- client"; tail -15 "$tmp/client.log"; }

run () # caps, more of hexchat.conf
{
	kill $ircd $proxy 2>/dev/null || true; wait $ircd $proxy 2>/dev/null || true
	rm -f "$tmp/port" "$tmp/pport"
	python3 "$here/fake_ircd.py" --log "$tmp/server.log" --portfile "$tmp/port" --caps "$1" &
	ircd=$!
	i=0; while [ ! -s "$tmp/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
	python3 "$here/ircproxy.py" "$tmp/pport" "$(cat "$tmp/port")" "$tmp/wire.log" times &
	proxy=$!
	i=0; while [ ! -s "$tmp/pport" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
	rm -rf "$tmp/cfg"; mkdir -p "$tmp/cfg"
	printf 'irc_nick1 = quick\ntext_replay = 0\n%s\n' "$2" > "$tmp/cfg/hexchat.conf"
	{
		sleep 1.5; echo "/join #a,#b,#c,#d,#e,#f"; sleep 1.5
		echo "typed-right-after-joining"
		sleep 5; echo "/whois bob"
		sleep 2; echo "/quit bye"; sleep 1
	} | timeout 25 "$bin" -n -d "$tmp/cfg" "irc://127.0.0.1:-$(cat "$tmp/pport")/" > "$tmp/client.log" 2>&1 || true
}

caps="batch server-time message-tags echo-message draft/chathistory draft/event-playback draft/read-marker draft/metadata-2 labeled-response"

run "$caps" ""
end=$(at 'CAP END'); join=$(at '.*JOIN #a'); said=$(at '.*PRIVMSG #[a-f] :typed-right-after-joining'); whois=$(at '.*WHOIS bob')
before "$end" 1.0 && ok "logging in isn't held back (CAP END at ${end}s)" || bad "CAP END went out at ${end:-never}s"
before "$join" 2.5 && ok "the join typed at 1.5s goes out at once (${join}s)" || bad "JOIN went out at ${join:-never}s, typed at 1.5s"
before "$said" 4.3 && ok "a line typed at 3s, with six channels' questions queued, goes out within a second (${said}s)" \
	|| bad "the line typed at 3s went out at ${said:-never}s"
before "$whois" 9.3 && ok "and so does a command typed at 8s (${whois}s)" || bad "/whois typed at 8s went out at ${whois:-never}s"
# never faster than the server takes: after the first burst, a second a line
n=$(grep ' C: ' "$tmp/wire.log" | awk -v from="${end:-0}" '$1 > from && $1 <= from + 6' | grep -vc 'PONG' || true)
[ "$n" -le 16 ] && ok "no flood: $n lines in the six seconds after logging in" || bad "$n lines in six seconds: that floods"
# once there's a queue: what you'd see before the program's own books
h=$(at 'CHATHISTORY LATEST #f'); w=$(at 'WHO #d')
before "$h" "${w:-999}" && ok "what was missed in the last channel (${h}s) is asked before who is in the fourth (${w:-later})" \
	|| bad "history of #f at ${h:-never}s, WHO #d at ${w:-never}s"
[ $fail -eq 0 ] || { dump; exit 1; }

echo "sendq: ok"
