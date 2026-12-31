#!/bin/sh
# SPDX-License-Identifier: MIT
# /catchup: what was said where nobody was looking, summed up: what's to us,
# who talked and what about, links and reactions; what's been seen isn't in it.
# usage: tests/catchup.sh path/to/nexchat-text
set -eu
bin=$1
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
ircd=
trap 'kill $ircd 2>/dev/null || true; rm -rf "$tmp"' EXIT

# to #busy and #quiet, with #here in front: all at once, as after a reconnect
cat > "$tmp/script" <<'EOF'
@msgid=b1 :alice!a@h PRIVMSG #busy :the scheduler patch is merged
@msgid=b2 :bob!b@h PRIVMSG #busy :which scheduler patch?
@msgid=b3 :alice!a@h PRIVMSG #busy :notes: https://example.org/notes
@msgid=b4 :carol!c@h PRIVMSG #busy :Scheduler latency is halved here
@msgid=b5 :alice!a@h PRIVMSG #busy :that was really the whole thing
@msgid=b6 :bob!b@h PRIVMSG #busy :just a boring line
@msgid=b7 :bob!b@h PRIVMSG #busy :cup, can you test it on arm?
@msgid=b8 :mallory!m@h PRIVMSG #busy :something to regret
@msgid=q1 :dave!d@h PRIVMSG #quiet :anyone here?
@msgid=p1 :erin!e@h PRIVMSG {nick} :lunch at noon?
@msgid=h1 :frank!f@h PRIVMSG #here :seen as it came
@+draft/react=🎉;+draft/reply=b1 :bob!b@h TAGMSG #busy
@+draft/react=🎉;+draft/reply=b1 :carol!c@h TAGMSG #busy
:mallory!m@h REDACT #busy b8
EOF
python3 "$here/fake_ircd.py" --log "$tmp/server.log" --portfile "$tmp/port" \
	--caps "message-tags draft/message-redaction" --script "$tmp/script" --script-after '#here' &
ircd=$!
i=0; while [ ! -s "$tmp/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
mkdir "$tmp/cfg"
printf 'net_throttle = 0\nirc_nick1 = cup\ngui_reactions = 1\n' > "$tmp/cfg/hexchat.conf"
{
	sleep 1; echo "/join #busy,#quiet,#here"; sleep 2
	echo "/echo FIRST"; echo "/catchup"; sleep 0.5
	echo "/echo -"; echo "/query erin"; sleep 0.5; echo "/join #here"; sleep 0.5; echo "/echo SECOND"; echo "/catchup"
	sleep 0.5; echo "/quit bye"; sleep 0.5
} | timeout 30 "$bin" -n -d "$tmp/cfg" "irc://127.0.0.1:-$(cat "$tmp/port")/" > "$tmp/client.log" 2>&1 || true

sed -n '/FIRST/,/SECOND/p' "$tmp/client.log" > "$tmp/first"
sed -n '/SECOND/,$p' "$tmp/client.log" > "$tmp/second"
fail=0
want() { grep -q -- "$2" "$tmp/$1" && echo "ok:   $3" || { echo "FAIL: $3"; fail=1; }; }
none() { if grep -q -- "$2" "$tmp/$1"; then echo "FAIL: $3"; fail=1; else echo "ok:   $3"; fi; }
want first 'While you were elsewhere: 9 messages from 5 people in 3 tabs' 'all of it, counted'
want first 'To you: 2' 'what was said to us, by itself'
want first 'bob #busy cup, can you test it on arm' 'our name in a channel, and which'
want first 'erin private lunch at noon' 'a private message'
want first '#busy: 6 messages from 3 people' 'a tab'
want first 'Talking: alice (3), bob (2), carol (1)' 'who talked most first'
want first 'About: scheduler$' 'what about: not the words everybody uses, nor one of a single person'
want first 'the scheduler patch is merged  🎉 2' 'a line people reacted to'
want first 'https://example.org/notes' 'a link'
none first 'just a boring line' 'the rest left out'
want first '#quiet: 1 message from 1 person' 'a quiet tab'
want first 'dave anyone here' 'has its lines shown'
none first 'seen as it came' "what's been on the screen isn't in it"
none first 'something to regret' "nor what was taken back"
none second 'lunch at noon' 'seen since: not told again'
want second '#busy: 6 messages' 'and what still waits is'
[ $fail -eq 0 ] || { cat "$tmp/client.log"; exit 1; }
echo "catchup: ok"
