#!/bin/sh
# SPDX-License-Identifier: MIT
# What people say about themselves (draft/metadata-2), against the fake server:
#   on connecting: the keys we show are subscribed to, and our own display
#   name and avatar (irc_display_name, irc_avatar) are set, without a word
#   /metadata <nick> lists theirs; one who has set nothing is said so
#   /whois shows what the server adds to it
#   /displayname, /avatar, /metadata set and unset change ours
#   irc_metadata off: not asked for, and /metadata says the server has none
# usage: tests/metadata.sh path/to/nexchat-text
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
dump() { echo "--- server"; grep -v '^PING\|^PONG' "$tmp/server.log" | tail -25; echo "--- client"; tail -30 "$tmp/client.log"; }

start () # more of hexchat.conf, more arguments for the server...
{
	conf=$1; shift
	kill $ircd 2>/dev/null || true; wait $ircd 2>/dev/null || true
	: > "$tmp/server.log"; rm -f "$tmp/port"
	python3 "$here/fake_ircd.py" --log "$tmp/server.log" --portfile "$tmp/port" \
		--caps "batch message-tags draft/metadata-2=max-subs=50,max-keys=${maxkeys:-25}" "$@" &
	ircd=$!
	i=0; while [ ! -s "$tmp/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
	rm -rf "$tmp/cfg"; mkdir -p "$tmp/cfg"
	printf 'net_throttle = 0\nirc_nick1 = rep\ntext_replay = 0\n%s\n' "$conf" > "$tmp/cfg/hexchat.conf"
}
run () { timeout 12 "$bin" -n -d "$tmp/cfg" "irc://127.0.0.1:-$(cat "$tmp/port")/" > "$tmp/client.log" 2>&1 || true; }

start 'irc_display_name = Rep Orter
irc_avatar = https://example.org/me.png'
{
	sleep 1; echo "/join #t"; sleep 1.5
	echo "/metadata bob"; echo "/whois bob"; echo "/metadata stranger"
	sleep 0.5
	echo "/displayname New Name"; echo "/avatar https://example.org/new.png"
	echo "/metadata set pronouns they/them"; echo "/metadata unset pronouns"
	echo "/metadata #t set url https://example.org/t"
	echo "/metadata get homepage"
	sleep 1; echo "/quit bye"; sleep 1
} | run

server 'CAP REQ :.*draft/metadata-2' "draft/metadata-2 is asked for"
server '^METADATA \* SUB display-name avatar pronouns status homepage' "the keys that are shown are subscribed to"
server '^METADATA \* SET display-name :Rep Orter' "our display name is set on connecting"
server '^METADATA \* SET avatar :https://example.org/me.png' "and our avatar"
no_client 'Rep Orter' "without a word about it"
no_client '^.*770' "nor about what was subscribed"
server '^METADATA bob LIST' "/metadata bob asks for bob's"
client 'bob\] display-name: Bob the Builder' "and shows it"
client 'bob\] avatar: https://example.org/bob.png' "all of it"
client 'display-name: Bob the Builder' "/whois shows what the server adds"
client 'Nothing is set for stranger' "someone with nothing set is said so"
server '^METADATA \* SET display-name :New Name' "/displayname sets ours"
client 'rep\] display-name: New Name' "and the server's answer is shown"
server '^METADATA \* SET avatar :https://example.org/new.png' "/avatar sets our picture"
server '^METADATA \* SET pronouns :they/them' "/metadata set sets any key"
server '^METADATA \* SET pronouns$' "/metadata unset takes it off"
client 'rep\] pronouns: not set' "and says it's gone"
server '^METADATA #t SET url :https://example.org/t' "a channel's can be set too"
server '^METADATA \* GET homepage' "/metadata get asks for one key"
client 'rep\] homepage: not set' "one we don't have is said so"
[ $fail -eq 0 ] || { dump; exit 1; }

# ---- a server with keys of its own only, and none for us to set (soju) ----
maxkeys=0
start 'irc_display_name = Rep Orter' --metadata-own-keys
{ sleep 1; echo "/join #t"; sleep 1; echo "/metadata set display-name typed"; sleep 0.5; echo "/quit bye"; sleep 1; } | run
maxkeys=
server '^METADATA \* SUB display-name' "a server with its own keys: ours are still asked for"
[ "$(grep -c 'Invalid key' "$tmp/client.log" || true)" = 0 ] && ok "its no to each of them isn't shown" \
	|| bad "$(grep -c 'Invalid key' "$tmp/client.log") refusals of our own subscription shown"
no_server '^METADATA \* SET display-name :Rep Orter' "max-keys=0: our display name isn't sent"
server '^METADATA \* SET display-name :typed' "what is typed still is"
[ $fail -eq 0 ] || { dump; exit 1; }

# ---- offered, and not there: a bouncer in front of a network without it ----
printf ':carol!c@h JOIN #t\n:dave!d@h JOIN #t\n:carol!c@h PRIVMSG #t :after-the-joins\n' > "$tmp/script"
start 'irc_display_name = Rep Orter' --metadata-unknown --script "$tmp/script"
{ sleep 1; echo "/join #t"; sleep 1.5; echo "/metadata bob"; sleep 0.5; echo "/displayname Typed"; sleep 0.5; echo "/quit bye"; sleep 1; } | run
client 'after-the-joins' "a server that offers it and doesn't know the command: people join"
n=$(grep -c '^METADATA' "$tmp/server.log" || true)
[ "$n" -le 2 ] && ok "METADATA is sent on connecting (what we want, our name), and never again (not for who joins, not what's typed)" \
	|| bad "METADATA sent $n times to a server that doesn't know it, want 2"
no_client 'Unknown command' "its \"Unknown command\" isn't shown"
client "doesn't keep display names" "and /metadata says the server has none"
[ $fail -eq 0 ] || { dump; exit 1; }

# ---- not wanted ----
start 'irc_metadata = 0'
{ sleep 1; echo "/metadata bob"; sleep 0.5; echo "/quit bye"; sleep 1; } | run
no_server 'draft/metadata-2' "irc_metadata off: not asked for"
no_server '^METADATA' "nothing is sent"
client "doesn't keep display names" "and /metadata says so"
[ $fail -eq 0 ] || { dump; exit 1; }

echo "metadata: ok"
