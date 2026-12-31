#!/bin/sh
# SPDX-License-Identifier: MIT
# Passwords in and out of GNOME Keyring or KWallet itself, on a bus and in
# folders of its own: the person's keyring isn't touched.
# usage: tests/keyring.sh path/to/keyring-tests gnome-keyring-daemon|ksecretd
set -eu
tests=$1
daemon=$2
for need in dbus-daemon "$daemon"; do
  command -v "$need" > /dev/null || { echo "keyring test: skipped (no $need)"; exit 77; }
done
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
bus=
ring=
trap 'kill $ring $bus 2>/dev/null || true; rm -rf "$tmp"' EXIT

mkdir -m 700 "$tmp/home" "$tmp/home/config" "$tmp/run"
export HOME="$tmp/home" XDG_DATA_HOME="$tmp/home/data" XDG_CONFIG_HOME="$tmp/home/config" XDG_CACHE_HOME="$tmp/home/cache" XDG_RUNTIME_DIR="$tmp/run"
unset GNOME_KEYRING_CONTROL DISPLAY WAYLAND_DISPLAY || true
dbus-daemon --config-file="$here/private-bus.conf" --fork --print-address=3 --print-pid=4 3> "$tmp/address" 4> "$tmp/pid"
bus=$(cat "$tmp/pid")
DBUS_SESSION_BUS_ADDRESS=$(cat "$tmp/address")
export DBUS_SESSION_BUS_ADDRESS

if [ "$daemon" = ksecretd ]; then
  printf '[Wallet]\nFirst Use=false\n\n[org.freedesktop.secrets]\napiEnabled=true\n' > "$XDG_CONFIG_HOME/kwalletrc"
  QT_QPA_PLATFORM=offscreen timeout 60 python3 "$here/ksecretd.py" > "$tmp/ring.log" 2>&1 < /dev/null &
else
  printf 'test' | timeout 60 gnome-keyring-daemon --foreground --unlock --components=secrets --control-directory="$tmp/run/ring" > "$tmp/ring.log" 2>&1 &
fi
ring=$!
i=0
# there, and with a keyring to put them in
until dbus-send --session --print-reply --reply-timeout=2000 --dest=org.freedesktop.secrets /org/freedesktop/secrets org.freedesktop.Secret.Service.ReadAlias string:default 2>/dev/null | grep -q 'path "/org'; do
  i=$((i+1))
  [ $i -lt 100 ] || { echo "keyring test: skipped ($daemon doesn't start here)"; cat "$tmp/ring.log"; exit 77; }
  sleep 0.05
done
"$tests" real && echo "ok   $daemon has them, and gives them back"
