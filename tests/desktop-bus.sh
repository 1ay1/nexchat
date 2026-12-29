#!/bin/sh
# SPDX-License-Identifier: MIT
# The window on a desktop of its own: a private session bus, where the test
# itself plays what shows notifications, the portal and the panel
# (src/next/desktop-test.cpp).
# usage: tests/desktop-bus.sh path/to/nexchat
set -eu
command -v dbus-daemon > /dev/null || { echo "desktop test: skipped (no dbus-daemon)"; exit 77; }
bin=$1
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
ircd=
bus=
trap 'kill $ircd $bus 2>/dev/null || true; rm -rf "$tmp"' EXIT

dbus-daemon --config-file="$here/private-bus.conf" --fork --print-address=3 --print-pid=4 3> "$tmp/address" 4> "$tmp/pid"
bus=$(cat "$tmp/pid")
DBUS_SESSION_BUS_ADDRESS=$(cat "$tmp/address")
export DBUS_SESSION_BUS_ADDRESS

mkdir "$tmp/cfg"
printf 'gui_slist_skip = 1\nirc_nick1 = tester\nirc_user_name = tester\ngui_tray = 1\ninput_balloon_hilight = 1\ngui_focus_omitalerts = 0\n' > "$tmp/cfg/hexchat.conf"
printf ':alice!a@example.org PRIVMSG #nexchat :{nick}: <b>hi</b>\n' > "$tmp/script"
python3 "$here/fake_ircd.py" --timeout 60 --script "$tmp/script" --log "$tmp/server.log" --portfile "$tmp/port" > "$tmp/ircd.log" 2>&1 &
ircd=$!
i=0; while [ ! -s "$tmp/port" ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i+1)); done

fail=0
NEXCHAT_SELFTEST=desktop "$bin" -a -n -d "$tmp/cfg" "irc://127.0.0.1:-$(cat "$tmp/port")/#nexchat" || fail=1

# what was typed in the notification was said, and wasn't a command
if grep -q 'PRIVMSG #nexchat :/quit answered there' "$tmp/server.log"; then echo "ok   the answer was sent"; else echo "FAIL the answer was never sent"; fail=1; fi
if grep -q 'not for us' "$tmp/server.log"; then echo "FAIL somebody else's answer was sent"; fail=1; fi
for said in 'from outside' 'handed over'; do
  if grep -q "PRIVMSG #nexchat :$said" "$tmp/server.log"; then echo "ok   said: $said"; else echo "FAIL never said: $said"; fail=1; fi
done
[ $fail = 0 ] || { echo '--- server.log'; cat "$tmp/server.log"; }
exit $fail
