#!/bin/sh
# SPDX-License-Identifier: MIT
# The graphical UI against tests/fake_ircd.py, driven with clicks and keys in
# a window that's never on the screen (src/fe-mayag/app/selftest.hpp): connecting,
# typing, every menu window, Preferences, the editors and the Network List.
# usage: tests/gui-smoke.sh path/to/nexchat
set -eu
bin=$1
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
ircd=
trap 'kill $ircd 2>/dev/null || true; rm -rf "$tmp"' EXIT

mkdir "$tmp/cfg"
printf 'gui_slist_skip = 1\nirc_nick1 = tester\nirc_user_name = tester\nirc_real_name = tester\n' > "$tmp/cfg/hexchat.conf"
python3 "$here/fake_ircd.py" --demo --caps "message-tags" --timeout 60 --log "$tmp/server.log" --portfile "$tmp/port" > "$tmp/ircd.log" 2>&1 &
ircd=$!
i=0; while [ ! -s "$tmp/port" ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i+1)); done

fail=0
set -- "$bin" -a -n -d "$tmp/cfg" "irc://127.0.0.1:-$(cat "$tmp/port")/#nexchat"
export NEXCHAT_SELFTEST=1
code=0
"$@" || { code=$?; fail=1; }
# it crashed: again in gdb, where there is one, for where
if [ $code -ge 128 ] && command -v gdb > /dev/null; then
	echo "--- crashed ($code); again in gdb"
	gdb -batch -ex 'set pagination off' -ex run -ex 'bt 40' -ex 'info registers' -ex 'x/3i $pc' --args "$@" 2>&1 | tail -n 90 || true
fi

# what the server saw is what was typed
for want in 'PRIVMSG #nexchat :hello from the gui' 'PRIVMSG #nexchat :one' 'PRIVMSG #nexchat :two' 'PRIVMSG #nexchat :fix the' '^QUIT'; do
	if grep -q "$want" "$tmp/server.log"; then echo "ok   server got: $want"; else echo "FAIL server never got: $want"; fail=1; fi
done
[ $fail = 0 ] || { echo '--- server.log'; cat "$tmp/server.log"; }
exit $fail
