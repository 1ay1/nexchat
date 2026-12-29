#!/bin/sh
# SPDX-License-Identifier: MIT
# Check a nexchat.app is self-contained: copy it somewhere else, run it
# with an empty environment, and fail if it loaded anything from outside
# the bundle and the system, or didn't get a window up.
# usage: osx/check-app.sh path/to/nexchat.app
set -eu
app=$1
tmp=$(mktemp -d)
trap 'kill $p 2>/dev/null || true; rm -rf "$tmp"' EXIT
cp -R "$app" "$tmp/"
mkdir "$tmp/cfg"
printf 'gui_slist_skip = 1\n' > "$tmp/cfg/hexchat.conf"
env -i HOME="$HOME" DYLD_PRINT_LIBRARIES=1 NEXCHAT_WINDOWS_DUMP=1 \
	"$tmp/nexchat.app/Contents/MacOS/nexchat" -d "$tmp/cfg" >"$tmp/log" 2>&1 &
p=$!
# the first start of a fresh bundle is slow on a CI runner (fonts,
# shaders): wait for the window dump, up to 30 s
i=0; while ! grep -q '^window 0:' "$tmp/log" 2>/dev/null && [ $i -lt 60 ]; do sleep 0.5; i=$((i+1)); done
sleep 1
kill $p 2>/dev/null || true
wait $p 2>/dev/null || true

# realpath: /tmp is /private/tmp. /Library/Apple: Rosetta, for the Intel one
bundle=$(cd "$tmp/nexchat.app" && pwd -P)
outside=$(grep -oE '^dyld\[[0-9]+\]: <[^>]*> /[^ ]+' "$tmp/log" | awk '{print $3}' |
	grep -vE "^($bundle|/private$bundle|/usr/lib/|/System/|/Library/Apple/)" | sort -u || true)
fail=0
if [ -n "$outside" ]; then
	echo "loaded from outside the bundle:"; echo "$outside"; fail=1
fi
if ! grep -q 'window 0: .*visible=1' "$tmp/log"; then
	echo "no window:"; grep -v '^dyld\[' "$tmp/log" | head -20; fail=1
fi
if [ $fail = 0 ]; then
	echo "ok: $(grep -c '^dyld\[' "$tmp/log") images loaded, all from the bundle or the system; window up"
fi

# the menu bar icon; closing the window hides it, the Dock brings it back; quit
mkdir -p "$tmp/cfg3"
printf 'gui_slist_skip = 1\ngui_tray = 1\ngui_tray_close = 1\n' > "$tmp/cfg3/hexchat.conf"
env -i HOME="$HOME" NEXCHAT_TRAY_CHECK=1 "$tmp/nexchat.app/Contents/MacOS/nexchat" -n -d "$tmp/cfg3" >/dev/null 2>"$tmp/tray.log" & tp=$!
i=0; while kill -0 $tp 2>/dev/null && [ $i -lt 120 ]; do sleep 0.1; i=$((i + 1)); done
if kill -0 $tp 2>/dev/null; then echo "it didn't quit when asked"; kill $tp; fail=1; fi
if grep -q 'tray: icon=1 items=1[0-9] window=1' "$tmp/tray.log" && grep -q 'closed, window=0' "$tmp/tray.log" && grep -q 'reopened, window=1' "$tmp/tray.log"; then
	echo "ok: the menu bar icon is there; the window closes behind it and comes back"
else
	echo "menu bar icon:"; cat "$tmp/tray.log"; fail=1
fi

# nexchat --tui: the same program in a pty (script(1)), the same check; it
# gets up to 20 s to draw (-t 0: script writes the file as it goes)
env -i HOME="$HOME" TERM=xterm-256color DYLD_PRINT_LIBRARIES=1 \
	script -q -t 0 "$tmp/tui.typescript" sh -c \
	"stty rows 30 cols 100; (i=0; while ! grep -aq Window '$tmp/tui.typescript' && [ \$i -lt 40 ]; do sleep 0.5; i=\$((i+1)); done; kill \$\$) & exec '$tmp/nexchat.app/Contents/MacOS/nexchat' --tui -n -d '$tmp/cfg3' 2>'$tmp/tui.log'" \
	</dev/null >/dev/null 2>&1 || true
tui_outside=$(grep -oE '^dyld\[[0-9]+\]: <[^>]*> /[^ ]+' "$tmp/tui.log" | awk '{print $3}' |
	grep -vE "^($bundle|/private$bundle|/usr/lib/|/System/|/Library/Apple/)" | sort -u || true)
if [ -n "$tui_outside" ]; then
	echo "nexchat --tui loaded from outside the bundle:"; echo "$tui_outside"; fail=1
elif ! grep -aq 'Window' "$tmp/tui.typescript"; then
	echo "nexchat --tui drew nothing:"; grep -v '^dyld\[' "$tmp/tui.log" | head -5; fail=1
else
	echo "ok: nexchat --tui draws the terminal UI"
fi
exit $fail
