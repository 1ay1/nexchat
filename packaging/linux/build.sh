#!/bin/sh
# SPDX-License-Identifier: MIT
# The Linux packages, for the machine it runs on (x86_64, aarch64). In a
# container, with nexchat's folder at /src:
#   docker run --rm -v "$PWD:/src" almalinux:9 sh /src/packaging/linux/build.sh
# makes, in dist/, of one build that runs on every distribution with glibc 2.34
# or newer (RHEL 9, Debian 12, Ubuntu 22.04, ...):
#   nexchat-<v>-linux-<arch>.tar.gz     unpack anywhere and run bin/nexchat
#   nexchat_<v>-1_<arch>.deb            Debian, Ubuntu, Mint
#   nexchat-<v>-1.<arch>.rpm            Fedora, RHEL, openSUSE
#   nexchat-<v>-1-<arch>.pkg.tar.zst    Arch
# and in alpine:edge, of one for musl:
#   nexchat_<v>-r1_<arch>.apk           Alpine
# OpenSSL and Lua come with it: distributions have too many versions of them.
# $CACHE, a folder, keeps what's compiled for the next time.
set -eu
src=/src
cache=${CACHE:-/tmp/nexchat-build}    # downloads, and a folder for each C library
openssl=3.5.10
openssl_sum=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
luajit=b82d612fe6d4d9901e63cb9fb9d7ddd201b03180      # the Flatpak's
nfpm=2.43.0

case $(uname -m) in
x86_64)
	arch=x86_64 goarch=amd64 nfpm_arch=x86_64
	nfpm_sum=a80d5f724ed70b192ffa8a2bde469c013cef559c8afa3441eb51dd9a918beb6b ;;
aarch64)
	arch=aarch64 goarch=arm64 nfpm_arch=arm64
	nfpm_sum=cfafa3bee852c45a52f2ebbfb063d715235f934d082dc64301a1b9957f3a4032 ;;
*) echo "no packages for $(uname -m)" >&2; exit 1 ;;
esac

# ---- tools ----
if [ -f /etc/alpine-release ]; then
	libc=musl formats=apk
	apk add -q g++ make cmake meson samurai pkgconf perl linux-headers python3-dev git curl ccache desktop-file-utils
	export LDFLAGS='-static-libstdc++ -static-libgcc'
else
	libc=glibc formats='deb rpm archlinux'
	dnf -qy install epel-release dnf-plugins-core
	dnf config-manager --set-enabled crb
	dnf -qy install gcc-toolset-16-gcc-c++ make git pkgconf-pkg-config python3-devel python3-pip \
		perl-core perl-IPC-Cmd perl-FindBin perl-File-Compare ccache desktop-file-utils
	python3 -m pip install -q meson==1.9.1 ninja cmake==3.31.6
	set +u; . /opt/rh/gcc-toolset-16/enable; set -u
fi
work=$cache/$libc
export CCACHE_DIR="$work/ccache" CCACHE_NOHASHDIR=1
git config --global --add safe.directory '*'
version=$(sed -n "s/^  version: '\(.*\)',.*/\1/p" $src/meson.build)
prefix=$work/prefix
mkdir -p "$prefix"
jobs=$(nproc)

get () { # file url sha256
	[ -f "$cache/$1" ] || curl -fsSL --proto '=https' -o "$cache/$1" "$2"
	echo "$3  $cache/$1" | sha256sum -c - >/dev/null
}

# ---- libraries ----
# OpenSSL under a name of its own (libcrypto-nexchat.so.3, and its symbols'
# versions): Python's ssl brings the system's into the same process. Its "legacy"
# algorithms (FiSH's Blowfish) are in the library: no files of its own
if [ ! -f "$prefix/lib/libssl-nexchat.so.3" ]; then
	get openssl.tar.gz https://github.com/openssl/openssl/releases/download/openssl-$openssl/openssl-$openssl.tar.gz $openssl_sum
	rm -rf "$work/openssl-$openssl"
	tar -xzf "$cache/openssl.tar.gz" -C "$work"
	echo "my %targets = ('nexchat' => { inherit_from => ['linux-$arch'], shlib_variant => '-nexchat' });" > "$work/openssl-$openssl/nexchat.conf"
	( cd "$work/openssl-$openssl"
	  LDFLAGS='' ./Configure nexchat --config=nexchat.conf --prefix="$prefix" --libdir=lib --openssldir=/etc/ssl shared no-module enable-legacy \
		no-tests no-docs no-apps no-quic no-dtls no-cmp no-cms no-ts no-srp no-slh-dsa no-sm2 no-sm3 no-sm4 no-aria no-camellia no-seed no-idea \
		-Os >/dev/null
	  make -s -j"$jobs" build_libs >/dev/null 2>&1 || make build_libs
	  make -s install_dev >/dev/null )
	rm -f "$prefix"/lib/*.a
fi
if [ ! -f "$prefix/lib/libluajit-5.1.a" ]; then
	rm -rf "$work/luajit"
	git init -q "$work/luajit"
	git -C "$work/luajit" fetch -q --depth 1 https://github.com/LuaJIT/LuaJIT.git $luajit
	git -C "$work/luajit" checkout -q FETCH_HEAD
	LDFLAGS='' make -s -C "$work/luajit" -j"$jobs" BUILDMODE=static STATIC_CC="${CC:-gcc} -fPIC" PREFIX="$prefix" >/dev/null
	make -s -C "$work/luajit" BUILDMODE=static PREFIX="$prefix" install >/dev/null
fi
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig"

# ---- nexchat ----
build=$work/build
[ -f "$build/build.ninja" ] || meson setup "$build" $src --prefix=/usr --libdir=lib \
	-Doptimization=s -Ddebug=false -Dportable=true \
	-Dgui=enabled -Dtui=enabled -Ddbus=enabled -Dwith-perl=false -Dinstall-hexchat-compat=false
# a file that has all of mayag takes 4 GB to compile
memory=$(( $(sed -n 's/^MemAvailable: *\([0-9]*\) kB/\1/p' /proc/meminfo) / 4000000 ))
[ "$jobs" -le "$memory" ] || jobs=$(( memory > 0 ? memory : 1 ))
ninja -C "$build" -j"$jobs"
stage=$work/stage
rm -rf "$stage"
DESTDIR=$stage meson install -C "$build" --no-rebuild --strip >/dev/null
for lib in ssl crypto; do
	install -Dm755 "$prefix/lib/lib$lib-nexchat.so.3" "$stage/usr/lib/nexchat/lib$lib-nexchat.so.3"
	strip --strip-unneeded "$stage/usr/lib/nexchat/lib$lib-nexchat.so.3"
done
install -Dm644 $src/LICENSE "$stage/usr/share/licenses/nexchat/LICENSE"
install -Dm644 "$work/openssl-$openssl/LICENSE.txt" "$stage/usr/share/licenses/nexchat/OpenSSL"
install -Dm644 "$work/luajit/COPYRIGHT" "$stage/usr/share/licenses/nexchat/LuaJIT"
"$stage/usr/bin/nexchat" --version

# nothing outside the C library and that: the window's libraries are loaded when it opens
outside=$(for f in "$stage/usr/bin/nexchat" "$stage"/usr/lib/nexchat/*.so.3 "$stage"/usr/lib/nexchat/plugins/*; do
	readelf -d "$f" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'
done | sort -u | grep -vE '^(lib(c|m|dl|pthread|rt)\.so\.[0-9]+|libc\.musl-.*|ld-.*|libgcc_s\.so\.1|libstdc\+\+\.so\.6|lib(ssl|crypto)-nexchat\.so\.3)$' || true)
[ -z "$outside" ] || { echo "it needs $outside" >&2; exit 1; }
if [ $libc = glibc ]; then
	newest=$(readelf -V "$stage/usr/bin/nexchat" "$stage"/usr/lib/nexchat/*.so.3 "$stage"/usr/lib/nexchat/plugins/* | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -n 1)
	echo "needs $newest"
fi

# ---- packages ----
mkdir -p $src/dist
if [ $libc = glibc ]; then
	name=nexchat-$version-linux-$arch
	rm -rf "$work/$name"
	cp -a "$stage/usr" "$work/$name"
	rm -rf "$work/$name/share/dbus-1" "$work/$name/include" "$work/$name/lib/pkgconfig"   # with a path in them, or to build with
	cp $src/LICENSE $src/readme.md "$work/$name"
	tar -C "$work" --owner=0 --group=0 -czf "$src/dist/$name.tar.gz" "$name"
fi
get nfpm.tar.gz https://github.com/goreleaser/nfpm/releases/download/v$nfpm/nfpm_${nfpm}_Linux_$nfpm_arch.tar.gz $nfpm_sum
tar -xzf "$cache/nfpm.tar.gz" -C "$work" nfpm
cd "$work"    # stage/ in nfpm.yaml
rm "$stage/usr/bin/nexchat-tui"    # (named there)
for f in $formats; do
	VERSION=$version ARCH=$goarch ./nfpm pkg -f $src/packaging/linux/nfpm.yaml -p "$f" -t $src/dist/
done
[ -z "${OWNER:-}" ] || chown -R "$OWNER" $src/dist
ls -l $src/dist
