#!/bin/sh
# Windows release packages, from an MSYS2 UCRT64 shell after building:
#   meson setup build --prefix=/ucrt64 ... && ninja -C build
#   sh win32/package.sh build 0.1.0
# makes, in dist/:
#   nexchat-0.1.0-windows-x64-portable.zip   unzip anywhere and run; settings
#                                             stay in its config\ folder
#   nexchat-0.1.0-windows-x64-setup.exe      installer (Start menu, uninstall,
#                                             irc:// links), if Inno Setup's
#                                             iscc is on PATH
# Both carry nexchat.exe, the DLLs it loads (found by ntldd, so nothing
# extra), and nexchat's translations and plugins.
set -eu
build=$1
version=$2
here=$(cd "$(dirname "$0")/.." && pwd)
stage=$here/dist/stage/nexchat
prefix=${MINGW_PREFIX:-/ucrt64}
rm -rf "$here/dist/stage"
mkdir -p "$stage"

# nexchat itself, laid out as installed (bin/, share/, lib/): DESTDIR
# joins the prefix as Windows spells it (D:/.../ucrt64), so find where
# the binary landed instead of guessing the path
DESTDIR="$here/dist/stage/root" meson install -C "$build" --no-rebuild >/dev/null
exe=$(find "$here/dist/stage/root" -path '*/bin/nexchat.exe' | head -1)
[ -n "$exe" ] || { echo "nexchat.exe wasn't installed" >&2; exit 1; }
root=$(dirname "$(dirname "$exe")")
cp -R "$root"/. "$stage"/
rm -rf "$here/dist/stage/root"

# Python's standard library, which its plugin can't start without, less what
# no script needs; and cffi's module, which the plugin is made with. Compiled
# here, so that nothing is written (and left behind) where it's installed
if [ -f "$stage/lib/nexchat/plugins/python.dll" ]; then
	py=$(python -c 'import sys; print("python%d.%d" % sys.version_info[:2])' | tr -d '\r')
	mkdir -p "$stage/lib/$py/site-packages"
	( cd "$prefix/lib/$py" && tar cf - --exclude=./site-packages --exclude=./test --exclude=./idlelib \
		--exclude=./tkinter --exclude=./turtledemo --exclude=./turtle.py --exclude=./ensurepip \
		--exclude=./Tools --exclude='./config-*' --exclude=__pycache__ --exclude='_test*.pyd' \
		--exclude='_ctypes_test*' --exclude='_tkinter*' --exclude='*xxlimited*' --exclude='*xxsubtype*' \
		--exclude='_xxtest*' . ) | ( cd "$stage/lib/$py" && tar xf - )
	cp "$prefix/lib/$py"/site-packages/_cffi_backend*.pyd "$stage/lib/$py/site-packages/"
	python -m compileall -q --invalidation-mode unchecked-hash \
		"$(cygpath -m "$stage/lib/$py")" "$(cygpath -m "$stage/lib/nexchat/python")"
fi

# every DLL the program and its plugins load, from the MSYS2 prefix
deps () {
	ntldd -R "$@" 2>/dev/null | sed -n 's/.*=> \(.*\.dll\).*/\1/ip' |
		tr '\\' '/' | grep -i "$(cygpath -m "$prefix")" | sort -u
}
for f in $(deps "$stage"/bin/*.exe "$stage"/lib/nexchat/plugins/*.dll $(find "$stage/lib" -name '*.pyd')); do
	cp -n "$(cygpath -u "$f")" "$stage/bin/" 2>/dev/null || true
done
# GLib's own translations, next to nexchat's
for d in "$prefix"/share/locale/*/LC_MESSAGES; do
	l=$(basename "$(dirname "$d")")
	[ -f "$d/glib20.mo" ] && mkdir -p "$stage/share/locale/$l/LC_MESSAGES" &&
		cp "$d/glib20.mo" "$stage/share/locale/$l/LC_MESSAGES/"
done

# licence and readme
mkdir -p "$stage/share/doc/nexchat"
cp "$here/COPYING" "$stage/share/doc/nexchat/COPYING.txt"
cp "$here/readme.md" "$stage/share/doc/nexchat/readme.md"

# nothing a user runs needs these
rm -rf "$stage/include" "$stage/lib/pkgconfig" "$stage/share/man" "$stage/share/applications" \
	"$stage/share/metainfo" "$stage/share/dbus-1"
find "$stage" -name '*.a' -delete

# ---- portable zip: the same folder plus the marker that keeps settings
# beside the program instead of in AppData ----
mkdir -p "$here/dist"
portable=$here/dist/nexchat-$version-windows-x64-portable
rm -rf "$portable" "$portable.zip"
cp -R "$stage" "$portable"
: > "$portable/portable-mode"	# next to bin\: the "installation directory" GLib reports
# a top-level launcher so it's obvious what to run
cat > "$portable/nexchat.bat" <<'EOF'
@start "" "%~dp0bin\nexchat.exe" %*
EOF
( cd "$here/dist" && 7z a -tzip -mx=9 "$(basename "$portable").zip" "$(basename "$portable")" >/dev/null )
rm -rf "$portable"
echo "made dist/$(basename "$portable").zip"

# ---- installer ----
if command -v iscc >/dev/null 2>&1; then
	iscc -Q -DAPPVER="$version" -DSTAGE="$(cygpath -w "$stage")" \
		-DOUTDIR="$(cygpath -w "$here/dist")" -DSRCDIR="$(cygpath -w "$here")" \
		"$(cygpath -w "$here/win32/installer/nexchat.iss")"
	echo "made dist/nexchat-$version-windows-x64-setup.exe"
else
	echo "iscc (Inno Setup) not found: no installer made" >&2
fi
