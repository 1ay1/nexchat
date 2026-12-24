// nexchat's site. Every page reads the same without this file: it adds the
// theme switch, copy buttons, the install picker, search, pager-style keys
// and the mode line. No dependencies, nothing fetched until search is opened.
(() => {
  const doc = document, html = doc.documentElement, root = html.dataset.root || "";
  const $ = (s, el = doc) => el.querySelector(s), $$ = (s, el = doc) => [...el.querySelectorAll(s)];
  const store = { get: k => { try { return localStorage.getItem(k); } catch { return null; } },
                  set: (k, v) => { try { v == null ? localStorage.removeItem(k) : localStorage.setItem(k, v); } catch {} } };

  // ── theme: the system's, or the one picked (the head's inline script set it before the first paint)
  const themes = ["auto", "dark", "light"];
  const theme = () => html.dataset.theme || "auto";
  function paintTheme() {
    const t = theme();
    for (const b of $$("[data-theme-btn]")) b.firstChild.textContent = t;
    // screenshots come in both: a <picture> follows the system by itself, a picked theme overrides its media query
    for (const s of $$("picture[data-themed] source")) {
      s.dataset.media ??= s.media;
      const dark = /dark/.test(s.dataset.media);
      s.media = t === "auto" ? s.dataset.media : (t === "dark") === dark ? "all" : "not all";
    }
  }
  function nextTheme() {
    const t = themes[(themes.indexOf(theme()) + 1) % themes.length];
    if (t === "auto") delete html.dataset.theme; else html.dataset.theme = t;
    store.set("nx-theme", t === "auto" ? null : t);
    paintTheme(); say("theme: " + t);
  }
  for (const b of $$("[data-theme-btn]")) b.addEventListener("click", nextTheme);
  paintTheme();

  // ── copy buttons: beside a command, in the corner of a block
  function copyButton(text) {
    const b = doc.createElement("button");
    b.type = "button"; b.className = "copy"; b.textContent = "copy";
    b.addEventListener("click", () => navigator.clipboard.writeText(text()).then(() => {
      b.textContent = "copied"; setTimeout(() => { b.textContent = "copy"; }, 1400);
    }));
    return b;
  }
  if (navigator.clipboard) {
    for (const el of $$(".cmdline")) el.append(copyButton(() => $("code", el).textContent.trim()));
    for (const el of $$(".code")) {
      // a shell block is copied as what you'd type: no prompts, no comment lines
      const text = () => $$(".p", el).length
        ? $("code", el).innerText.split("\n").map(l => l.replace(/^\$ /, "")).filter(l => !/^\s*#/.test(l)).join("\n").trim()
        : $("code", el).innerText.replace(/\n$/, "");
      ($(".lang", el) || el).append(copyButton(text));
    }
  }

  // ── the install picker: the line for this system first
  for (const pick of $$(".pick")) {
    const tabs = $$('[role="tab"]', pick);
    const show = id => { for (const t of tabs) { const on = t.dataset.os === id; t.setAttribute("aria-selected", on); t.tabIndex = on ? 0 : -1; $("#" + t.getAttribute("aria-controls")).hidden = !on; } };
    tabs.forEach((t, i) => {
      t.addEventListener("click", () => show(t.dataset.os));
      t.addEventListener("keydown", e => {
        const d = e.key === "ArrowRight" ? 1 : e.key === "ArrowLeft" ? -1 : 0;
        if (d) { const n = tabs[(i + d + tabs.length) % tabs.length]; show(n.dataset.os); n.focus(); }
      });
    });
    const ua = navigator.userAgent;
    const os = /Windows/.test(ua) ? "windows" : /Mac|iPhone|iPad/.test(ua) ? "macos" : /Linux|X11|BSD/.test(ua) ? "linux" : null;
    if (os && tabs.some(t => t.dataset.os === os)) show(os);
  }

  // ── the menu, on narrow screens
  const toggle = $(".nav-toggle");
  if (toggle) {
    const set = on => { html.classList.toggle("menu-open", on); toggle.setAttribute("aria-expanded", on); toggle.textContent = on ? "close" : "menu"; };
    toggle.addEventListener("click", () => set(!html.classList.contains("menu-open")));
    for (const a of $$(".side a")) a.addEventListener("click", () => set(false));
  }

  // ── the mode line, and the section you're in
  const line = $(".modeline"), heads = $$(".prose h2[id], .prose h3[id], .home h2[id]"), tocLinks = $$(".toc a");
  let msgTimer = 0;
  function say(text) {
    const m = $(".modeline .sec"); if (!m) return;
    m.textContent = text; m.dataset.msg = "1";
    clearTimeout(msgTimer); msgTimer = setTimeout(() => { delete m.dataset.msg; where(); }, 1800);
  }
  function where() {
    const y = scrollY + innerHeight * .25, max = doc.body.scrollHeight - innerHeight;
    let cur = null;
    for (const h of heads) { if (h.offsetTop <= y) cur = h; else break; }
    for (const a of tocLinks) a.classList.toggle("on", !!cur && a.hash === "#" + cur.id);
    if (!line) return;
    const sec = $(".sec", line);
    if (!sec.dataset.msg) sec.textContent = cur ? (cur.tagName === "H3" ? "### " : "## ") + cur.textContent : "";
    $(".pos", line).textContent = max <= 0 ? "All" : scrollY <= 0 ? "Top" : scrollY >= max - 1 ? "Bot" : Math.round(scrollY / max * 100) + "%";
  }
  addEventListener("scroll", where, { passive: true });
  addEventListener("resize", where, { passive: true });
  where();

  // ── search
  let index = null, results = [], sel = 0;
  const cmdk = $(".cmdk"), input = cmdk && $("input", cmdk), list = cmdk && $("ol", cmdk), box = cmdk && $(".cmdk-body", cmdk);
  const esc = s => s.replace(/[&<>"]/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));
  const rank = { page: 0, section: 1, command: 1, key: 1, setting: 1, ref: 2 };
  function find(q) {
    const words = q.toLowerCase().split(/\s+/).filter(Boolean);
    if (!words.length) return index.filter(e => e.k === "page");
    const out = [];
    for (const e of index) {
      const t = e.t.toLowerCase(), hay = t + " " + (e.d || "").toLowerCase() + " " + (e.p || "").toLowerCase();
      if (!words.every(w => hay.includes(w))) continue;
      const w0 = words[0], bare = t.replace(/^[\/\-]+/, ""), name = bare.split(/[ \[<=]/)[0];
      const exact = t === q.toLowerCase() || (e.k !== "page" && e.k !== "section" && name === w0);
      const score = (exact ? 0 : t.startsWith(w0) || bare.startsWith(w0) ? 1 : t.includes(w0) ? 2 : 4) + rank[e.k] * .5;
      out.push([score, e]);
    }
    return out.sort((a, b) => a[0] - b[0]).slice(0, 50).map(x => x[1]);
  }
  function draw() {
    if (!index) { list.innerHTML = ""; return; }
    results = find(input.value.trim()); sel = Math.min(sel, Math.max(0, results.length - 1));
    list.innerHTML = results.length ? results.map((e, i) =>
      `<li role="option" aria-selected="${i === sel}" data-i="${i}"><span class="k">${e.k}</span><span class="t">${esc(e.t)}</span>` +
      `<span class="d">${esc([e.k === "page" ? "" : e.p, e.d].filter(Boolean).join(" · "))}</span></li>`).join("")
      : `<li class="none">nothing matches “${esc(input.value)}”</li>`;
    $('[aria-selected="true"]', list)?.scrollIntoView({ block: "nearest" });
  }
  function openSearch(help) {
    if (!cmdk) return;
    cmdk.classList.add("open"); box.hidden = !!help; $(".keys-help", cmdk).hidden = !help;
    if (help) { $(".cmdk-box", cmdk).focus(); return; }
    input.value = ""; sel = 0; input.focus();
    if (index) return draw();
    fetch(root + "search.json").then(r => r.json()).then(j => { index = j; draw(); }).catch(() => { list.innerHTML = '<li class="none">search needs the site to be served over http</li>'; });
  }
  const closeSearch = () => cmdk && cmdk.classList.remove("open");
  const go = e => { if (e) location.href = root + e.u; closeSearch(); };
  if (cmdk) {
    for (const b of $$("[data-search-btn]")) b.addEventListener("click", () => openSearch());
    input.addEventListener("input", () => { sel = 0; draw(); });
    cmdk.addEventListener("click", e => { const li = e.target.closest("li[data-i]"); if (li) go(results[+li.dataset.i]); else if (e.target === cmdk) closeSearch(); });
    cmdk.addEventListener("keydown", e => {
      if (e.key === "Escape") { closeSearch(); e.preventDefault(); }
      else if (e.key === "ArrowDown" || (e.ctrlKey && e.key === "n")) { sel = Math.min(sel + 1, results.length - 1); draw(); e.preventDefault(); }
      else if (e.key === "ArrowUp" || (e.ctrlKey && e.key === "p")) { sel = Math.max(sel - 1, 0); draw(); e.preventDefault(); }
      else if (e.key === "Enter") { go(results[sel]); e.preventDefault(); }
    });
  }

  // ── keys, as in a pager
  let pending = "";
  addEventListener("keydown", e => {
    if (e.defaultPrevented || e.metaKey || e.ctrlKey || e.altKey) return;
    if (cmdk?.classList.contains("open")) return;
    if (/^(INPUT|TEXTAREA|SELECT)$/.test(e.target.tagName) || e.target.isContentEditable) return;
    const k = e.key, row = parseFloat(getComputedStyle(doc.body).lineHeight) || 24;
    const follow = rel => { const a = $(`a[rel="${rel}"]`); if (a) location.href = a.href; else say("no " + rel + " page"); };
    if (pending === "g") {
      pending = "";
      if (k === "g") scrollTo(0, 0); else if (k === "h") location.href = root || "./"; else if (k === "d") location.href = root + "docs/"; else return;
      return e.preventDefault();
    }
    if (k === "/") openSearch();
    else if (k === "?") openSearch(true);
    else if (k === "j") scrollBy(0, row * 3);
    else if (k === "k") scrollBy(0, -row * 3);
    else if (k === "d") scrollBy(0, innerHeight / 2);
    else if (k === "u") scrollBy(0, -innerHeight / 2);
    else if (k === "G") scrollTo(0, doc.body.scrollHeight);
    else if (k === "g") { pending = "g"; setTimeout(() => { pending = ""; }, 900); }
    else if (k === "]") follow("next");
    else if (k === "[") follow("prev");
    else if (k === "t") nextTheme();
    else return;
    e.preventDefault();
  });

  // ── a missing page: say which, and offer the nearest real one
  const lost = $("#lost-path");
  if (lost) {
    const path = location.pathname.replace(/\/+$/, ""), want = path.split("/").pop().replace(/\.(html|md)$/, "").toLowerCase();
    lost.textContent = path || "/";
    const dist = (a, b) => { const d = [...Array(b.length + 1).keys()]; for (let i = 1; i <= a.length; i++) { let p = d[0]; d[0] = i; for (let j = 1; j <= b.length; j++) { const t = d[j]; d[j] = Math.min(d[j] + 1, d[j - 1] + 1, p + (a[i - 1] !== b[j - 1])); p = t; } } return d[b.length]; };
    fetch(root + "search.json").then(r => r.json()).then(j => {
      const best = j.filter(e => e.k === "page" && e.u).map(e => [dist(want, e.u.replace(/\/$/, "").split("/").pop()), e]).sort((a, b) => a[0] - b[0])[0];
      if (best && best[0] <= Math.max(3, want.length / 2)) $("#lost-hint").innerHTML = `did you mean <a href="${root + best[1].u}">${esc(best[1].t.toLowerCase())}</a>?`;
    }).catch(() => {});
  }
})();
