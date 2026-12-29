#!/bin/sh
# SPDX-License-Identifier: MIT
# A Linux package (build.sh), installed with the distribution's own tool and run,
# in a container of that distribution:
#   docker run --rm -v "$PWD:/src" debian:stable sh /src/packaging/linux/check.sh
# or, with "tar" after it, the .tar.gz unpacked. It starts in a terminal, loads
# its plugins and a Lua and a Python script, and quits.
set -eu
dist=/src/dist
arch=$(uname -m)
tmp=$(mktemp -d)
exe=nexchat
say () { echo "ok   $*"; }
fail () { echo "FAIL $*"; [ ! -f "$tmp/out" ] || tail -c 3000 "$tmp/out"; ls -la "$tmp/cfg"; exit 1; }
mkdir -p "$tmp/cfg/addons"

if command -v apt-get >/dev/null; then
	export DEBIAN_FRONTEND=noninteractive
	case $arch in x86_64) deb=amd64 ;; *) deb=arm64 ;; esac
	install='apt-get install -y -qq'
	pkg=$(echo $dist/nexchat_*_$deb.deb) more='python3'
	apt-get update -qq
elif command -v dnf >/dev/null; then
	install='dnf install -y -q' pkg=$(echo $dist/nexchat-*.$arch.rpm) more="/usr/bin/script python3"
elif command -v zypper >/dev/null; then
	install='zypper --non-interactive --quiet install --allow-unsigned-rpm' pkg=$(echo $dist/nexchat-*.$arch.rpm) more="/usr/bin/script python3"
elif command -v apk >/dev/null; then
	install='apk add -q --allow-untrusted' pkg=$(echo $dist/nexchat_*_$arch.apk) more='util-linux-misc python3'
elif command -v pacman >/dev/null; then
	sed -i 's/^#\?DisableSandbox.*/DisableSandbox/' /etc/pacman.conf
	pacman -Sy --noconfirm >/dev/null
	install='pacman -U --noconfirm' pkg=$(echo $dist/nexchat-*-$arch.pkg.tar.zst) more=
	pacman -S --noconfirm --needed python >/dev/null
else fail "no package manager known here"; fi

if [ "${1:-}" = tar ]; then
	tar -C "$tmp" -xzf $dist/nexchat-*-linux-"$arch".tar.gz
	exe=$(echo "$tmp"/nexchat-*/bin/nexchat)
	pkg=
	[ -z "${deb:-}" ] || more="$more ^libpython3\.[0-9]+(t64)?\$"    # what the .deb recommends
fi
set -f
# shellcheck disable=SC2086
$install $pkg $more >"$tmp/install" 2>&1 || { cat "$tmp/install"; exit 1; }
set +f

want=$(sed -n "s/^  version: '\(.*\)',.*/\1/p" /src/meson.build)
got=$("$exe" --version)
[ "$got" = "nexchat $want" ] || fail "--version says: $got"
say "$got"

printf 'gui_slist_skip = 1\nirc_nick1 = tester\nirc_user_name = tester\nirc_real_name = tester\n' > "$tmp/cfg/hexchat.conf"
cat > "$tmp/cfg/addons/check.py" <<'EOF'
import hashlib, os, ssl, sys
import hexchat
__module_name__ = 'check'
__module_version__ = '1'
__module_description__ = 'packaging/linux/check.sh'
ssl.create_default_context()
with open(os.path.join(hexchat.get_info('configdir'), 'python.txt'), 'w') as f:
    f.write(sys.version.split()[0])
EOF
cat > "$tmp/cfg/addons/check.lua" <<'EOF'
hexchat.register('check-lua', '1', 'packaging/linux/check.sh')
local dir = hexchat.get_info('configdir')
hexchat.hook_timer(1000, function()
	local py = io.open(dir .. '/python.txt')
	if not py then return true end
	py:close()
	hexchat.command('SETKEY #nexchat secret')    -- FiSH keeps it encrypted, with Blowfish
	local f = io.open(dir .. '/lua.txt', 'w')
	f:write(jit.version)
	f:close()
	hexchat.command('killall')
end)
EOF
export HOME="$tmp" TERM=xterm-256color
unset WAYLAND_DISPLAY DISPLAY || true
timeout 60 script -qec "stty rows 30 cols 100; '$exe' --tui -a -d '$tmp/cfg'" "$tmp/out" </dev/null >/dev/null 2>&1 || fail "nexchat --tui: exit code $?"
grep -aq Window "$tmp/out" || fail "it drew nothing"
say "nexchat --tui starts, and quits when asked"
[ -s "$tmp/cfg/python.txt" ] || fail "the Python script didn't run"
say "a Python script runs, in Python $(cat "$tmp/cfg/python.txt")"
[ -s "$tmp/cfg/lua.txt" ] || fail "the Lua script didn't run"
say "a Lua script runs, in $(cat "$tmp/cfg/lua.txt")"
grep -q '+OK' "$tmp"/cfg/addon_fishlim.conf || fail "FiSH kept no key"
say "FiSH encrypts"
! grep -aqE "Can't load|couldn't start" "$tmp/out" || fail "a plugin didn't load"
