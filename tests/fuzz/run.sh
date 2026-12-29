#!/bin/sh
# SPDX-License-Identifier: MIT
# Fuzzes what reads untrusted input, every target at once. Needs clang with
# libFuzzer; what it finds stays in the folder, as crash-* files.
# usage: tests/fuzz/run.sh [seconds] [folder]
set -eu
seconds=${1:-60}
out=${2:-${TMPDIR:-/tmp}/nexchat-fuzz}
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
src=$root/src
lib=$root/third_party
mkdir -p "$out"

build () { # target, its sources
	name=$1; shift
	${CXX:-clang++} -std=c++26 -O1 -g -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined \
		-D_GLIBCXX_ASSERTIONS=1 -I"$src/irc" -I"$src/client" -I"$src/net" -isystem "$lib/mayag/include" -isystem "$lib/jaal/include" \
		-D"FUZZ_$(echo "$name" | tr '[:lower:]' '[:upper:]')" "$here/fuzz.cpp" "$@" -lcrypto -o "$out/$name"
}
pids=
build irc "$src"/irc/message.cpp "$src"/irc/isupport.cpp & pids="$pids $!"
build client $(ls "$src"/irc/*.cpp "$src"/client/*.cpp | grep -v '/tests\.\|/hub') & pids="$pids $!"
build scram "$src"/irc/scram.cpp & pids="$pids $!"
build dbus "$src"/dbus/wire.cpp "$src"/client/text.cpp "$src"/irc/isupport.cpp & pids="$pids $!"
build dcc "$src"/dcc/request.cpp "$src"/client/text.cpp "$src"/irc/isupport.cpp & pids="$pids $!"
build image "$src"/fe-core/image/decode.cpp & pids="$pids $!"
for p in $pids; do wait "$p"; done

# something to start from
for t in irc client scram dbus dcc image; do mkdir -p "$out/corpus-$t"; done
for size in 32 180 512; do cp "$root/site/img/icon-$size.png" "$out/corpus-image/"; done
cp "$root/data/icons/nexchat.png" "$out/corpus-image/"
printf '@time=2026-01-01T00:00:00Z;msgid=a :n!u@h PRIVMSG #c :hi there' > "$out/corpus-irc/a"
printf '%s\n' '1' '@msgid=a :alice!a@a PRIVMSG #c :hi' ':irc.test BATCH +b draft/multiline #c' '@batch=b :alice!a@a PRIVMSG #c :x' \
	':irc.test BATCH -b' ':alice!a@a NICK al' ':irc.test MODE #c +ov al bob' ':bob!b@b PRIVMSG me :' '>/whois al' > "$out/corpus-client/a"
printf '%s\n' '1' ':irc.test BATCH +h chathistory #c' '@batch=h;time=2026-01-01T00:00:00.000Z;msgid=z :bob!b@b PRIVMSG #c :old' \
	':irc.test BATCH -h' ':irc.test METADATA al avatar * :https://x' ':irc.test 761 me al status * :s' ':irc.test KICK #c me :out' > "$out/corpus-client/b"
printf 'r=abcdef,s=QSXCR+Q6sek8bf92,i=4096\nv=rmF9pqV8S7suAoZWja4dJRkFsKQ=' > "$out/corpus-scram/a"
printf 'SEND "a b.txt" 2130706433 5000 12345 77' > "$out/corpus-dcc/a"
printf 'RESUME f 0 1 1' > "$out/corpus-dcc/b"
printf 'l\001\000\001\000\000\000\000\001\000\000\000\035\000\000\000\001\001o\000\002\000\000\000/a\000\000\000\000\000\000\003\001s\000\005\000\000\000Hello\000\000\000' > "$out/corpus-dbus/a"
{ for w in BATCH TAGMSG AWAY ACCOUNT CHGHOST SETNAME MARKREAD REDACT FAIL WARN NOTE METADATA BOUNCER NETWORK SEARCH CAP ACK NAK NEW DEL LS JOIN PART QUIT KICK MODE TOPIC \
	INVITE ERROR PING PONG AUTHENTICATE MONITOR WALLOPS chathistory netsplit netjoin labeled-response label= batch= msgid= time= account= +typing=active +draft/reply= \
	+draft/react= 'DCC SEND' ACTION '#c' alice bob; do printf '"%s"\n' "$w"; done
  for n in 001 005 311 312 317 318 324 329 332 333 352 353 354 366 367 368 376 433 437 730 731 761 762 903 904; do printf '" %s me "\n' "$n"; done; } > "$out/irc.dict"

pids=
for t in irc client scram dbus dcc image; do
	dict=; case $t in irc | client) dict="-dict=$out/irc.dict" ;; esac
	max=4096; [ $t = image ] && max=65536
	( cd "$out" && "./$t" -max_total_time="$seconds" -max_len=$max -rss_limit_mb=1500 -timeout=5 -artifact_prefix="crash-$t-" \
		$dict "corpus-$t" > "$t.log" 2>&1 ) & pids="$pids $!"
done
bad=0
for p in $pids; do wait "$p" || bad=1; done
for t in irc client scram dbus dcc image; do printf '%-7s ' "$t"; grep -E '^Done|SUMMARY' "$out/$t.log" || tail -1 "$out/$t.log"; done
exit $bad
