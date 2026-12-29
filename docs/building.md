# Build from source

How to compile nexchat on Linux, macOS and Windows, choose build options, run the tests, and make packages and releases.

## What you need

| Tool or library | Version | Needed for |
|---|---|---|
| Meson, with Ninja | 1.1.0 or later | Everything. Meson is the build system. |
| OpenSSL | 3.0.0 or later | TLS (encrypted connections). |
| C++ compiler | GCC 16 or clang 22 | Everything: nexchat is C++26. The plugins are C11. |
| CMake | | The libraries the window and the terminal are drawn with. |
| Python 3 | | Build scripts. |
| Wayland, libxkbcommon | | The window on Linux. |

Apple's own clang (the one in Xcode) is not new enough. Use Homebrew's.

> [!NOTE]
> The window and the terminal client are both built by default. `-Dgui=disabled` or `-Dtui=disabled` leaves one out.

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

The program is `build/src/next/nexchat`. Start the terminal client with `build/src/next/nexchat --tui`. To install it:

```sh
sudo ninja -C build install
```

### Linux

On Ubuntu 24.04, this is what the project's own test build installs. GCC 16 comes from the toolchain PPA:

```sh
sudo apt-get install -y meson libluajit-5.1-dev libperl-dev \
  libssl-dev python3-dev desktop-file-utils cmake python3-pyte
sudo add-apt-repository -y ppa:ubuntu-toolchain-r/test
sudo apt-get update && sudo apt-get install -y g++-16
CXX=g++-16 meson setup build
ninja -C build
```

On Arch, the packages include `git meson ninja cmake python perl luajit openssl wayland libxkbcommon`. The full list is in `packaging/arch/nexchat-git/PKGBUILD`, which also builds a package for you: see Packages below.

### Terminal client only

```sh
meson setup build -Dgui=disabled
```

This leaves the window out. The program then always starts in the terminal.

### macOS

```sh
brew install meson ninja pkg-config cmake openssl@3 llvm
CXX=$(brew --prefix llvm)/bin/clang++ meson setup build
ninja -C build
ninja -C build app
```

`ninja -C build app` makes the app bundle, `build/nexchat.app`. `sh osx/check-app.sh build/nexchat.app` checks the bundle, as the release build does.

The release build for macOS turns the script plugins and D-Bus off: `-Ddbus=disabled -Dwith-perl=false -Dwith-python=false -Dwith-lua=false`. There is no D-Bus on macOS either way.

### Windows

Use an MSYS2 UCRT64 shell.

```sh
pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-pkg-config \
  mingw-w64-ucrt-x86_64-meson mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-luajit mingw-w64-ucrt-x86_64-python \
  mingw-w64-ucrt-x86_64-openssl
meson setup build -Dgui=enabled -Ddbus=disabled -Dwith-perl=false
ninja -C build
```

The terminal client does not build on Windows yet.

On Windows on Arm it's the CLANGARM64 shell, and `mingw-w64-clang-aarch64-` packages: `clang` in place of `gcc`, `pkgconf` in place of `pkg-config`.

To build it on Linux, put [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)'s `bin` on `PATH`, unpack MSYS2's `mingw-w64-clang-x86_64-openssl` package (`mingw-w64-clang-aarch64-openssl` for Arm), and give Meson the cross file (`win32/cross-clangarm64.ini` for Arm):

```sh
meson setup build-win --cross-file win32/cross-clang64.ini \
  -Dpkg_config_path=/path/to/clang64/lib/pkgconfig -Dtui=disabled -Dplugin=false
```

## Options

Set an option with `-Dname=value` on the `meson setup` line. Options marked auto, enabled, disabled take one of those three words.

| Option | Default | What it does |
|---|---|---|
| `gui` | auto | The window. |
| `tui` | auto | The terminal client (`nexchat --tui`). |
| `plugin` | true | Support for loadable plugins. |
| `dbus` | auto | The tray icon, notifications, a single instance and the scripting interface over D-Bus. Not on macOS and Windows. |
| `with-lua` | `luajit` | Lua script plugin: the pkg-config name to use, or `false`. |
| `with-perl` | `perl` | Perl script plugin: the path to perl, or `false`. |
| `with-python` | `python3` | Python script plugin: the pkg-config name to use, or `false`. |
| `with-checksum` | true | DCC checksum plugin. |
| `with-fishlim` | true | FiSH encryption plugin. |
| `with-sysinfo` | true | System information plugin. |
| `with-exec`, `with-winamp` | true | `/exec` and Winamp plugins. Windows only. |
| `install-hexchat-compat` | true | Also installs `hexchat-plugin.h` and its `.pc` file, so HexChat plugins build unchanged. Turn it off when HexChat is installed too. |
| `install-appdata` | true | Installs the appdata files app stores read. |
| `install-plugin-metainfo` | false | Installs metainfo files for the plugins, for distributions that split packages. |

`-Dauto_features=enabled` is Meson's own switch: it turns every auto option on, so a missing requirement is an error.

## Tests

```sh
meson setup build
ninja -C build
meson test -C build --print-errorlogs
```

To run a few, name them: `meson test -C build smoke-text reply`.

The scripts are in `tests/`. Many of them run `nexchat-text` (the program without a screen, built for this and not installed) and check what happens: replies, chat history, multi-line messages, hostile input, STS, copying a HexChat config, and that every setting and Network List field survives a save and a restart. `tests/fake_ircd.py` is a small fake IRC server for them. The `tui-*.py` scripts drive the terminal client with keys and the mouse in a pseudo-terminal, and need the Python package `pyte`. `gui-smoke.sh` is the window's smoke test, and `perf/flood.py` checks the window keeps up with a channel of thousands and a flood of lines. The bouncer tests run against real soju, ZNC and Ergo servers that `tests/bnc/fetch.sh` downloads, and are skipped without them. `tests/fuzz/run.sh` feeds made-up input to everything that reads what strangers send; it needs clang. On macOS, install `coreutils` for the `timeout` command the tests use.

## Draw the window to a file

```sh
NEXCHAT_SHOT=out.png build/src/next/nexchat
```

With `NEXCHAT_SHOT` set, nexchat draws its window into that PNG file and exits. No window opens. It runs for 1500 milliseconds first. `NEXCHAT_SHOT_MS` changes that:

```sh
NEXCHAT_SHOT=out.png NEXCHAT_SHOT_MS=3000 build/src/next/nexchat
```

`build/src/fe-maya/tui-gallery` shows every widget of the terminal client in your terminal.

## Packages

| Package | How it is made |
|---|---|
| Arch | `makepkg -si` in `packaging/arch/nexchat-git`. It builds the latest master with both interfaces and the Lua, Perl and Python plugins. It sets `-Dinstall-hexchat-compat=false`, so it installs next to HexChat. |
| Linux packages | `docker run --rm -v "$PWD:/src" almalinux:9 sh /src/packaging/linux/build.sh` writes the `.deb`, `.rpm`, Arch package and `.tar.gz` to `dist/`; with `alpine:edge`, the `.apk`. `packaging/linux/check.sh` installs and runs one in a container of its distribution. |
| macOS disk image | `ninja -C build app`, then `sh osx/make-dmg.sh build/nexchat.app 0.5.0` writes `dist/nexchat-0.5.0-macos-<arch>.dmg`. |
| Windows | Set up with `--prefix=/ucrt64`, build, then `sh win32/package.sh build 0.5.0`. It writes the portable zip to `dist/`, and the installer too if Inno Setup's `iscc` is on your `PATH`. It needs `ntldd` and `7z`. |
| Flatpak | The manifest is `flatpak/io.github.nexchat.json`. It builds the window without the terminal client. |

## Making a release

Set the version in `meson.build`, commit, then tag and push:

```sh
git tag v0.5.0 && git push origin v0.5.0
```

`.github/workflows/release.yml` does the rest:

1. It checks that the tag and the version in `meson.build` agree, and makes the source tarball.
2. It builds the macOS `.dmg`s (Apple Silicon and Intel), the Windows installers and portable zips, and the Linux packages and `.flatpak`s (x64 and ARM).
3. It runs the tests on Linux, macOS and Windows. A package whose tests fail is left out.
4. It writes `SHA256SUMS.txt` and publishes what's done as a GitHub Release, whose notes say what's missing. "Re-run failed jobs" adds that later.

Running the workflow by hand with a version makes a draft release instead. The packages are not signed yet.
