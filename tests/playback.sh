#!/bin/sh
# History with everything in it (draft/event-playback), against the fake server:
#   who came and went, modes, topics and kicks of back then are said at
#   their time and change nothing now; reactions land on their messages;
#   hidden joins stay hidden; a page of joins isn't the end of catching up
#   MSGREFTYPES=timestamp   pages are asked by time, never by msgid; the
#                           lines of the second asked from, sent again by a
#                           server that keeps milliseconds, are shown once
#   "@#chan" (STATUSMSG)    said in the channel, saying whom it was for
# usage: tests/playback.sh path/to/nexchat-text
set -eu
bin=$1
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
ircd=
trap 'kill $ircd 2>/dev/null || true; rm -rf "$tmp"' EXIT

fail=0
ok() { echo "ok:   $1"; }
bad() { echo "FAIL: $1"; fail=1; }
client() { if grep -q -- "$1" "$tmp/client.log"; then ok "$2"; else bad "$2"; fi; }
no_client() { if grep -q -- "$1" "$tmp/client.log"; then bad "$2"; else ok "$2"; fi; }
server() { if grep -q -- "$1" "$tmp/server.log"; then ok "$2"; else bad "$2"; fi; }
no_server() { if grep -q -- "$1" "$tmp/server.log"; then bad "$2"; else ok "$2"; fi; }
count() { grep -c -- "$1" "$2" || true; }
dump() { echo "--- client"; grep -v 'missed-' "$tmp/client.log" | tail -40; echo "--- server"; grep -v '^PING\|^PONG' "$tmp/server.log" | tail -20; }

# a line from before the missed ones, so there's something to ask after
printf '@time=2026-01-01T11:00:00.000Z :bob!b@h PRIVMSG #t :live-before\n' > "$tmp/script"

start_ircd () # caps, isupport, more arguments...
{
	caps=$1; isupport=$2; shift 2
	kill $ircd 2>/dev/null || true; wait $ircd 2>/dev/null || true
	: > "$tmp/server.log"; rm -f "$tmp/port"
	python3 "$here/fake_ircd.py" --log "$tmp/server.log" --portfile "$tmp/port" \
		--caps "$caps" --isupport "$isupport" --script "$tmp/script" "$@" &
	ircd=$!
	i=0; while [ ! -s "$tmp/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
	rm -rf "$tmp/cfg"; mkdir -p "$tmp/cfg"
	printf 'net_throttle = 0\nirc_nick1 = rep\ntext_replay = 0\nirc_group_joinpart = 0\n' > "$tmp/cfg/hexchat.conf"
}
run () { timeout "$1" "$bin" -n -d "$tmp/cfg" "irc://127.0.0.1:-$(cat "$tmp/port")/" > "$tmp/client.log" 2>&1 || true; }

caps="batch server-time message-tags draft/chathistory draft/event-playback"

# ---- what a history batch may bring ----
start_ircd "$caps" "CHATHISTORY=40"
{
	sleep 1; echo "/join #t"; sleep 1.5
	echo "/recv :alice!a@h PRIVMSG @#t :ops only please"
	echo "/msg @#t psst"
	echo "/recv :fake BATCH +ev chathistory #t"
	echo "/recv @batch=ev;time=2026-01-03T10:00:00.000Z :ghost!g@h JOIN #t"
	echo "/recv @batch=ev;time=2026-01-03T10:01:00.000Z;msgid=e1 :ghost!g@h PRIVMSG #t :said while you were out"
	echo "/recv @batch=ev;time=2026-01-03T10:02:00.000Z;+draft/react=👍;+draft/reply=e1 :old1!u@h TAGMSG #t"
	echo "/recv @batch=ev;time=2026-01-03T10:03:00.000Z :op!o@h MODE #t +m"
	echo "/recv @batch=ev;time=2026-01-03T10:04:00.000Z :op!o@h TOPIC #t :the old topic"
	echo "/recv @batch=ev;time=2026-01-03T10:05:00.000Z :op!o@h KICK #t rep :you, back then"
	echo "/recv @batch=ev;time=2026-01-03T10:06:00.000Z :rep!u@h NICK :somebody_else"
	echo "/recv @batch=ev;time=2026-01-03T10:07:00.000Z :ghost!g@h PART #t :off"
	echo "/recv @batch=ev;time=2026-01-03T10:08:00.000Z :bob!b@h QUIT :gone for the day"
	echo "/recv @batch=ev;time=2026-01-03T10:09:00.000Z :services!s@h ACCOUNT ghost"
	echo "/recv :fake BATCH -ev"
	sleep 0.3
	echo "/say still here"
	# people coming and going aren't wanted here: nor those of back then
	echo "/set irc_conf_mode 1"
	echo "/recv :fake BATCH +e2 chathistory #t"
	echo "/recv @batch=e2;time=2026-01-04T10:00:00.000Z :shade!g@h JOIN #t"
	echo "/recv @batch=e2;time=2026-01-04T10:01:00.000Z :shade!g@h QUIT :bye"
	echo "/recv :fake BATCH -e2"
	sleep 0.5; echo "/quit bye"; sleep 1
} | run 10

server 'CAP REQ :.*draft/event-playback' "history with its joins, modes and reactions is asked for"
client '(to @#t).*ops only please' "a message to the operators is in the channel, saying so"
server '^PRIVMSG @#t :psst' "/msg @#t goes to them"
client '(to @#t).*psst' "and is shown there the same way"
client 'ghost .*has joined' "history: who joined"
client 'old1 reacted 👍 to ghost: said while you were out' "a reaction in it is on its message"
client 'op.* sets modes .*+m' "a mode"
client 'op.* has changed the topic to: .*the old topic' "a topic"
client 'op.* has kicked .*rep.* from .*#t.*you, back then' "a kick"
client 'rep.* is now known as .*somebody_else' "a new nick"
client 'ghost .*has left' "who left"
client 'bob .*has quit .*gone for the day' "who quit"
server '^PRIVMSG #t :still here' "none of it happened now: we're still in the channel, under our name"
away=$(grep -n 'While you were away' "$tmp/client.log" | sed -n 2p | cut -d: -f1)
join=$(grep -n 'ghost .*has joined' "$tmp/client.log" | head -1 | cut -d: -f1)
[ -n "$away" ] && [ -n "$join" ] && [ "$away" -lt "$join" ] && ok "'While you were away' is above the first of it, a join here" \
	|| bad "the marker isn't above the join (marker line ${away:-none}, join line ${join:-none})"
client '1 message you missed, up to here' "the end line counts what was said, not who came and went"
no_client 'shade' "joins and parts hidden in this channel: hidden in its history too"
[ "$(count 'While you were away' "$tmp/client.log")" = 2 ] && ok "and nothing is announced for them" \
	|| bad "$(count 'While you were away' "$tmp/client.log") 'While you were away' markers, want 2"
[ $fail -eq 0 ] || { dump; exit 1; }

# ---- catching up: half of every page is someone joining ----
start_ircd "$caps" "CHATHISTORY=40" --after-lines 100 --after-events
{
	sleep 1; echo "/join #t"; sleep 1.5; echo "/part #t"; sleep 1; echo "/join #t"; sleep 3; echo "/quit bye"; sleep 1
} | run 13
n=$(count '^CHATHISTORY AFTER #t' "$tmp/server.log")
[ "$n" -eq 3 ] && ok "3 pages for 100 lines of 40 (a join is a line of the page)" || bad "$n AFTER requests, want 3"
server '^CHATHISTORY AFTER #t msgid=m39 40$' "the next page from the last line, a join"
client 'passerby99 .*has joined' "the last join is shown"
[ "$(count 'missed-' "$tmp/client.log")" = 50 ] && ok "all 50 messages, each once" \
	|| bad "$(count 'missed-' "$tmp/client.log") missed messages shown, want 50"
client '50 messages you missed, up to here' "and counted without the joins"
[ $fail -eq 0 ] || { dump; exit 1; }

# ---- a server that names a place in the history by time only ----
start_ircd "$caps" "CHATHISTORY=40 MSGREFTYPES=timestamp" --after-lines 100
{
	sleep 1; echo "/join #t"; sleep 1.5; echo "/part #t"; sleep 1; echo "/join #t"; sleep 3; echo "/quit bye"; sleep 1
} | run 13
n=$(count '^CHATHISTORY AFTER #t timestamp=' "$tmp/server.log")
[ "$n" -eq 3 ] && ok "MSGREFTYPES=timestamp: 3 pages, each asked by time" || bad "$n AFTER requests by time, want 3"
no_server '^CHATHISTORY AFTER #t msgid=' "none by msgid"
[ "$(count 'missed-' "$tmp/client.log")" = 100 ] && ok "all 100 messages, each once" \
	|| bad "$(count 'missed-' "$tmp/client.log") missed messages shown, want 100"
[ $fail -eq 0 ] || { dump; exit 1; }

# ---- ...and sends the second it was asked from again ----
for ids in "" "--no-msgid"; do
	start_ircd "$caps" "CHATHISTORY=40 MSGREFTYPES=timestamp" --after-lines 100 --after-inclusive $ids
	{
		sleep 1; echo "/join #t"; sleep 1.5; echo "/part #t"; sleep 1; echo "/join #t"; sleep 3; echo "/quit bye"; sleep 1
	} | run 13
	how=${ids:-with msgids}
	n39=$(grep -cE 'missed-39([^0-9]|$)' "$tmp/client.log" || true)
	[ "$n39" = 1 ] && ok "the line a page was asked after, sent again, is shown once ($how)" \
		|| bad "missed-39 shown $n39 times ($how)"
	[ "$(count 'missed-' "$tmp/client.log")" = 100 ] && ok "all 100 messages, each once" \
		|| bad "$(count 'missed-' "$tmp/client.log") missed messages shown, want 100 ($how)"
	client '100 messages you missed, up to here' "and counted once"
	[ $fail -eq 0 ] || { dump; exit 1; }
done

echo "playback: ok"
