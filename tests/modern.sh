#!/bin/sh
# SPDX-License-Identifier: MIT
# The newer corners of IRCv3, against the fake server:
#   +draft/react            shown with who did; /react, /unreact send the tags
#   draft/channel-rename    the tab follows RENAME
#   draft/account-registration   /register, /verify, and the login is saved
#   +draft/channel-context  a private line about a channel is shown there
#   CLIENTTAGDENY           tags the server drops aren't sent
#   draft/pre-away          coming back away: AWAY before registration ends
# usage: tests/modern.sh path/to/nexchat-text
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
server() { if grep -q -- "$1" "$tmp/server.log"; then ok "$2"; else bad "$2"; fi; }
no_server() { if grep -q -- "$1" "$tmp/server.log"; then bad "$2"; else ok "$2"; fi; }

cat > "$tmp/script" <<'EOF'
@msgid=m1 :alice!a@h PRIVMSG #t :is the release out yet?
@msgid=m2 :bob!b@h PRIVMSG #t :shipping today
@+draft/react=👍;+draft/reply=m1 :bob!b@h TAGMSG #t
@+draft/react=👍;+draft/reply=m1 :carol!c@h TAGMSG #t
@+draft/react=👍;+draft/reply=m1 :carol!c@h TAGMSG #t
@+draft/unreact=👍;+draft/reply=m1 :bob!b@h TAGMSG #t
@+draft/react=🎉;+draft/reply=gone :carol!c@h TAGMSG #t
@+draft/channel-context=#t :bot!b@h PRIVMSG rep :your build passed
:op!o@h RENAME #t #team :tidier
EOF

start_ircd () # caps, isupport
{
	kill $ircd 2>/dev/null || true; wait $ircd 2>/dev/null || true
	: > "$tmp/server.log"; rm -f "$tmp/port"
	python3 "$here/fake_ircd.py" --log "$tmp/server.log" --portfile "$tmp/port" \
		--caps "$1" --isupport "$2" --script "$tmp/script" --script-after '#t' &
	ircd=$!
	i=0; while [ ! -s "$tmp/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
}

config ()
{
	rm -rf "$tmp/cfg"; mkdir -p "$tmp/cfg"
	printf 'net_throttle = 0\nirc_nick1 = rep\n' > "$tmp/cfg/hexchat.conf"
	printf 'v=2.16.2\n\nN=fake\nF=0\nD=0\nS=127.0.0.1/%s\n\n' "$(cat "$tmp/port")" > "$tmp/cfg/servlist.conf"
}

# ---- everything on ----
start_ircd "message-tags draft/channel-rename draft/account-registration draft/pre-away" "CLIENTTAGDENY=typing"
config
{
	sleep 1; echo "/join #t"; sleep 1.5
	echo "/react +1"; echo "/react alice heart"; echo "/unreact alice heart"
	echo "/react nobody +1"
	echo "/reply alice thanks"
	echo "/register hunter22 me@example.org"; sleep 0.3
	echo "/recv :fake REGISTER VERIFICATION_REQUIRED rep :check your mail"
	echo "/verify 4242"; sleep 0.3
	echo "/recv :fake VERIFY SUCCESS rep :welcome aboard"
	sleep 0.5; echo "/quit bye"; sleep 1
} | timeout 20 "$bin" -n -d "$tmp/cfg" "irc://fake" > "$tmp/client.log" 2>&1 || true

client 'bob reacted with 👍 to alice' "a reaction says who, what and to which message"
client 'carol reacted with 👍 to alice' "a second person's too"
[ "$(grep -c 'carol reacted with 👍' "$tmp/client.log")" = 1 ] && ok "the same one twice is said once" || bad "a repeated reaction is shown twice"
client 'bob took back 👍 from alice' "taking one back"
client 'carol reacted with 🎉' "a reaction to a message we don't have"
client 'bot.*your build passed' "a private line with a channel context is shown"
client 'op renamed #t to #team (tidier)' "RENAME is said, with why"
server '^@+draft/react=👍;+draft/reply=m2 TAGMSG #team' "/react +1: the newest message, in the channel's new name"
server '^@+draft/react=❤️;+draft/reply=m1 TAGMSG #team' "/react alice heart: her last message"
server '^@+draft/unreact=❤️;+draft/reply=m1 TAGMSG #team' "/unreact takes it off"
client "There's no message of nobody's here" "/react someone who said nothing"
server '^@+draft/reply=m1 PRIVMSG #team :thanks' "a reply is still sent as one (only typing is denied)"
server '^REGISTER \* me@example.org hunter22' "/register asks the server"
client 'type /verify and the code' "a code is needed: it says how"
server '^VERIFY rep 4242' "/verify sends it"
client 'Account rep is yours: welcome aboard' "the account is ours"
grep -q '^P=hunter22' "$tmp/cfg/servlist.conf" && grep -q '^L=6' "$tmp/cfg/servlist.conf" \
	&& ok "the login is saved (SASL)" || bad "the login wasn't saved"
no_server 'draft/pre-away' "pre-away isn't asked for when we aren't away"

# ---- a server that drops every client tag ----
start_ircd "message-tags" "CLIENTTAGDENY=*"
config
printf 'gui_typing_send = 1\n' >> "$tmp/cfg/hexchat.conf"
{
	sleep 1; echo "/join #t"; sleep 1.5
	echo "/react +1"; echo "/reply alice thanks"
	sleep 0.5; echo "/quit bye"; sleep 1
} | timeout 20 "$bin" -n -d "$tmp/cfg" "irc://fake" > "$tmp/client.log" 2>&1 || true
client "doesn't pass reactions on" "CLIENTTAGDENY=*: /react says it can't"
no_server 'TAGMSG' "and nothing is sent"
server '^PRIVMSG #team :alice, thanks' "a reply goes out the old way"

# ---- coming back while away: the connection drops, the next server gets
# AWAY before registration ends ----
start_ircd "message-tags draft/pre-away" ""
config
python3 "$here/fake_ircd.py" --log "$tmp/server2.log" --portfile "$tmp/port2" \
	--caps "message-tags draft/pre-away" &
ircd2=$!
i=0; while [ ! -s "$tmp/port2" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
printf 'net_reconnect_delay = 1\n' >> "$tmp/cfg/hexchat.conf"
printf 'v=2.16.2\n\nN=fake\nF=1\nD=0\nS=127.0.0.1/%s\nS=127.0.0.1/%s\n\n' "$(cat "$tmp/port")" "$(cat "$tmp/port2")" > "$tmp/cfg/servlist.conf"
{
	sleep 1; echo "/away lunch"; sleep 0.7
	kill $ircd; sleep 6
	echo "/quit bye"; sleep 1
} | timeout 20 "$bin" -n -d "$tmp/cfg" "irc://fake" > "$tmp/client.log" 2>&1 || true
kill $ircd2 2>/dev/null || true
no_server 'draft/pre-away' "not away yet: pre-away isn't asked for"
cp "$tmp/server2.log" "$tmp/server.log"
server 'CAP REQ :.*draft/pre-away' "dropped while away: the next connection asks for pre-away"
away=$(grep -n '^AWAY :lunch' "$tmp/server.log" | head -1 | cut -d: -f1)
end=$(grep -n '^CAP END' "$tmp/server.log" | head -1 | cut -d: -f1)
[ -n "$away" ] && [ -n "$end" ] && [ "$away" -lt "$end" ] && ok "AWAY goes out before CAP END" || bad "AWAY not sent before registration ended"

# ---- private messages that came while we were away ----
kill $ircd 2>/dev/null || true; wait $ircd 2>/dev/null || true
: > "$tmp/server.log"; rm -f "$tmp/port"
python3 "$here/fake_ircd.py" --log "$tmp/server.log" --portfile "$tmp/port" \
	--caps "batch server-time message-tags draft/chathistory setname" --targets "dave #t" &
ircd=$!
i=0; while [ ! -s "$tmp/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
config
{
	sleep 1.5; echo "/setname Rep R. Esentative"
	sleep 0.5; echo "/quit bye"; sleep 1
} | timeout 20 "$bin" -n -d "$tmp/cfg" "irc://fake" > "$tmp/client.log" 2>&1 || true
server '^CHATHISTORY TARGETS timestamp=20.*Z timestamp=20.*Z 50' "on connecting: who wrote since we were last here?"
server '^CHATHISTORY LATEST dave ' "each one's history is asked for"
no_server '^CHATHISTORY LATEST #t' "not a channel's (it asks when it's joined)"
client 'history-line-one' "and shown"
grep -q '^fake=[0-9]' "$tmp/cfg/lastseen.conf" && ok "when we were last on is remembered" || bad "lastseen.conf not written"
server '^SETNAME :Rep R. Esentative' "/setname sends the whole name"

[ $fail -eq 0 ] || { echo "--- client"; cat "$tmp/client.log"; echo "--- server"; cat "$tmp/server.log"; exit 1; }
echo "modern: ok"
