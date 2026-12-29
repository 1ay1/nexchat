#!/bin/sh
# SPDX-License-Identifier: MIT
# Windows release packages, from an MSYS2 UCRT64 shell (CLANGARM64 for Windows
# on Arm: "arm64" in the names below) after building:
#   meson setup build --prefix=$MINGW_PREFIX ... && ninja -C build
#   sh win32/package.sh build 0.1.0
# makes, in dist/:
#   nexchat-0.1.0-windows-x64-portable.zip   unzip anywhere and run; settings
#                                             stay in its config\ folder
#   nexchat-0.1.0-windows-x64-setup.exe      installer (Start menu, uninstall,
#                                             irc:// links), if Inno Setup's
#                                             iscc is on PATH
# Both carry nexchat.exe, the DLLs it loads (found by ntldd, so nothing
# extra), and nexchat's plugins.
set -eu
build=$1
version=$2
here=$(cd "$(dirname "$0")/.." && pwd)
stage=$here/dist/stage/nexchat
prefix=${MINGW_PREFIX:-/ucrt64}
case ${MSYSTEM_CARCH:-} in aarch64) arch=arm64 ;; *) arch=x64 ;; esac
rm -rf "$here/dist/stage"
mkdir -p "$stage"

# nexchat itself, laid out as installed (bin/, share/, lib/): DESTDIR
# joins the prefix as Windows spells it (D:/.../ucrt64), so find where
# the binary landed instead of guessing the path
DESTDIR="$here/dist/stage/root" meson install -C "$build" --no-rebuild --strip >/dev/null
exe=$(find "$here/dist/stage/root" -path '*/bin/nexchat.exe' | head -1)
[ -n "$exe" ] || { echo "nexchat.exe wasn't installed" >&2; exit 1; }
root=$(dirname "$(dirname "$exe")")
cp -R "$root"/. "$stage"/
rm -rf "$here/dist/stage/root"

# Python's standard library, which its plugin can't start without, less what
# no script needs. Compiled here, so that nothing is written (and left behind)
# where it's installed
if [ -f "$stage/lib/nexchat/plugins/python.dll" ]; then
	py=$(python -c 'import sys; print("python%d.%d" % sys.version_info[:2])' | tr -d '\r')
	mkdir -p "$stage/lib/$py"
	( cd "$prefix/lib/$py" && tar cf - --exclude=./site-packages --exclude=./test --exclude=./idlelib \
		--exclude=./tkinter --exclude=./turtledemo --exclude=./turtle.py --exclude=./ensurepip \
		--exclude=./Tools --exclude=./pydoc_data --exclude=./venv \
		--exclude='./config-*' --exclude=__pycache__ --exclude='_test*.pyd' \
		--exclude='_ctypes_test*' --exclude='_tkinter*' --exclude='*xxlimited*' --exclude='*xxsubtype*' \
		--exclude='_xxtest*' . ) | ( cd "$stage/lib/$py" && tar xf - )
	python -m compileall -q --invalidation-mode unchecked-hash \
		"$(cygpath -m "$stage/lib/$py")"
fi

# every DLL the program and its plugins load, from the MSYS2 prefix
deps () {
	ntldd -R "$@" 2>/dev/null | sed -n 's/.*=> \(.*\.dll\).*/\1/ip' |
		tr '\\' '/' | grep -i "$(cygpath -m "$prefix")" | sort -u
}
for f in $(deps "$stage"/bin/*.exe "$stage"/lib/nexchat/plugins/*.dll $(find "$stage/lib" -name '*.pyd')); do
	cp -n "$(cygpath -u "$f")" "$stage/bin/" 2>/dev/null || true
done

# licence and readme
mkdir -p "$stage/share/doc/nexchat"
cp "$here/LICENSE" "$stage/share/doc/nexchat/LICENSE.txt"
cp "$here/THIRD_PARTY_NOTICES.md" "$stage/share/doc/nexchat/"
# and those of the DLLs: MSYS2 has each package's in share/licenses
for f in "$stage"/bin/*.dll; do pacman -Qqo "$prefix/bin/$(basename "$f")" 2>/dev/null || true; done | sort -u |
while read -r package; do
	name=${package#"$MINGW_PACKAGE_PREFIX"-}
	[ -d "$prefix/share/licenses/$name" ] || { echo "warning: MSYS2 has no license text for $package" >&2; continue; }
	mkdir -p "$stage/share/doc/nexchat/licenses"
	cp -R "$prefix/share/licenses/$name" "$stage/share/doc/nexchat/licenses/"
done
cp "$here/readme.md" "$stage/share/doc/nexchat/readme.md"

# nothing a user runs needs these
rm -rf "$stage/include" "$stage/lib/pkgconfig" "$stage/share/man" "$stage/share/applications" \
	"$stage/share/metainfo" "$stage/share/dbus-1"
find "$stage" -name '*.a' -delete

# ---- portable zip: the same folder plus the marker that keeps settings
# beside the program instead of in AppData ----
mkdir -p "$here/dist"
portable=$here/dist/nexchat-$version-windows-$arch-portable
rm -rf "$portable" "$portable.zip"
cp -R "$stage" "$portable"
: > "$portable/portable-mode"	# next to bin\: src/next/desktop-windows.cpp looks there
# a top-level launcher so it's obvious what to run
cat > "$portable/nexchat.bat" <<'EOF'
@start "" "%~dp0bin\nexchat.exe" %*
EOF
( cd "$here/dist" && 7z a -tzip -mx=9 "$(basename "$portable").zip" "$(basename "$portable")" >/dev/null )
rm -rf "$portable"
echo "made dist/$(basename "$portable").zip"

# ---- installer ----
if command -v iscc >/dev/null 2>&1; then
	iscc -Q -DAPPVER="$version" -DARCH=$arch -DSTAGE="$(cygpath -w "$stage")" \
		-DOUTDIR="$(cygpath -w "$here/dist")" -DSRCDIR="$(cygpath -w "$here")" \
		"$(cygpath -w "$here/win32/installer/nexchat.iss")"
	echo "made dist/nexchat-$version-windows-$arch-setup.exe"
else
	echo "iscc (Inno Setup) not found: no installer made" >&2
fi
