#!/bin/sh
# SPDX-License-Identifier: MIT
# The portable zip, run as someone who has none of MSYS2 would: from an MSYS2
# shell after win32/package.sh,
#   sh win32/check-package.sh 0.1.0
# It has every DLL it needs, starts, loads Lua and Python scripts, takes a
# link from a second nexchat (what the installer registers for irc://), and
# quits.
set -eu
version=$1
here=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
pid=
trap '[ -z "$pid" ] || kill -9 $pid 2>/dev/null || true; rm -rf "$tmp"' EXIT

case ${MSYSTEM_CARCH:-} in aarch64) arch=arm64 ;; *) arch=x64 ;; esac
name=nexchat-$version-windows-$arch-portable
( cd "$tmp" && 7z x -bso0 "$here/dist/$name.zip" )
top=$tmp/$name
exe=$top/bin/nexchat.exe
cfg=$top/config

# each of our files' direct imports must resolve; not -R, which walks into
# Windows' own DLLs and their optional parts the runner image doesn't have.
# api-ms-* and ext-ms-* are no files: Windows knows them by name
missing=$(for f in "$exe" "$top"/bin/*.dll "$top"/lib/nexchat/plugins/*.dll; do
	ntldd "$f" 2>&1 | grep -i "not found" | sed "s|^|$(basename "$f"): |"
done | grep -viE ":[[:space:]]+(api|ext)-ms-" || true)
if [ -n "$missing" ]; then echo "$missing"; exit 1; fi

# from here on without MSYS2's DLLs to fall back on (timeout goes in front:
# after PATH is set it would be Windows' own), and links go as they're written
win=$(cygpath -u "$SYSTEMROOT")
export MSYS2_ARG_CONV_EXCL='--url='
alone () { timeout "$1" env -u PYTHONHOME -u PYTHONPATH PATH="$win/System32:$win" "$exe" "$2" "$3"; }

got=$(timeout 20 env PATH="$win/System32:$win" "$exe" --version | tr -d '\r')
[ "$got" = "nexchat $version" ] || { echo "FAIL --version says: $got"; exit 1; }
echo "ok   $got"

mkdir -p "$cfg/addons"
printf 'gui_slist_skip = 1\nirc_nick1 = tester\nirc_user_name = tester\nirc_real_name = tester\n' > "$cfg/hexchat.conf"
cat > "$cfg/addons/check.py" <<'EOF'
import ctypes, json, os, sqlite3, ssl, sys
import hexchat

__module_name__ = 'check'
__module_version__ = '1'
__module_description__ = 'win32/check-package.sh'

here = hexchat.get_info('configdir')


def link(word, word_eol, userdata):
    with open(os.path.join(here, 'link.txt'), 'w') as f:
        f.write(word_eol[0])
    return hexchat.EAT_ALL


hexchat.hook_command('URL', link)
with open(os.path.join(here, 'python.txt'), 'w') as f:
    f.write(sys.prefix)
EOF
cat > "$cfg/addons/check.lua" <<'EOF'
hexchat.register('check-lua', '1', 'win32/check-package.sh')
local f = io.open(hexchat.get_info('configdir') .. '/lua.txt', 'w')
f:write(_VERSION)
f:close()
EOF

env -u PYTHONHOME -u PYTHONPATH PATH="$win/System32:$win" "$exe" -a > "$tmp/out.txt" 2>&1 &
pid=$!

fail () {
	echo "FAIL $1"
	echo '--- what it said'; cat "$tmp/out.txt"
	echo '--- its folder'; ls -la "$cfg" "$top/lib" "$top/lib/nexchat/plugins"
	exit 1
}
arrives () {	# a file it writes, within half a minute
	i=0
	while [ ! -s "$cfg/$1" ]; do
		kill -0 $pid 2>/dev/null || { code=0; wait $pid || code=$?; pid=; fail "it ended ($code) before $1"; }
		[ $i -lt 300 ] || fail "$1 never came"
		sleep 0.1; i=$((i+1))
	done
	echo "ok   $1: $(cat "$cfg/$1")"
}
arrives lua.txt
arrives python.txt
[ "$(cygpath -u "$(cat "$cfg/python.txt")")" = "$(cygpath -u "$(cygpath -m "$top")")" ] || fail "Python's home isn't the package"

link='irc://irc.example.invalid/#nexchat'
alone 20 --existing "--url=$link" || fail "--existing --url: exit code $?"
arrives link.txt
grep -qF "$link" "$cfg/link.txt" || fail "not the link that was sent"

# what Quit in the menu does (/quit only leaves the server)
alone 20 --existing --command=killall || fail "--existing --command=killall: exit code $?"
i=0
while kill -0 $pid 2>/dev/null; do
	[ $i -lt 300 ] || fail "it didn't quit"
	sleep 0.1; i=$((i+1))
done
code=0; wait $pid || code=$?
pid=
[ $code = 0 ] || fail "quitting: exit code $code"
echo "ok   it quit"
