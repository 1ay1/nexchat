#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build a self-contained nexchat.app from a meson build directory.

    osx/make-app.py BUILDDIR [--out DIR] [--sign IDENTITY]

Copies the nexchat binary and the bundled plugins into nexchat.app, then
every non-system library they load (recursively) into Contents/Frameworks,
rewriting the install names to @rpath / @loader_path so the bundle runs on
a Mac without Homebrew. The program finds its plugins with library_dir()
in src/plugin/host.cpp, and OpenSSL's things with src/next/bundle-mac.cpp.
Signed ad hoc unless --sign is given
(Apple Silicon refuses unsigned code).
"""
import argparse
import json
import os
import plistlib
import shlex
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

ap = argparse.ArgumentParser()
ap.add_argument("builddir")
ap.add_argument("--out", default=None, help="where nexchat.app goes (default: BUILDDIR)")
ap.add_argument("--sign", default="-", help="codesign identity (default: ad hoc)")
a = ap.parse_args()

build = os.path.abspath(a.builddir)
out = os.path.abspath(a.out or build)
app = os.path.join(out, "nexchat.app")
contents = os.path.join(app, "Contents")
macos = os.path.join(contents, "MacOS")
fw = os.path.join(contents, "Frameworks")
res = os.path.join(contents, "Resources")


def run(*cmd, check=True):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if check and r.returncode:
        sys.exit(f"{' '.join(cmd)}: {r.stderr.strip()}")
    return r.stdout


def introspect(what):
    """what Meson knows of the build (ninja says which Meson, it needn't be in PATH)"""
    meson = shlex.split(os.environ.get("MESONINTROSPECT", "meson introspect"))
    return json.loads(run(*meson, what, build))


def deps(path):
    """non-system libraries path links to, as (as-written, real file) pairs;
    @rpath/@loader_path ones resolved the way dyld would from path's
    original location (not its own install name, which otool -L prints
    first for a library)"""
    own = run("otool", "-D", path).splitlines()[1:]
    own = own[0].strip() if own else None
    here = os.path.dirname(os.path.realpath(path))
    lines = run("otool", "-L", path).splitlines()[1:]
    out = []
    for line in lines:
        dep = line.strip().split(" (")[0]
        if dep == own or dep.startswith(("/usr/lib/", "/System/")):
            continue
        real = None
        if dep.startswith("@rpath/"):
            for r in rpaths(path):
                r = r.replace("@loader_path", here).replace("@executable_path", here)
                cand = os.path.join(r, dep[len("@rpath/"):])
                if os.path.exists(cand):
                    real = cand
                    break
            if real is None:
                # already in the bundle (a copy we made) or a sibling
                cand = os.path.join(here, dep[len("@rpath/"):])
                real = cand if os.path.exists(cand) else None
        elif dep.startswith(("@loader_path/", "@executable_path/")):
            real = os.path.normpath(os.path.join(here, dep.split("/", 1)[1]))
        else:
            real = dep
        if real is None:
            continue
        out.append((dep, real))
    return out


def rpaths(path):
    out, lines = [], run("otool", "-l", path).splitlines()
    for i, line in enumerate(lines):
        if "cmd LC_RPATH" in line:
            out.append(lines[i + 2].strip().split(" ")[1])
    return out


def minos(path):
    """the oldest macOS it runs on, as it was built"""
    words = run("otool", "-l", path).split()
    return words[words.index("minos") + 1]


def fix(path, to_fw):
    """point path's library references into Frameworks; to_fw is the
    relative path from path's directory to Contents/Frameworks"""
    os.chmod(path, 0o755)
    run("strip", "-S", "-x", path)     # all but the names others look up
    for r in rpaths(path):
        run("install_name_tool", "-delete_rpath", r, path, check=False)
    run("install_name_tool", "-add_rpath", "@loader_path/" + to_fw, path)
    for dep, _ in deps(path):
        if not dep.startswith("@rpath/"):
            run("install_name_tool", "-change", dep, "@rpath/" + os.path.basename(dep), path)
    if path.startswith(fw):
        run("install_name_tool", "-id", "@rpath/" + os.path.basename(path), path)
    elif path.endswith((".dylib", ".so")):
        # a loadable module: its own name, not the build machine's path
        run("install_name_tool", "-id", os.path.basename(path), path)


copied = set()


def bundle_license(lib):
    """the license text of a library's package: Homebrew keeps it at the top
    of the package, <name>/<version>/LICENSE*"""
    top = os.path.dirname(os.path.dirname(lib))
    texts = [f for f in os.listdir(top) if f.upper().startswith(("LICENSE", "COPYING"))]
    if not texts:
        print(f"warning: no license text beside {lib}", file=sys.stderr)
        return
    dst = os.path.join(res, "licenses", os.path.basename(os.path.dirname(top)))
    os.makedirs(dst, exist_ok=True)
    for f in texts:
        shutil.copy2(os.path.join(top, f), dst)


def bundle_libs(path, src=None):
    """copy every library path needs (recursively) into Frameworks; src is
    where path came from, to resolve its @rpath entries against"""
    for dep, real in deps(src or path):
        name = os.path.basename(dep)
        if name in copied:
            continue
        real = os.path.realpath(real)
        if not os.path.exists(real):
            sys.exit(f"{path} needs {dep}, which doesn't exist")
        copied.add(name)
        dst = os.path.join(fw, name)
        shutil.copy2(real, dst)
        bundle_license(real)
        bundle_libs(dst, real)
        fix(dst, ".")


shutil.rmtree(app, ignore_errors=True)
for d in (macos, fw, res):
    os.makedirs(d)

# the program, and what it links
exe = os.path.join(macos, "nexchat")
exe_src = next(t["filename"][0] for t in introspect("--targets") if t["name"] == "nexchat" and t["type"] == "executable")
shutil.copy2(exe_src, exe)
bundle_libs(exe, exe_src)
fix(exe, "../Frameworks")

# plugins (fishlim, sysinfo, checksum, ...): Resources/lib/nexchat/plugins
plugdir = os.path.join(res, "lib", "nexchat", "plugins")
os.makedirs(plugdir)
for top, _, files in os.walk(os.path.join(build, "plugins")):
    if ".p" in top.split(os.sep)[-1] or "tests" in top:
        continue
    for f in files:
        if f.endswith(".dylib"):
            dst = os.path.join(plugdir, f)
            shutil.copy2(os.path.join(top, f), dst)
            bundle_libs(dst, os.path.join(top, f))
            fix(dst, "../../../../Frameworks")

# OpenSSL's provider modules: FiSH needs "legacy" for Blowfish, loaded
# from OPENSSL_MODULES (src/next/bundle-mac.cpp points it here)
ossl = [d for d in copied if d.startswith("libcrypto")]
if ossl:
    crypto = os.path.realpath(os.path.join(fw, ossl[0]))
    src_mods = None
    for line in run("otool", "-L", exe_src).splitlines()[1:]:
        dep = line.strip().split(" (")[0]
        if os.path.basename(dep).startswith("libcrypto"):
            src_mods = os.path.join(os.path.dirname(os.path.realpath(dep)), "ossl-modules")
    if src_mods and os.path.isdir(src_mods):
        mdst = os.path.join(res, "lib", "ossl-modules")
        os.makedirs(mdst)
        for f in os.listdir(src_mods):
            if f.endswith(".dylib"):
                shutil.copy2(os.path.join(src_mods, f), os.path.join(mdst, f))
                bundle_libs(os.path.join(mdst, f), os.path.join(src_mods, f))
                fix(os.path.join(mdst, f), "../../../Frameworks")

# whose code is in here
for name in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
    shutil.copy2(os.path.join(os.path.dirname(HERE), name), res)
# (and of what's linked in: osx/openssl.sh)
if os.environ.get("NX_LICENSES"):
    shutil.copytree(os.environ["NX_LICENSES"], os.path.join(res, "licenses"), dirs_exist_ok=True)

# icons
shutil.copy2(os.path.join(HERE, "nexchat.icns"), os.path.join(res, "nexchat.icns"))

version = introspect("--projectinfo")["version"]
with open(os.path.join(contents, "Info.plist"), "wb") as f:
    plistlib.dump({
        "CFBundleDevelopmentRegion": "en",
        "CFBundleExecutable": "nexchat",
        "CFBundleIconFile": "nexchat",
        "CFBundleIdentifier": "io.github.nexchat",
        "CFBundleInfoDictionaryVersion": "6.0",
        "CFBundleName": "nexchat",
        "CFBundleDisplayName": "nexchat",
        "CFBundlePackageType": "APPL",
        "CFBundleShortVersionString": version,
        "CFBundleVersion": version,
        "LSMinimumSystemVersion": minos(exe),
        "LSApplicationCategoryType": "public.app-category.social-networking",
        "NSHighResolutionCapable": True,
        "NSSupportsAutomaticGraphicsSwitching": True,
        "CFBundleURLTypes": [{
            "CFBundleURLName": "IRC URL",
            "CFBundleURLSchemes": ["irc", "ircs"],
        }],
    }, f)

# Apple Silicon only runs signed code; install_name_tool broke the
# original signatures, so sign everything again (inside out)
for top, _, files in os.walk(contents):
    for f in files:
        p = os.path.join(top, f)
        if f.endswith((".dylib", ".so")):
            run("codesign", "--force", "--sign", a.sign, p)
run("codesign", "--force", "--sign", a.sign, exe)
run("codesign", "--force", "--sign", a.sign, app)

size = run("du", "-sh", app).split()[0]
print(f"{app}: {len(copied)} libraries, {size}")
