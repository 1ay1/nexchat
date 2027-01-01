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
web=
trap 'kill $ircd $web 2>/dev/null || true; rm -rf "$tmp"' EXIT

mkdir "$tmp/cfg"
printf 'gui_slist_skip = 1\nirc_nick1 = tester\nirc_user_name = tester\nirc_real_name = tester\n' > "$tmp/cfg/hexchat.conf"
python3 "$here/fake_ircd.py" --demo --caps "message-tags" --timeout 60 --log "$tmp/server.log" --portfile "$tmp/port" > "$tmp/ircd.log" 2>&1 &
ircd=$!
# tests/pictures, for the picture viewer, and a page whose address looks like one
python3 - "$here/pictures" "$tmp/webport" > /dev/null 2>&1 <<'EOF' &
import functools, http.server, os, socket, sys
socket.getfqdn = lambda name="": name      # a Mac takes longer to look 127.0.0.1 up than we wait
class H(http.server.SimpleHTTPRequestHandler):
    extensions_map = {".gif": "image/gif", ".webp": "image/webp", ".jpg": "image/jpeg", "": "application/octet-stream"}
    def do_GET(self):
        if self.path == "/big.gif":     # bigger than the window, it says
            body = open(os.path.join(sys.argv[1], "interlaced.gif"), "rb").read()
            self.send_response(200)
            self.send_header("Content-Type", "image/gif")
            self.end_headers()
            return self.wfile.write(body[:6] + (3000).to_bytes(2, "little") + (2000).to_bytes(2, "little") + body[10:])
        if self.path != "/page.png":
            return super().do_GET()
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.end_headers()
        self.wfile.write(b"<p>a page about a picture</p>")
s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(H, directory=sys.argv[1]))
open(sys.argv[2] + ".new", "w").write(str(s.server_address[1]))
os.rename(sys.argv[2] + ".new", sys.argv[2])
s.serve_forever()
EOF
web=$!
i=0; while { [ ! -s "$tmp/port" ] || [ ! -s "$tmp/webport" ]; } && [ $i -lt 100 ]; do sleep 0.1; i=$((i+1)); done
NEXCHAT_TEST_PICTURES="http://127.0.0.1:$(cat "$tmp/webport")/"
export NEXCHAT_TEST_PICTURES NEXCHAT_HTTPGET_ALLOW_LOCAL=1
# the browser: it only writes down what it was asked for
mkdir "$tmp/bin"
printf '#!/bin/sh\necho "$1" >> "%s"\n' "$tmp/opened" > "$tmp/bin/xdg-open"
chmod +x "$tmp/bin/xdg-open"
PATH=$tmp/bin:$PATH
NEXCHAT_TEST_OPENED=$tmp/opened
export PATH NEXCHAT_TEST_OPENED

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
