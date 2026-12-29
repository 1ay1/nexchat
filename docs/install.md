# Install

How to install, update and remove nexchat on macOS, Linux and Windows, and how to check a download.

## The short way

One line installs the latest release. Run the same line again to update. None of them needs admin rights.

| System | Command |
|---|---|
| macOS 13.3 or later (Apple Silicon, Intel) | `curl -fsSL https://1ay1.github.io/nexchat/install.sh \| sh` |
| macOS, with Homebrew | `brew install --cask 1ay1/nexchat/nexchat` |
| Linux (x86_64, aarch64) | `curl -fsSL https://1ay1.github.io/nexchat/install.sh \| sh` |
| Debian, Ubuntu, Fedora, openSUSE, Arch, Alpine | [a package](#packages) from the release |
| Arch Linux, the latest code | `yay -S nexchat-git` |
| Windows (64-bit, x64 or Arm), in PowerShell | `irm https://1ay1.github.io/nexchat/install.ps1 \| iex` |

The two scripts check what they download against the release's `SHA256SUMS.txt` and stop if it doesn't match.

If you used HexChat before, your settings are copied on first start. See [Coming from HexChat](coming-from-hexchat.md).

## macOS

```sh
curl -fsSL https://1ay1.github.io/nexchat/install.sh | sh
```

The script:

- downloads `nexchat-<version>-macos-arm64.dmg` (`-macos-x86_64.dmg` on an Intel Mac) and checks it,
- copies `nexchat.app` into `/Applications`, or into `~/Applications` if it can't write there, replacing an older copy,
- writes a small `nexchat` command to `~/.local/bin`, so you can type `nexchat` in a terminal. A file of your own with that name is left alone.

Start it with `open -a nexchat` or from Applications. If the script says `~/.local/bin` isn't on your `PATH`, add it to use the `nexchat` command.

The Intel package is there from 0.5.3 on.

> [!NOTE]
> If nexchat is running while you update, it keeps the old version until you quit and reopen it.

### By hand

Download the `.dmg` from [GitHub Releases](https://github.com/1ay1/nexchat/releases/latest), open it, and drag nexchat to Applications. The app isn't notarized yet, so the first time, right-click nexchat and choose Open.

## Linux

```sh
curl -fsSL https://1ay1.github.io/nexchat/install.sh | sh
```

On Linux the script installs the Flatpak, a package format that runs the same on every distribution. It:

- needs the `flatpak` command. If it's missing, the script prints the command that installs it on your distribution and stops. Install it, then run the script again.
- downloads `nexchat-<version>-linux-x86_64.flatpak` (`-linux-aarch64` on ARM) and checks it,
- adds the Flathub remote for your user (if you don't have it) and installs the Flatpak for your user only. The first time, this also fetches the runtime the package needs, which is a large download.
- writes a `nexchat` command to `~/.local/bin` that runs `flatpak run io.github.nexchat`.

Start it with `nexchat` or from your app menu. The window needs a Wayland session.

The aarch64 package is there from 0.5.0 on. On other machines [build from source](building.md).

> [!NOTE]
> The Flatpak is built without the terminal client. The [packages](#packages) have it: `nexchat --tui`.

### Packages

From 0.5.3 on, every release has a package for each of these, for x86_64 and ARM (aarch64). Download yours from [GitHub Releases](https://github.com/1ay1/nexchat/releases/latest), then install it in the folder it's in:

| Distribution | File | Command |
|---|---|---|
| Debian 12, Ubuntu 22.04, Mint 21 or later | `nexchat_<version>-1_amd64.deb`, `_arm64.deb` | `sudo apt install ./nexchat_*.deb` |
| Fedora, RHEL 9 or later, Rocky, Alma | `nexchat-<version>-1.x86_64.rpm`, `.aarch64.rpm` | `sudo dnf install ./nexchat-*.rpm` |
| openSUSE | the same `.rpm` | `sudo zypper install --allow-unsigned-rpm ./nexchat-*.rpm` |
| Arch | `nexchat-<version>-1-x86_64.pkg.tar.zst`, `-aarch64` | `sudo pacman -U nexchat-*.pkg.tar.zst` |
| Alpine | `nexchat_<version>-r1_x86_64.apk`, `_aarch64.apk` | `sudo apk add --allow-untrusted ./nexchat_*.apk` |
| Any other with glibc 2.34 or later | `nexchat-<version>-linux-x86_64.tar.gz`, `-aarch64` | Unpack it anywhere and run `bin/nexchat`. Nothing is installed. |

They have the window, the terminal client (`nexchat --tui`), and Lua and Python scripts. Python scripts need Python 3.9 or later on your system. Perl scripts need a build from source, or `nexchat-git` on Arch. To update, install the newer package the same way.

### The Flatpak by hand

Download the `.flatpak` file from [GitHub Releases](https://github.com/1ay1/nexchat/releases/latest), then:

```sh
flatpak install --user nexchat-*.flatpak
flatpak run io.github.nexchat
```

### Arch Linux

```sh
yay -S nexchat-git
```

`nexchat-git` is in the AUR (the Arch User Repository). It builds the latest code from the master branch, with the window, the terminal client, and the Lua, Perl and Python script plugins. It can be installed next to HexChat. It is built for x86_64 and aarch64.

## Windows

```powershell
irm https://1ay1.github.io/nexchat/install.ps1 | iex
```

The script downloads `nexchat-<version>-windows-x64-setup.exe` (`-windows-arm64` on Windows on Arm, from 0.5.0 on), checks it, and runs it silently for your user. You get a Start menu entry, `irc://` and `ircs://` links that open in nexchat, and an uninstaller in Settings > Apps. If nexchat is running, it is closed and reopened.

To install a certain version:

```powershell
$env:NEXCHAT_VERSION = '0.3.1'; irm https://1ay1.github.io/nexchat/install.ps1 | iex
```

### By hand

[GitHub Releases](https://github.com/1ay1/nexchat/releases/latest) has two Windows downloads, each for x64 and, from 0.5.0 on, for Windows on Arm (`arm64` in the name):

| File | What it is |
|---|---|
| `nexchat-<version>-windows-x64-setup.exe` | The installer. Installs for you alone by default, and can install for everyone. Offers a desktop icon and the `irc://` links. |
| `nexchat-<version>-windows-x64-portable.zip` | No install. Unzip it anywhere and run `nexchat.bat`. Settings stay in the `config` folder inside it. |

The installer isn't signed yet, so Windows SmartScreen may say it is an unrecognized app.

## The terminal client

nexchat can also run inside a terminal:

```sh
nexchat --tui
```

`nexchat-tui` is the same thing, where it's installed. It uses the same networks, settings and scripts as the window. See [the terminal client](terminal.md).

| Install | Terminal client |
|---|---|
| macOS | Yes. Without the `nexchat` command: `/Applications/nexchat.app/Contents/MacOS/nexchat --tui` |
| Linux packages, built from source | Yes |
| Linux Flatpak | No |
| Windows | No, not yet |

## Other versions and a dry run

`install.sh` takes two options. When the script is piped into `sh`, put them after `sh -s --`:

```sh
curl -fsSL https://1ay1.github.io/nexchat/install.sh | sh -s -- --dry-run
curl -fsSL https://1ay1.github.io/nexchat/install.sh | sh -s -- --version 0.3.1
```

| Option | What it does |
|---|---|
| `--dry-run` | Downloads and checks the package, shows what it would do, installs nothing. |
| `--version X.Y.Z` | Installs that release instead of the latest. |

## Update

- Installed with a script: run the same line again.
- Homebrew and the AUR: update it the way you update your other packages.
- Downloaded by hand: download the new file and install it the same way. The Windows installer replaces the old version.

Your settings are not touched by an update.

## Check a download

Every release has a `SHA256SUMS.txt` with a checksum (a fingerprint of the file) for each download. Compute the checksum of your file and compare it with the line for that file.

```sh
sha256sum nexchat-*-linux-x86_64.flatpak     # Linux
shasum -a 256 nexchat-*-macos-arm64.dmg      # macOS
grep -e flatpak -e dmg SHA256SUMS.txt
```

```powershell
(Get-FileHash -Algorithm SHA256 nexchat-*-windows-x64-setup.exe).Hash.ToLower()
Select-String setup.exe SHA256SUMS.txt
```

If the two differ, don't run the file. Download it again.

## Uninstall

| Install | How to remove it |
|---|---|
| macOS | Move `nexchat.app` from Applications to the Trash. Delete `~/.local/bin/nexchat` if the script made it. |
| Homebrew | `brew uninstall --cask nexchat` |
| Linux Flatpak | `flatpak uninstall --user io.github.nexchat`, then delete `~/.local/bin/nexchat`. |
| Linux packages | `sudo apt remove nexchat`, `sudo dnf remove nexchat`, `sudo zypper remove nexchat`, `sudo pacman -R nexchat` (or `nexchat-git`), `sudo apk del nexchat` |
| Linux `.tar.gz` | Delete the folder. |
| Windows installer | Uninstall nexchat in Settings > Apps. |
| Windows portable | Delete the folder. |

Removing nexchat leaves your settings and logs where they are (except the portable build, which keeps them in its own folder). [Settings and files](settings.md) says where they are, if you want to delete them too.
