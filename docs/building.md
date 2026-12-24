# Build from source

How to compile nexchat on Linux, macOS and Windows, choose build options, run the tests, and make packages and releases.

## What you need

| Tool or library | Version | Needed for |
|---|---|---|
| Meson, with Ninja | 0.61.0 or later | Everything. Meson is the build system. |
| C compiler | C11 (`gnu11`) | The core. |
| GLib (`gio-2.0`) | 2.76.0 or later | The core. |
| OpenSSL | 3.0.0 or later | TLS (encrypted connections). |
| C++ compiler | GCC 16 or clang 22 | The window and the terminal client. Both are C++26. |
| CMake | | The window and the terminal client. |
| Python 3 | | Build scripts. |
| Wayland, libxkbcommon | | The window on Linux. |

Apple's own clang (the one in Xcode) is not new enough for the C++ parts. Use Homebrew's.

> [!NOTE]
> By default the window and the terminal client are built only if the compiler and CMake are good enough. If not, they are left out without an error. Pass `-Dgui=enabled` or `-Dtui=enabled` to get an error instead.

## Get the source

```sh
git clone https://github.com/1ay1/nexchat.git
cd nexchat
git submodule update --init
```

The last line fetches the libraries nexchat is drawn with, into `third_party`: `jaal` (runs both interfaces), `mayag` (draws the window) and `maya` (draws the terminal). Without them the setup stops and tells you to run it.

Each release also has a source tarball, `nexchat-<version>.tar.xz`, with these libraries inside.

## Build

```sh
meson setup build
ninja -C build
```

The program is `build/src/nexchat/nexchat`. Start the terminal client with `build/src/nexchat/nexchat --tui`. To install it:

```sh
sudo ninja -C build install
```

### Linux

On Ubuntu 24.04, this is what the project's own test build installs. GCC 16 comes from the toolchain PPA:

```sh
sudo apt-get install -y meson libglib2.0-dev libluajit-5.1-dev libpci-dev libperl-dev \
  libssl-dev python3-dev python3-cffi desktop-file-utils gettext cmake python3-pyte
sudo add-apt-repository -y ppa:ubuntu-toolchain-r/test
sudo apt-get update && sudo apt-get install -y g++-16
CXX=g++-16 meson setup build
ninja -C build
```

On Arch, the packages include `git meson ninja cmake python perl luajit python-cffi glib2 openssl pciutils wayland libxkbcommon`. The full list is in `packaging/arch/nexchat-git/PKGBUILD`, which also builds a package for you: see Packages below.

### Terminal client only

```sh
meson setup build -Dgui=disabled
```

This leaves the window out. The program then always starts in the terminal. It still needs the C++26 compiler and CMake.

### macOS

```sh
brew install meson ninja pkg-config cmake openssl@3 gettext glib llvm
CXX=$(brew --prefix llvm)/bin/clang++ meson setup build
ninja -C build
ninja -C build app
```

`ninja -C build app` makes the app bundle, `build/nexchat.app`. `sh osx/check-app.sh build/nexchat.app` checks the bundle, as the release build does.

The release build for macOS turns the script plugins and D-Bus off: `-Ddbus=disabled -Dwith-perl=false -Dwith-python=false -Dwith-lua=false`. D-Bus is off on macOS anyway unless you ask for it.

### Windows

Use an MSYS2 UCRT64 shell.

```sh
pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-pkg-config \
  mingw-w64-ucrt-x86_64-meson mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-glib2 \
  mingw-w64-ucrt-x86_64-luajit mingw-w64-ucrt-x86_64-python-cffi \
  mingw-w64-ucrt-x86_64-gettext mingw-w64-ucrt-x86_64-openssl
meson setup build -Dgui=enabled -Ddbus=disabled -Dwith-perl=false
ninja -C build
```

The terminal client does not build on Windows yet.

## Options

Set an option with `-Dname=value` on the `meson setup` line. Options marked auto, enabled, disabled take one of those three words.

| Option | Default | What it does |
|---|---|---|
| `gui` | auto | The window. |
| `tui` | auto | The terminal client (`nexchat --tui`). |
| `text-frontend` | false | Also builds `nexchat-text`, a plain text program. Most tests use it. |
| `tls` | enabled | TLS connections. Needs OpenSSL. |
| `plugin` | true | Support for loadable plugins. |
| `dbus` | auto | Single instance and the scripting interface over D-Bus. Unix only. |
| `with-lua` | `luajit` | Lua script plugin: the pkg-config name to use, or `false`. |
| `with-perl` | `perl` | Perl script plugin: the path to perl, or `false`. |
| `with-python` | `python3` | Python script plugin: the pkg-config name to use, or `false`. |
| `with-perl-legacy-api` | false | The old IRC Perl module, for old scripts. |
| `with-checksum` | true | DCC checksum plugin. |
| `with-fishlim` | true | FiSH encryption plugin. Needs OpenSSL. |
| `with-sysinfo` | true | System information plugin. Needs libpci on Unix. |
| `with-exec`, `with-winamp` | true | `/exec` and Winamp plugins. Windows only. |
| `install-hexchat-compat` | true | Also installs `hexchat-plugin.h` and its `.pc` file, so HexChat plugins build unchanged. Turn it off when HexChat is installed too. |
| `install-appdata` | true | Installs the appdata files app stores read. |
| `install-plugin-metainfo` | false | Installs metainfo files for the plugins, for distributions that split packages. |
| `dbus-service-use-appid` | false | Names the D-Bus service after the app id. The Flatpak needs it. |

`-Dauto_features=enabled` is Meson's own switch: it turns every auto option on, so a missing requirement is an error.

## Tests

```sh
meson setup build -Dtext-frontend=true
ninja -C build
meson test -C build --print-errorlogs
```

Most tests need `-Dtext-frontend=true`. To run a few, name them: `meson test -C build smoke-text reply`.

The scripts are in `tests/`. Most of them run `nexchat-text` and check what happens: replies, chat history, multi-line messages, hostile input, STS, copying a HexChat config, and that every setting and Network List field survives a save and a restart. `tests/fake_ircd.py` is a small fake IRC server for them. The `tui-*.py` scripts drive the terminal client with keys and the mouse in a pseudo-terminal, and need the Python package `pyte`. `gui-smoke.sh` is the window's smoke test, and `perf/flood.py` checks the window keeps up with a channel of thousands and a flood of lines. The bouncer tests run against real soju, ZNC and Ergo servers that `tests/bnc/fetch.sh` downloads, and are skipped without them. On macOS, install `coreutils` for the `timeout` command the tests use.

## Draw the window to a file

```sh
NEXCHAT_SHOT=out.png build/src/nexchat/nexchat
```

With `NEXCHAT_SHOT` set, nexchat draws its window into that PNG file and exits. No window opens. It runs for 1500 milliseconds first. `NEXCHAT_SHOT_MS` changes that:

```sh
NEXCHAT_SHOT=out.png NEXCHAT_SHOT_MS=3000 build/src/nexchat/nexchat
```

`build/src/fe-maya/tui-gallery` shows every widget of the terminal client in your terminal.

## Packages

| Package | How it is made |
|---|---|
| Arch | `makepkg -si` in `packaging/arch/nexchat-git`. It builds the latest master with both interfaces and the Lua, Perl and Python plugins. It sets `-Dinstall-hexchat-compat=false`, so it installs next to HexChat. |
| macOS disk image | `ninja -C build app`, then `sh osx/make-dmg.sh build/nexchat.app 0.3.2` writes `dist/nexchat-0.3.2-macos-<arch>.dmg`. |
| Windows | Set up with `--prefix=/ucrt64`, build, then `sh win32/package.sh build 0.3.2`. It writes the portable zip to `dist/`, and the installer too if Inno Setup's `iscc` is on your `PATH`. It needs `ntldd` and `7z`. |
| Flatpak | The manifest is `flatpak/io.github.nexchat.json`. It builds the window without the terminal client. |

## Making a release

Set the version in `meson.build`, commit, then tag and push:

```sh
git tag v0.3.2 && git push origin v0.3.2
```

`.github/workflows/release.yml` does the rest:

1. It checks that the tag and the version in `meson.build` agree, and makes the source tarball.
2. It builds the macOS `.dmg`, the Windows installer and portable zip, and the Linux `.flatpak`.
3. It runs the tests on Linux, macOS and Windows. Nothing is published unless they pass.
4. It writes `SHA256SUMS.txt` and publishes everything as a GitHub Release.

Running the workflow by hand with a version makes a draft release instead. The packages are not signed yet.
