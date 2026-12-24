#!/usr/bin/env python3
"""Builds nexchat's website.

    python3 site/build.py [--out _site] [--base /nexchat/]

The site is the manual: every page under docs/ is rendered from the markdown
file GitHub also shows (docs/*.md, ROADMAP.md), so there is one text to keep
right. Around it: the home page (site/_home.html), one stylesheet, one script,
and what a site needs to be found (sitemap, structured data, llms.txt, a
search index with every heading, command, key and setting).

Needs Python 3.9 and the `markdown` package. Everything it links to is checked
before it finishes: a link to a page, file or heading that isn't there fails
the build.
"""
import argparse, datetime, hashlib, html, json, os, posixpath, re, shutil, struct, subprocess, sys, unicodedata
from pathlib import Path

import markdown

HERE = Path(__file__).resolve().parent
REPO_DIR = HERE.parent
SITE = "https://1ay1.github.io/nexchat/"
REPO = "https://github.com/1ay1/nexchat"
BRANCH = "master"
TAGLINE = "An IRC client for the desktop and the terminal."

# The manual, in reading order: (group, [(slug, source file, name in the sidebar)]).
# The slug is the page's address under docs/; "" is the manual's front page.
NAV = [
    ("start", [
        ("", "docs/README.md", "overview"),
        ("install", "docs/install.md", "install"),
        ("quick-start", "docs/quick-start.md", "quick start"),
    ]),
    ("use", [
        ("window", "docs/window.md", "the window"),
        ("terminal", "docs/terminal.md", "the terminal"),
        ("keys", "docs/keys.md", "keys and mouse"),
        ("commands", "docs/commands.md", "commands"),
        ("settings", "docs/settings.md", "settings and files"),
    ]),
    ("features", [
        ("ircv3", "docs/ircv3.md", "ircv3"),
        ("bouncer", "docs/bouncer.md", "bouncers"),
        ("security", "docs/security.md", "security"),
        ("notifications", "docs/notifications.md", "alerts"),
        ("dcc", "docs/dcc.md", "file transfers"),
        ("logging", "docs/logging.md", "logs and search"),
        ("scripts", "docs/scripts.md", "scripts and plugins"),
    ]),
    ("platforms", [
        ("linux", "docs/linux.md", "linux and bsd"),
        ("macos", "docs/macos.md", "macos"),
        ("windows", "docs/windows.md", "windows"),
    ]),
    ("help", [
        ("coming-from-hexchat", "docs/coming-from-hexchat.md", "from hexchat"),
        ("faq", "docs/faq.md", "questions"),
    ]),
    ("project", [
        ("building", "docs/building.md", "build from source"),
        ("architecture", "docs/architecture.md", "architecture"),
        ("tui-design", "docs/tui-design.md", "terminal design"),
        ("roadmap", "ROADMAP.md", "roadmap"),
    ]),
]

# The home page's questions. The page and its structured data are both made
# from this list, so they cannot differ (search engines drop FAQ data that
# isn't the visible text).
FAQ = [
    ("Is HexChat discontinued?",
     "Yes. HexChat's repository was archived in 2024, and it never left GTK2. nexchat continues it, keeping the layout, menus and keybindings."),
    ("What is a good HexChat alternative?",
     "nexchat is a drop-in HexChat replacement: the same window, menus and keybindings, your settings, plugins and scripts imported on first start, and kept up to date."),
    ("Can I keep my HexChat settings, plugins and scripts?",
     "Yes. On first start nexchat copies your HexChat configuration folder and leaves the original alone. C plugins build against the unchanged plugin API, and Python, Perl and Lua scripts keep working under their HexChat names."),
    ("Can I use nexchat over SSH or without a desktop?",
     "Yes. <code>nexchat --tui</code> runs the same client in a terminal, with the same networks, settings, logs and scripts as the desktop window."),
    ("Does nexchat support IRCv3?",
     "Yes. SASL, STS, server-time, chat history, multiline messages, replies, reactions, typing notices, read markers, account registration and message redaction, among others, wherever the network supports them."),
    ("Does nexchat work with a bouncer like soju or ZNC?",
     "Yes. It lists a soju bouncer's networks and searches its history, plays back ZNC's buffer, and can set up a soju bouncer for you so you stay online."),
    ("Which platforms does nexchat run on?",
     "Linux, the BSDs, Windows and macOS. The terminal client runs on Linux, the BSDs and macOS."),
    ("Is nexchat free?",
     "Yes. It is free and open source software under the GPL v2, like HexChat and X-Chat before it."),
]

esc = lambda s: html.escape(s, quote=True)
strip_tags = lambda s: re.sub(r"\s+", " ", html.unescape(re.sub(r"<[^>]+>", "", s))).strip()


def die(msg):
    sys.exit("build.py: " + msg)


def git_date(path):
    """The day a file last changed, for `updated` and the sitemap."""
    try:
        out = subprocess.run(["git", "log", "-1", "--format=%cs", "--", str(path)], cwd=REPO_DIR,
                             capture_output=True, text=True, check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        out = ""
    return out or datetime.date.today().isoformat()


def image_size(path):
    """(width, height) of a PNG or WebP, so the page reserves the room before the image arrives."""
    b = path.read_bytes()[:40]
    if b[:8] == b"\x89PNG\r\n\x1a\n":
        return struct.unpack(">II", b[16:24])
    if b[:4] == b"RIFF" and b[8:12] == b"WEBP":
        kind = b[12:16]
        if kind == b"VP8X":
            return 1 + int.from_bytes(b[24:27], "little"), 1 + int.from_bytes(b[27:30], "little")
        if kind == b"VP8 ":
            w, h = struct.unpack("<HH", b[26:30])
            return w & 0x3FFF, h & 0x3FFF
        if kind == b"VP8L":
            n = int.from_bytes(b[21:25], "little")
            return 1 + (n & 0x3FFF), 1 + ((n >> 14) & 0x3FFF)
    return None


def gh_slug(value, _sep="-"):
    """A heading's anchor, made the way GitHub makes it: links between the
    markdown files then work in both places."""
    v = unicodedata.normalize("NFKC", value).strip().lower()
    return re.sub(r"[^\w\- ]", "", v).replace(" ", "-")


# ── inline code: what kind of thing it names picks its colour ────────────

PROGRAMS = ("nexchat", "meson", "ninja", "git", "curl", "brew", "flatpak", "yay", "pacman", "makepkg", "irm", "sudo",
            "open", "ssh", "tmux", "cmake", "sh", "xattr", "winget", "export", "python3", "pip", "notify-send", "cd")
PATH_END = re.compile(r"\.(conf|md|py|lua|pl|pm|h|hpp|c|cpp|hct|txt|json|sh|ps1|dmg|exe|zip|flatpak|app|so|dll|dylib|log|png|desktop|yml|svg|pem|ini|xml|build)$")


def code_kind(s):
    first = s.split(" ", 1)[0]
    if re.match(r"^/[A-Za-z]+$", first) or first in PROGRAMS and (" " in s or first == "nexchat"):
        return "cmd"
    if re.match(r"^(irc|ircs|https?)://", s) or re.match(r"^[#&][A-Za-z][\w\-.]*$", s):
        return "path"
    if " " not in s and (re.match(r"^(~|\.{1,2}/|/|%[A-Z]+%|[A-Za-z]:\\)", s) or PATH_END.search(s) or s.endswith("/")
                         or ("/" in s and re.match(r"^[\w.\-]+(/[\w.\-*]+)+$", s))):
        return "path"
    if re.match(r"^-{1,2}[A-Za-z]", s) or re.match(r"^[A-Z][A-Z0-9]*(_[A-Z0-9]+)+$", s) or re.match(r"^[a-z][a-z0-9]*(_[a-z0-9]+)+$", s):
        return "flag"
    if re.match(r"^-?\d[\d.,]*%?$", s) or s in ("true", "false", "on", "off", "yes", "no") or re.match(r'^".*"$', s):
        return "val"
    return ""


# ── a markdown file becomes a page ───────────────────────────────────────

class Doc:
    def __init__(self, slug, src, label, group):
        self.slug, self.src, self.label, self.group = slug, src, label, group
        self.url = "docs/" + (slug + "/" if slug else "")
        self.md_url = "docs/" + (slug or "index") + ".md"
        path = REPO_DIR / src
        if not path.exists():
            die(f"{src} is in the manual's contents (NAV) but isn't there")
        self.text = path.read_text(encoding="utf-8")
        m = re.match(r"\s*#\s+(.+?)\s*\n", self.text)
        if not m:
            die(f"{src}: the first line should be its title, `# Title`")
        self.title = re.sub(r"[`*_]", "", m.group(1))
        self.body_md = self.text[m.end():]
        self.desc = self._lead()
        self.date = git_date(path)

    def _lead(self):
        """The first paragraph, as plain text: the page's description."""
        for block in re.split(r"\n\s*\n", self.body_md.strip()):
            b = block.strip()
            if not b or b[0] in "<#>|-*`!" or b.startswith("```"):
                continue
            b = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", b)
            b = re.sub(r"[`*]|<[^>]+>", "", b)
            b = re.sub(r"\s+", " ", b).strip()
            if len(b) > 158:   # search engines cut a description near here: end on a sentence, or a word
                cut = b[:158]
                stop = max(cut.rfind(". "), cut.rfind(": "))
                b = cut[:stop + 1] if stop > 80 else cut[:cut.rfind(" ")] + "…"
            return b
        return self.title


class Site:
    def __init__(self, out, base):
        self.out, self.base = Path(out).resolve(), base
        self.version = re.search(r"version:\s*'([^']+)'", (REPO_DIR / "meson.build").read_text()).group(1)
        self.docs = [Doc(slug, src, label, group) for group, items in NAV for slug, src, label in items]
        self.by_src = {d.src: d for d in self.docs}
        self.search = []
        self.assets = {}   # repo path of an image a page shows -> where it is on the site
        self.stamp = hashlib.sha1((HERE / "site.css").read_bytes() + (HERE / "site.js").read_bytes()).hexdigest()[:8]

    # ── links ──────────────────────────────────────────────────────────

    def rel(self, here_url, target_url):
        """`target_url` as seen from the page at `here_url` (both from the site's root)."""
        here_dir = posixpath.dirname(here_url) if not here_url.endswith("/") else here_url.rstrip("/")
        r = posixpath.relpath(target_url.rstrip("/") or ".", here_dir or ".")
        if target_url.endswith("/") or target_url == "":
            r = "./" if r == "." else r + "/"
        return r

    def root(self, here_url):
        return self.rel(here_url, "")

    def link(self, doc, attr, value):
        """A link or image in a markdown file, pointed at where its target is on the site."""
        if re.match(r"^([a-z][a-z0-9+.\-]*:|//|#)", value, re.I):
            return value
        path, _, frag = value.partition("#")
        target = posixpath.normpath(posixpath.join(posixpath.dirname(doc.src), path))
        frag = "#" + frag if frag else ""
        if target in self.by_src:
            return self.rel(doc.url, self.by_src[target].url) + frag
        real = REPO_DIR / target
        if not real.exists():
            die(f"{doc.src}: links to {value}, which isn't there")
        if attr in ("src", "srcset") or re.search(r"\.(png|webp|jpg|svg|gif)$", target):
            webp = HERE / "img" / (Path(target).stem + ".webp")   # the site keeps a smaller copy of the README's screenshots
            if webp.exists():
                return self.rel(doc.url, "img/" + webp.name)
            self.assets[target] = "docs/img/" + Path(target).name
            return self.rel(doc.url, self.assets[target])
        return f"{REPO}/{'tree' if real.is_dir() else 'blob'}/{BRANCH}/{target}{frag}"

    # ── markdown ───────────────────────────────────────────────────────

    def render(self, doc):
        md = markdown.Markdown(extensions=["tables", "fenced_code", "toc", "sane_lists"],
                               extension_configs={"toc": {"slugify": gh_slug, "separator": "-"}})
        h = md.convert(doc.body_md)
        doc.toc = [(t["level"], t["id"], html.unescape(t["name"])) for t in self._flat(md.toc_tokens) if t["level"] in (2, 3)]

        # links and images go where their targets are
        h = re.sub(r'\b(href|src|srcset)="([^"]+)"', lambda m: f'{m.group(1)}="{esc(self.link(doc, m.group(1), html.unescape(m.group(2))))}"', h)

        def img(m):
            tag = m.group(0)
            src = re.search(r'src="([^"]+)"', tag)
            if src and "width=" not in tag and not re.match(r"^[a-z]+:", src.group(1)):
                local = self._local(doc, src.group(1))
                size = image_size(local) if local and local.exists() else None
                if size:
                    tag = tag.replace("<img ", f'<img width="{size[0]}" height="{size[1]}" ', 1)
            return tag.replace("<img ", '<img loading="lazy" decoding="async" ', 1)
        h = re.sub(r"<img [^>]*>", img, h)

        # > [!NOTE] and its kin: the label hangs beside a rule
        def callouts(h):
            pat = re.compile(r"<blockquote>\s*<p>\[!(NOTE|TIP|WARNING|IMPORTANT|CAUTION)\]\s*(?:<br\s*/?>\s*)?")
            while (m := pat.search(h)):
                kind = {"IMPORTANT": "note", "CAUTION": "warning"}.get(m.group(1), m.group(1).lower())
                end = h.find("</blockquote>", m.end())
                label = {"note": "note", "tip": "tip", "warning": "warning"}[kind]
                h = (h[:m.start()] + f'<aside class="callout {kind}"><span class="label">{label}</span><p>'
                     + h[m.end():end] + "</aside>" + h[end + len("</blockquote>"):])
            return h
        h = callouts(h).replace("<p></p>", "")

        # inline code, by what it names
        def inline(m):
            kind = code_kind(html.unescape(m.group(1)))
            return f'<code class="k-{kind}">{m.group(1)}</code>' if kind else m.group(0)
        h = re.sub(r"(?<!<pre>)<code>([^<]*)</code>", inline, h)

        # code blocks: a language label; in a shell block each command gets a prompt and comments go quiet
        def block(m):
            lang, body = (m.group(1) or "").lower(), m.group(2)
            lines = body.rstrip("\n").split("\n")
            if lang in ("sh", "bash", "shell", "console", "powershell", "ps1"):
                out, cont = [], False
                for l in lines:
                    if re.match(r"^\s*#", l):
                        l = f'<span class="c">{l}</span>'
                    elif l.strip() and not cont and not l.startswith((" ", "\t")):
                        l = '<span class="p">$ </span>' + re.sub(r"(\s{2,}#\s.*)$", r'<span class="c">\1</span>', l)
                    cont = l.rstrip().endswith(("\\", "`"))
                    out.append(l)
                lines = out
            elif lang == "irc":
                lines = [re.sub(r"^(/[A-Za-z]+)", r'<span class="s">\1</span>', l) for l in lines]
            label = f'<span class="lang">{esc(lang)}</span>' if lang else '<span class="lang"></span>'
            return f'<div class="code">{label}<pre><code>' + "\n".join(lines) + "\n</code></pre></div>"
        h = re.sub(r'<pre><code(?: class="language-([^"]+)")?>(.*?)</code></pre>', block, h, flags=re.S)

        h = h.replace("<table>", '<div class="tbl"><table>').replace("</table>", "</table></div>")
        # a heading is a link to itself
        h = re.sub(r'<(h[234]) id="([^"]+)">((?:(?!<a[ >]).)*?)</\1>', r'<\1 id="\2"><a class="anchor" href="#\2">\3</a></\1>', h, flags=re.S)
        return h

    def _flat(self, tokens):
        for t in tokens:
            yield t
            yield from self._flat(t["children"])

    def _local(self, doc, url):
        """The file on disk behind a page-relative address of something this build puts on the site."""
        target = posixpath.normpath(posixpath.join(doc.url, url))
        for repo_path, site_path in self.assets.items():
            if site_path == target:
                return REPO_DIR / repo_path
        return HERE / target

    def index(self, doc, body):
        """What search finds on a page: the page, its headings, and the first cell of every
        row in a reference table (a command, a key, a setting)."""
        self.search.append({"k": "page", "t": doc.title, "d": doc.desc, "u": doc.url})
        kind = {"commands": "command", "keys": "key", "settings": "setting"}.get(doc.slug, "ref")
        here = ""
        for m in re.finditer(r'<h[23] id="([^"]+)">(.*?)</h[23]>|<tr>\s*<td[^>]*>(.*?)</td>(.*?)</tr>', body, re.S):
            if m.group(1):
                here = m.group(1)
                self.search.append({"k": "section", "t": strip_tags(m.group(2)), "p": doc.title, "u": f"{doc.url}#{here}"})
            elif "<code" in m.group(3) or "<kbd" in m.group(3):
                cells = re.findall(r"<td[^>]*>(.*?)</td>", m.group(4), re.S)
                d = strip_tags(cells[-1]) if cells else ""
                self.search.append({"k": kind, "t": strip_tags(m.group(3)), "p": doc.title,
                                    "d": d if len(d) <= 110 else d[:107] + "…", "u": f"{doc.url}#{here}" if here else doc.url})

    # ── the page around the text ───────────────────────────────────────

    def side(self, here_url, current=None, menu_only=False):
        rel = lambda u: esc(self.rel(here_url, u))
        out = [f'<nav class="side{" menu-only" if menu_only else ""}" aria-label="Manual">']
        for group, _ in NAV:
            out.append(f'<p class="dir">{group}</p><ul>')
            for d in (d for d in self.docs if d.group == group):
                cur = ' aria-current="page"' if d is current else ""
                out.append(f'<li><a href="{rel(d.url)}"{cur}>{esc(d.label)}</a></li>')
            out.append("</ul>")
        out.append(f'<div class="site-links"><p class="dir">nexchat</p><ul><li><a href="{rel("")}">home</a></li>'
                   f'<li><a href="{REPO}">github</a></li><li><a href="{REPO}/releases/latest">releases</a></li></ul></div></nav>')
        return "".join(out)

    def shell(self, here_url, title, desc, body, *, section="", head="", ld=None, file="", robots="index, follow, max-image-preview:large, max-snippet:-1", root=None):
        root = self.root(here_url) if root is None else root
        r = lambda u: esc(root + u)
        cur = ' aria-current="page"'
        canonical = SITE + here_url
        links = [("docs", "docs/", "docs"), ("install", "docs/install/", "install"), ("terminal", "docs/terminal/", "terminal"),
                 ("bouncers", "docs/bouncer/", "bouncer"), ("from hexchat", "docs/coming-from-hexchat/", "coming-from-hexchat"), ("questions", "docs/faq/", "faq")]
        nav = "".join(f'<a href="{r(u)}"{cur if key == section else ""}>{name}</a>' for name, u, key in links)
        ld_tag = f'<script type="application/ld+json">{json.dumps(ld, ensure_ascii=False, separators=(",", ":"))}</script>\n' if ld else ""
        og_title = title if "nexchat" in title.lower() else f"{title} · nexchat"
        return f"""<!doctype html>
<html lang="en" dir="ltr" data-root="{esc(root)}">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{esc(title)}</title>
<meta name="description" content="{esc(desc)}">
<meta name="robots" content="{robots}">
<link rel="canonical" href="{esc(canonical)}">
<meta name="color-scheme" content="dark light">
<meta name="theme-color" content="#100f0f" media="(prefers-color-scheme: dark)">
<meta name="theme-color" content="#fffcf0" media="(prefers-color-scheme: light)">
<script>try{{var t=localStorage.getItem("nx-theme");if(t)document.documentElement.dataset.theme=t}}catch(e){{}}</script>
<link rel="stylesheet" href="{r("site.css")}?v={self.stamp}">
<link rel="icon" href="{r("icon.svg")}" type="image/svg+xml">
<link rel="icon" href="{r("img/icon-32.png")}" type="image/png" sizes="32x32">
<link rel="apple-touch-icon" href="{r("img/icon-180.png")}">
<link rel="manifest" href="{r("site.webmanifest")}">
<link rel="sitemap" type="application/xml" href="{r("sitemap.xml")}">
<link rel="alternate" type="text/plain" href="{r("llms.txt")}" title="The manual, as plain text">
{head}<meta property="og:type" content="website">
<meta property="og:site_name" content="nexchat">
<meta property="og:title" content="{esc(og_title)}">
<meta property="og:description" content="{esc(desc)}">
<meta property="og:url" content="{esc(canonical)}">
<meta property="og:image" content="{SITE}img/og.png">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="630">
<meta property="og:image:alt" content="The nexchat window: channel tree, a conversation with coloured nicks, and the user list">
<meta name="twitter:card" content="summary_large_image">
{ld_tag}<script defer src="{r("site.js")}?v={self.stamp}"></script>
</head>
<body>
<a class="skip" href="#main">Skip to content</a>
<header class="nav">
  <a class="brand" href="{r("")}" aria-label="nexchat home"><span class="mark" aria-hidden="true">▌</span>nexchat<span class="ver">v{esc(self.version)}</span></a>
  <nav class="nav-links" aria-label="Site">{nav}</nav>
  <span class="nav-spacer"></span>
  <div class="nav-cta">
    <button type="button" data-search-btn aria-label="Search the manual">search<kbd>/</kbd></button>
    <a class="wide" href="{REPO}">github</a>
    <button class="wide" type="button" data-theme-btn aria-label="Colours: the system's, dark or light">auto<kbd>t</kbd></button>
  </div>
  <button class="nav-toggle" type="button" aria-expanded="false">menu</button>
</header>
{body}
<footer class="foot">
  <nav aria-label="Project">
    <a href="{r("docs/")}">manual</a>
    <a href="{REPO}">source</a>
    <a href="{REPO}/releases">releases</a>
    <a href="{REPO}/issues">issues</a>
    <a href="{r("docs/roadmap/")}">roadmap</a>
    <a href="{r("llms.txt")}">llms.txt</a>
  </nav>
  <p>GPL v2 · X-Chat &copy; 1998&ndash;2010 Peter &#381;elezn&yacute; · HexChat &copy; 2009&ndash;2014 Berke Viktor · nexchat v{esc(self.version)}</p>
</footer>
<div class="cmdk" role="dialog" aria-modal="true" aria-label="Search">
  <div class="cmdk-box" tabindex="-1">
    <div class="cmdk-body">
      <label class="cmdk-in"><span aria-hidden="true">/</span><input type="text" placeholder="a page, a command, a key, a setting" autocomplete="off" spellcheck="false" aria-label="Search the manual"></label>
      <ol role="listbox"></ol>
      <p class="hint"><span>&uarr;&darr; move</span><span>enter open</span><span>esc close</span></p>
    </div>
    <div class="keys-help" hidden>
      <dl><dt>/</dt><dd>search pages, commands, keys and settings</dd><dt>j k</dt><dd>down, up</dd><dt>d u</dt><dd>half a page down, up</dd>
      <dt>g g &nbsp;G</dt><dd>top, bottom</dd><dt>[ ]</dt><dd>the page before, the page after</dd><dt>g h &nbsp;g d</dt><dd>home, the manual</dd>
      <dt>t</dt><dd>colours: auto, dark, light</dd><dt>esc</dt><dd>close this</dd></dl>
    </div>
  </div>
</div>
<div class="modeline" aria-hidden="true"><span class="file">{esc(file)}</span><span class="sec"></span><span><kbd>?</kbd> keys</span><span class="pos"></span></div>
</body>
</html>
"""

    def doc_page(self, doc, body):
        i = self.docs.index(doc)
        prev, nxt = (self.docs[i - 1] if i else None), (self.docs[i + 1] if i + 1 < len(self.docs) else None)
        rel = lambda u: esc(self.rel(doc.url, u))
        crumbs = f'<a href="{rel("")}">nexchat</a><span class="sep">/</span>'
        crumbs += '<span>docs</span>' if not doc.slug else f'<a href="{rel("docs/")}">docs</a><span class="sep">/</span><span>{esc(doc.label)}</span>'
        toc = ""
        if len(doc.toc) > 1:
            sub = ' class="sub"'
            toc = ('<nav class="toc" aria-label="On this page"><p class="t">on this page</p><ul>'
                   + "".join(f'<li><a{sub if lvl == 3 else ""} href="#{esc(id_)}">{esc(name)}</a></li>' for lvl, id_, name in doc.toc)
                   + "</ul></nav>")
        pager = ""
        if prev or nxt:
            row = lambda name, d, r: f'<dt>{name}</dt><dd><a rel="{r}" href="{rel(d.url)}">{esc(d.title)}</a></dd>' if d else ""
            pager = f'<dl class="pager">{row("prev", prev, "prev")}{row("next", nxt, "next")}</dl>'
        main = f"""<div class="docs">
{self.side(doc.url, doc)}
<main id="main" class="doc">
  <div class="crumbs">{crumbs}</div>
  <h1>{esc(doc.title)}</h1>
  <p class="meta"><span>nexchat v{esc(self.version)}</span><span>updated <time datetime="{doc.date}">{doc.date}</time></span><a href="{REPO}/edit/{BRANCH}/{doc.src}">edit on github</a><a href="{rel(doc.md_url)}">as markdown</a></p>
  <div class="prose">
{body}
  </div>
  {pager}
</main>
{toc}
</div>"""
        crumb_ld = [{"@type": "ListItem", "position": 1, "name": "nexchat", "item": SITE},
                    {"@type": "ListItem", "position": 2, "name": "Manual", "item": SITE + "docs/"}]
        if doc.slug:
            crumb_ld.append({"@type": "ListItem", "position": 3, "name": doc.title, "item": SITE + doc.url})
        ld = {"@context": "https://schema.org", "@graph": [
            {"@type": "BreadcrumbList", "itemListElement": crumb_ld},
            {"@type": "TechArticle", "headline": doc.title, "description": doc.desc, "dateModified": doc.date, "inLanguage": "en",
             "url": SITE + doc.url, "isPartOf": {"@id": SITE + "#site"}, "about": {"@id": SITE + "#app"}},
        ]}
        head = ""
        if prev: head += f'<link rel="prev" href="{rel(prev.url)}">\n'
        if nxt: head += f'<link rel="next" href="{rel(nxt.url)}">\n'
        head += f'<link rel="alternate" type="text/markdown" href="{rel(doc.md_url)}">\n'
        title = "nexchat manual" if not doc.slug else f"{doc.title} · nexchat manual"
        section = {"": "docs"}.get(doc.slug, doc.slug if doc.slug in ("install", "terminal", "bouncer", "coming-from-hexchat", "faq") else "docs")
        return self.shell(doc.url, title, doc.desc, main, section=section, head=head, ld=ld, file=doc.src)

    def home(self):
        tpl = (HERE / "_home.html").read_text(encoding="utf-8")
        pages = []
        for group, _ in NAV:
            pages.append(f'<p class="group">{group}</p><dl class="facts pages">')
            for d in (d for d in self.docs if d.group == group):
                pages.append(f'<dt><a href="{esc(d.url)}">{esc(d.label)}</a></dt><dd>{esc(d.desc)}</dd>')
            pages.append("</dl>")
        faq = "".join(f"<dt>{q}</dt>\n<dd>{a}</dd>\n" for q, a in FAQ)
        body = (tpl.replace("{{manual}}", "\n".join(pages)).replace("{{faq}}", faq)
                   .replace("{{version}}", esc(self.version)).replace("{{repo}}", REPO).replace("{{site}}", SITE))
        body = self.side("", menu_only=True) + body
        desc = "Free, open source IRC client for Linux, BSD, Windows, macOS and the terminal. HexChat, continued: IRCv3, bouncers, scripts, and your HexChat setup carries over."
        hero = "(max-width: 900px) 100vw, 880px"
        head = "".join(f'<link rel="preload" as="image" type="image/webp" media="(prefers-color-scheme: {t})" href="img/nexchat-{t}-1180.webp" '
                       f'imagesrcset="img/nexchat-{t}-1180.webp 1180w, img/nexchat-{t}.webp 2360w" imagesizes="{hero}">\n' for t in ("dark", "light"))
        head += '<meta name="keywords" content="IRC client, HexChat, HexChat alternative, HexChat replacement, XChat, IRCv3, terminal IRC client, TUI, Linux, Wayland, Windows, macOS, BSD, Libera.Chat, OFTC, soju, ZNC, bouncer">\n'
        ld = {"@context": "https://schema.org", "@graph": [
            {"@type": "SoftwareApplication", "@id": SITE + "#app", "name": "nexchat",
             "alternateName": ["HexChat, continued", "nexchat IRC client", "NexChat"],
             "description": "A free, open source IRC client for Linux, BSD, Windows and macOS, on the desktop and in the terminal. It continues HexChat, keeping its layout, menus and keybindings; HexChat configs, plugins and scripts carry over.",
             "applicationCategory": "CommunicationApplication", "applicationSubCategory": "IRC client",
             "operatingSystem": ["Linux", "BSD", "Windows", "macOS"], "softwareVersion": self.version,
             "downloadUrl": REPO + "/releases/latest", "installUrl": SITE + "docs/install/", "softwareHelp": SITE + "docs/",
             "url": SITE, "image": SITE + "img/og.png",
             "screenshot": [SITE + "img/nexchat-light.webp", SITE + "img/nexchat-dark.webp", SITE + "img/tui-dark.webp"],
             "license": "https://www.gnu.org/licenses/old-licenses/gpl-2.0.html", "isAccessibleForFree": True,
             "offers": {"@type": "Offer", "price": "0", "priceCurrency": "USD"},
             "author": {"@id": SITE + "#org"}, "publisher": {"@id": SITE + "#org"},
             "codeRepository": REPO, "programmingLanguage": ["C", "C++"],
             "keywords": "IRC, IRC client, HexChat, XChat, IRCv3, terminal, TUI, bouncer, soju, ZNC",
             "isBasedOn": {"@type": "SoftwareApplication", "name": "HexChat", "url": "https://hexchat.github.io/"},
             "featureList": [
                 "Channel tree or tabs, user list with mode icons",
                 "The same window on every platform, with no toolkit to install, sharp at any scale",
                 "A full terminal client: nexchat --tui, keys and mouse",
                 "Follows the system light/dark mode; 600+ colour schemes",
                 "IRCv3: SASL, STS, chat history, multiline, replies, reactions, typing, read markers, message redaction, account registration",
                 "Bouncers: soju networks, history and search; ZNC playback",
                 "Linux: Wayland, desktop notifications, the portal's file chooser, middle-click paste",
                 "Native macOS menu bar and app bundle",
                 "Python, Perl and Lua scripting",
                 "FiSH encryption, DCC file transfers, logging",
                 "Imports HexChat configuration, plugins and scripts"]},
            {"@type": "Organization", "@id": SITE + "#org", "name": "nexchat contributors", "url": SITE,
             "logo": SITE + "img/icon-512.png", "sameAs": [REPO]},
            {"@type": "WebSite", "@id": SITE + "#site", "name": "nexchat", "alternateName": "nexchat IRC client", "url": SITE,
             "inLanguage": "en", "publisher": {"@id": SITE + "#org"}},
            {"@type": "FAQPage", "@id": SITE + "#faq", "mainEntity": [
                {"@type": "Question", "name": q, "acceptedAnswer": {"@type": "Answer", "text": strip_tags(a)}} for q, a in FAQ]},
        ]}
        self.search.insert(0, {"k": "page", "t": "nexchat", "d": TAGLINE, "u": ""})
        return self.shell("", "nexchat — free IRC client for Linux, Windows & macOS | HexChat, continued", desc, body, head=head, ld=ld, file="nexchat(1)")

    def lost(self):
        body = f"""<main id="main" class="lost">
<pre><span class="dim">$</span> cd <span id="lost-path">this page</span>
<span class="err">cd: no such file or directory</span></pre>
<p id="lost-hint"></p>
<p><a href="{esc(self.base)}">home</a> · <a href="{esc(self.base)}docs/">the manual</a> · or press <kbd>/</kbd> to search</p>
</main>"""
        return self.shell("404.html", "Page not found · nexchat", "There is no such page.", body, robots="noindex", root=self.base, file="404")

    # ── everything, written out ────────────────────────────────────────

    def build(self):
        out = self.out
        if out.exists():
            shutil.rmtree(out)
        shutil.copytree(HERE, out, ignore=lambda d, names: [n for n in names if n.startswith(("_", ".")) or n == "build.py"])
        (out / ".nojekyll").touch()

        bodies = {d: self.render(d) for d in self.docs}
        (out / "index.html").write_text(self.home(), encoding="utf-8")
        for d, body in bodies.items():
            self.index(d, body)
            page = out / d.url / "index.html"
            page.parent.mkdir(parents=True, exist_ok=True)
            page.write_text(self.doc_page(d, body), encoding="utf-8")
            (out / d.md_url).write_text(d.text, encoding="utf-8")
        for repo_path, site_path in self.assets.items():
            (out / site_path).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(REPO_DIR / repo_path, out / site_path)
        (out / "404.html").write_text(self.lost(), encoding="utf-8")
        (out / "search.json").write_text(json.dumps(self.search, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")

        home_date = max(git_date(HERE), *(d.date for d in self.docs))
        urls = [("", home_date, "1.0")] + [(d.url, d.date, "0.8" if d.group in ("start", "use", "features") else "0.6") for d in self.docs]
        (out / "sitemap.xml").write_text(
            '<?xml version="1.0" encoding="UTF-8"?>\n<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'
            + "".join(f"  <url><loc>{SITE}{u}</loc><lastmod>{date}</lastmod><priority>{p}</priority></url>\n" for u, date, p in urls)
            + "</urlset>\n", encoding="utf-8")

        llms = [f"# nexchat\n\n> {TAGLINE} HexChat, continued: the same window, menus and keys, with IRCv3 and bouncers. Version {self.version}.\n",
                f"Source: {REPO}\n\nEvery page of the manual is also served as markdown at the address below.\n"]
        for group, _ in NAV:
            llms.append(f"\n## {group}\n")
            llms += [f"- [{d.title}]({SITE}{d.md_url}): {d.desc}" for d in self.docs if d.group == group]
        (out / "llms.txt").write_text("\n".join(llms) + "\n", encoding="utf-8")

        self.check()
        size = sum(f.stat().st_size for f in out.rglob("*") if f.is_file())
        print(f"{out}: {len(self.docs) + 2} pages, {len(self.search)} things to search for, {size // 1024} KB")

    def check(self):
        """Every local link lands on a file that exists and, if it names one, a heading that does."""
        ids, bad = {}, []
        pages = sorted(self.out.rglob("*.html"))
        for page in pages:
            ids[page] = set(re.findall(r'\bid="([^"]+)"', page.read_text(encoding="utf-8")))
        for page in pages:
            text = page.read_text(encoding="utf-8")
            for attr, value in re.findall(r'\b(href|src|srcset|imagesrcset)="([^"]*)"', text):
                for url in ([u.split()[0] for u in value.split(",") if u.strip()] if "srcset" in attr else [value]):
                    url = html.unescape(url)
                    if re.match(r"^([a-z][a-z0-9+.\-]*:|//)", url, re.I):
                        continue
                    if url.startswith(self.base):          # the 404 page's links are from the site's root
                        url = posixpath.relpath(url[len(self.base):] or ".", ".")
                        base_dir = self.out
                    else:
                        base_dir = page.parent
                    path, _, frag = url.partition("#")
                    target = (base_dir / path.split("?")[0]).resolve() if path else page
                    if target.is_dir():
                        target = target / "index.html"
                    if not target.exists():
                        bad.append(f"{page.relative_to(self.out)}: {url} isn't there")
                    elif frag and target.suffix == ".html" and frag not in ids.get(target, ()):
                        bad.append(f"{page.relative_to(self.out)}: {url} names a heading that isn't there")
        if bad:
            die("broken links:\n  " + "\n  ".join(sorted(set(bad))))


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", default=str(REPO_DIR / "_site"), help="where the site is written (it is emptied first)")
    ap.add_argument("--base", default="/nexchat/", help="the site's path on its host, for the 404 page's links")
    a = ap.parse_args()
    Site(a.out, a.base).build()
