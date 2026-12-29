#!/bin/sh
# SPDX-License-Identifier: MIT
# OpenSSL for the Mac app (osx/make-app.py puts it in): Homebrew's runs only on
# the macOS it was made for, and there's none for Intel.
# usage: MACOSX_DEPLOYMENT_TARGET=13.3 osx/openssl.sh arm64|x86_64 PREFIX
set -eu
arch=$1 prefix=$2
version=3.5.10
sum=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
[ ! -f "$prefix/lib/libssl.dylib" ] || exit 0
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
curl -fsSL -o "$tmp/openssl.tar.gz" https://github.com/openssl/openssl/releases/download/openssl-$version/openssl-$version.tar.gz
echo "$sum  $tmp/openssl.tar.gz" | shasum -a 256 -c - >/dev/null
tar -xzf "$tmp/openssl.tar.gz" -C "$tmp"
cd "$tmp/openssl-$version"
# no-module: its "legacy" algorithms (FiSH's Blowfish) are in the library. The
# rest is what no IRC server asks for, as in packaging/linux/build.sh
CC=/usr/bin/clang ./Configure "darwin64-$arch-cc" --prefix="$prefix" --libdir=lib --openssldir=/etc/ssl shared no-module enable-legacy \
	no-tests no-docs no-apps no-quic no-dtls no-cmp no-cms no-ts no-srp no-slh-dsa no-sm2 no-sm3 no-sm4 no-aria no-camellia no-seed no-idea \
	-Os >/dev/null
make -s -j"$(sysctl -n hw.ncpu)" build_libs >/dev/null
make -s install_dev >/dev/null
rm -f "$prefix"/lib/*.a
cp LICENSE.txt "$prefix/"
