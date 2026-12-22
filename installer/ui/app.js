// Portal Installer: the page. It talks to the program over WebView2's message bridge
// (tools/dev/INSTALLER.md, "The bridge") and draws every screen. In a normal browser, with no
// program behind it, it loads dev/host.js, which plays the program.
"use strict";

(function () {
  const W = window.WORDS;
  const root = document.documentElement;
  const win = document.getElementById("win");
  const col = document.getElementById("col");
  const say = document.getElementById("say");
  const stage = document.getElementById("stage");
  const portal = new window.Portal(stage);

  // ---- state: what the program told us, and where the person is ----
  const S = {
    mode: null, installed: null, defaults: {}, system: {}, running: false,
    releases: null, latest: null, prereleases: false, relError: null,
    chosen: null, pick: null, plan: null, folder: null, opts: {},
    screen: null, stack: [], action: null, target: null,
    prog: null, pct: 0, phase: null, startedAt: 0, dlSince: 0, speed: 0,
    done: null, err: null, tries: 0, note: null,
  };
  let bridge = null;

  const post = (type, extra) => bridge && bridge.postMessage(Object.assign({ type }, extra || {}));

  // ---- small helpers ----
  const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]);
  const $ = (s, r = col) => r.querySelector(s);
  const now = () => performance.now();

  function bytes(n, digits) {
    if (n == null || !isFinite(n)) return "";
    let i = 0;
    while (n >= 1024 && i < 4) { n /= 1024; i++; }
    const d = digits ?? (i === 0 ? 0 : n < 10 ? 1 : 0);
    // a number never parts from its unit
    const digitsShown = i === 0 ? 0 : d;
    const figure = n.toLocaleString(window.FORMAT_LOCALE || document.documentElement.lang || undefined, { minimumFractionDigits: digitsShown, maximumFractionDigits: digitsShown });
    return `${figure}\u00a0${W.units[i]}`;
  }
  function timeLeft(s) {
    if (!isFinite(s) || s <= 0) return "";
    if (s < 8) return W.fewSeconds;
    if (s < 50) return W.aboutSeconds(Math.ceil(s / 5) * 5);
    if (s < 90) return W.aboutMinute;
    if (s < 3600) return W.aboutMinutes(Math.round(s / 60));
    return W.aboutHours(Math.round(s / 3600));
  }
  function date(iso) {
    const d = new Date(iso);
    if (isNaN(d)) return "";
    const lang = S.system.lang || navigator.language || "en";
    const same = d.getFullYear() === new Date().getFullYear() && !S.yearsVary;
    try { return new Intl.DateTimeFormat(lang, same ? { month: "short", day: "numeric" } : { month: "short", day: "numeric", year: "numeric" }).format(d); }
    catch (e) { return d.toDateString(); }
  }
  // versions: 2.2.0 > 2.2.0-beta.2 > 2.1.1
  function cmp(a, b) {
    const pa = String(a).split("-"), pb = String(b).split("-");
    const na = pa[0].split(".").map(Number), nb = pb[0].split(".").map(Number);
    for (let i = 0; i < 3; i++) if ((na[i] || 0) !== (nb[i] || 0)) return (na[i] || 0) - (nb[i] || 0);
    if (!pa[1] && pb[1]) return 1;
    if (pa[1] && !pb[1]) return -1;
    return (pa[1] || "").localeCompare(pb[1] || "", undefined, { numeric: true });
  }
  // a folder short enough for one line: the drive, …, and the last two parts
  function shortDir(d) {
    if (!d || d.length <= 42) return d || "";
    const parts = d.split(/[\\/]/);
    if (parts.length <= 4) return d;
    return `${parts[0]}\\…\\${parts.slice(-2).join("\\")}`;
  }
  // release notes are GitHub markdown: keep the points, drop the marks
  function points(md) {
    return String(md || "")
      .split(/\r?\n/)
      .map((l) => l.trim())
      .filter((l) => l && !/^#{1,6}\s/.test(l) && !/^<!--/.test(l) && !/^[-*_]{3,}$/.test(l))
      .map((l) => l.replace(/^[-*+]\s+/, "").replace(/\[([^\]]+)\]\([^)]+\)/g, "$1").replace(/[*_`]{1,2}([^*_`]+)[*_`]{1,2}/g, "$1"))
      .map((l) => l.replace(/(\w)'(\w)/g, "$1\u2019$2"))
      .filter((l) => l.length > 2);
  }
  // one line from the notes: points joined by a dot, without their own full stops, so a clamp never
  // lands after one
  // the eyebrow on an error says what was being done when it happened
  function whatFor() {
    const a = S.action;
    const v = S.target || S.chosen || S.latest || S.installed?.version || "";
    return a && W.doing[a] ? W.doing[a](v) : v ? `Portal ${v}` : "Portal";
  }
  // A version row speaks in whole sentences: the notes' opening sentences, then each point's bold title
  // (or its first sentence). fitNotes then shows as many whole ones as its lines hold, never part of one.
  function sentences(md) {
    const out = [];
    let code = false;
    for (let raw of String(md || "").split(/\r?\n/)) {
      let l = raw.trim().replace(/^>\s*/, "");
      if (/^(```|~~~)/.test(l)) { code = !code; continue; }
      // headings, rules, tables, pictures, and lines in bold alone, which act as headings
      if (code || !l || /^#{1,6}\s/.test(l) || /^<!--/.test(l) || /^[-*_]{3,}$/.test(l) || /:$/.test(l) || /^[|!]/.test(l) || /^(\*\*|__)[^*_]+(\*\*|__)[:.]?$/.test(l)) continue;
      const bullet = /^[-*+]\s+/.test(l);
      l = l.replace(/^[-*+]\s+/, "").replace(/\[([^\]]+)\]\([^)]+\)/g, "$1");
      const bold = bullet && l.match(/^\*\*([^*]+)\*\*/);
      l = (bold ? bold[1] : l).replace(/[*_`]{1,2}([^*_`]+)[*_`]{1,2}/g, "$1").replace(/(\w)'(\w)/g, "$1\u2019$2").trim();
      const parts = bullet || bold ? [l.split(/(?<=[.!?])\s+(?=[A-Z0-9“"‘(])/)[0]] : l.split(/(?<=[.!?])\s+(?=[A-Z0-9“"‘(])/);
      for (let t of parts) {
        t = t.trim().replace(/[,;:\s]+$/, "");
        // too short to say anything on its own, or an aside to the reader ("New here?")
        if (t.length < 3 || (t.length < 16 && /\?$/.test(t))) continue;
        if (!/[.!?…)”"]$/.test(t)) t += ".";
        out.push(t);
        if (out.length >= 8) return out;
      }
    }
    return out;
  }
  // Names stay whole on a line, and a lead never ends on one short word alone. Only text nodes are
  // touched, never a value that goes back to the program.
  const NAMES = /\b(Java Edition|Portal Launcher|Prism Launcher|Microsoft Store|Start menu|Portal (?=\d)|drive (?=[A-Z]\b))/g;
  function typeset(el) {
    const walk = document.createTreeWalker(el, NodeFilter.SHOW_TEXT, { acceptNode: (n) => (n.parentElement.closest("[data-path], input, .path, .fig, script") ? NodeFilter.FILTER_REJECT : NodeFilter.FILTER_ACCEPT) });
    for (let n = walk.nextNode(); n; n = walk.nextNode()) {
      const t = n.nodeValue.replace(NAMES, (m) => m.replace(/ /g, "\u00a0"));
      if (t !== n.nodeValue) n.nodeValue = t;
    }
    el.querySelectorAll(".lead, .note p, .news li, .vers__one, .row__sub.is-bad, .meta").forEach((p) => {
      if (p.dataset.ts) return;
      p.dataset.ts = 1;
      const w = document.createTreeWalker(p, NodeFilter.SHOW_TEXT);
      let last = null;
      for (let n = w.nextNode(); n; n = w.nextNode()) if (n.nodeValue.trim()) last = n;
      if (!last) return;
      const v = last.nodeValue, i = v.trimEnd().lastIndexOf(" ");
      if (i > 0 && v.trimEnd().length - i <= 14 && p.textContent.split(/\s+/).length > 4) last.nodeValue = v.slice(0, i) + "\u00a0" + v.slice(i + 1);
    });
  }
  // the chosen version's notes: as many whole sentences as its lines hold
  function fitNotes(el) {
    el.querySelectorAll('.ver[aria-checked="true"] .ver__notes[data-s]').forEach((n) => {
      const units = JSON.parse(n.dataset.s);
      if (!units.length) { n.textContent = ""; return; }
      const lh = parseFloat(getComputedStyle(n).lineHeight) || 19;
      const base = parseInt(getComputedStyle(n).getPropertyValue("--lines")) || 2;
      const fits = (t, lines) => { n.textContent = t; return n.scrollHeight <= lines * lh + 2; };
      const fill = (lines) => {
        let text = "";
        for (const u of units) {
          const c = text ? `${text} ${u}` : u;
          if (fits(c, lines)) text = c;
          else break; // never skip the opening sentence for a later, shorter one
        }
        return text;
      };
      let text = fill(base) || fill(base + 1);
      if (!text) {
        // one sentence longer than three lines: end it at a word, never after a stop
        const words = units[0].split(" ");
        let k = words.length;
        while (k > 1 && !fits(words.slice(0, k).join(" ").replace(/[.,;:!?·\s]+$/, "") + "…", base + 1)) k--;
        text = words.slice(0, k).join(" ").replace(/[.,;:!?·\s]+$/, "") + "…";
      }
      n.textContent = text;
    });
    el.querySelectorAll('.ver:not([aria-checked="true"]) .ver__notes[data-s]').forEach((n) => (n.textContent = ""));
  }

  const ICON = {
    arrow: '<path d="M5 12h14M13 6l6 6-6 6"/>',
    chevron: '<path d="M9 6l6 6-6 6"/>',
    check: '<path d="M5 12.5l4.5 4.5L19 7.5"/>',
    up: '<path d="M12 19V5M6 11l6-6 6 6"/>',
    down: '<path d="M12 4v11M7 10l5 5 5-5M5 20h14"/>',
    layers: '<path d="M12 3l9 5-9 5-9-5 9-5z"/><path d="M3 13l9 5 9-5"/>',
    wrench: '<path d="M14.7 6.3a4 4 0 0 0 5 5L21 13a6 6 0 0 1-8.2 2.3L6 22l-4-4 6.7-6.8A6 6 0 0 1 11 3l1.7 1.3a4 4 0 0 0 2 2z"/>',
    trash: '<path d="M4 7h16M10 11v6M14 11v6M6 7l1 13h10l1-13M9 7V4h6v3"/>',
    alert: '<path d="M12 3l10 18H2L12 3z"/><path d="M12 10v4.5M12 17.5v.01"/>',
    shield: '<path d="M12 3l8 3v6c0 4.5-3.4 8-8 9-4.6-1-8-4.5-8-9V6l8-3z"/><path d="M8.5 12l2.5 2.5 4.5-5"/>',
    skip: '<path d="M4 12a8 8 0 1 0 2.3-5.7L4 8.5"/><path d="M4 4v4.5h4.5"/>',
    info: '<circle cx="12" cy="12" r="9"/><path d="M12 11v5.5M12 7.5v.01"/>',
    out: '<path d="M14 4h6v6M20 4l-9 9M18 14v6H4V6h6"/>',
    flask: '<path d="M9 3h6M10 3v6L4.5 19a1.5 1.5 0 0 0 1.3 2h12.4a1.5 1.5 0 0 0 1.3-2L14 9V3"/><path d="M7 15h10"/>',
  };
  const icon = (n) => `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${ICON[n]}</svg>`;
  const btn = (label, act, o = {}) =>
    `<button type="button" class="btn ${o.primary ? "btn--primary btn--lg" : o.ghost ? "btn--ghost btn--lg" : "btn--lg"}${o.cls ? " " + o.cls : ""}" data-act="${act}"${o.focus ? " data-focus" : ""}${o.disabled ? " disabled" : ""}${o.attrs || ""}>${esc(label)}${o.icon ? icon(o.icon) : ""}</button>`;
  const note = (kind, ic, head, body) => `<div class="note note--${kind}" role="note">${icon(ic)}<b>${esc(head)}</b><span>${esc(body)}</span></div>`;

  // ---- the look ----
  function applySystem(sys) {
    S.system = Object.assign({}, S.system, sys);
    const q = new URLSearchParams(location.search);
    if (sys.theme) root.dataset.theme = sys.theme;
    const reduce = sys.reducedMotion ?? matchMedia("(prefers-reduced-motion: reduce)").matches;
    root.dataset.motion = reduce ? "reduce" : "full";
    if (sys.highContrast) root.dataset.contrast = "more"; else delete root.dataset.contrast;
    // Numbers and dates follow the regional format; the words follow the display languages (words/pick.js), and
    // the page's lang= with them, so hyphenation and a screen reader use the language the words are in.
    if (sys.lang) window.FORMAT_LOCALE = sys.lang;
    if (Array.isArray(sys.ui) && sys.ui.length && sys.ui.join() !== S.uiLangs) {
      S.uiLangs = sys.ui.join();
      window.useLanguage(sys.ui);
    }
    for (const [act, key] of [["minimize", "minimize"], ["close", "close"]])
      document.querySelector(`.bar [data-act="${act}"]`)?.setAttribute("aria-label", W[key]);
    const accent = /^#?[0-9a-f]{6}$/i.test(sys.accent || "") ? "#" + sys.accent.replace("#", "") : null;
    if (accent && !sys.highContrast) {
      root.style.setProperty("--accent", accent);
      // ink that reads on the accent: dark on a light accent, white on a deep one
      const lum = (k) => {
        const [r, g, b] = [1, 3, 5].map((i) => (parseInt(accent.slice(i, i + 2), 16) / 255) * k).map((c) => (c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4));
        return 0.2126 * r + 0.7152 * g + 0.0722 * b;
      };
      const INK = 0.0075; // #150a24
      const ink = (L) => ((L + 0.05) / (INK + 0.05) > 1.05 / (L + 0.05) ? "#150a24" : "#ffffff");
      root.style.setProperty("--accent-ink", ink(lum(1)));
      // the light look fills buttons with the accent darkened by about a fifth, and further if neither ink
      // would reach 4.5:1 on it
      // white ink on the accent darkened a little, when a little is enough; otherwise the accent as it is,
      // with dark ink, so a warm accent never turns brown
      const white = (L) => 1.05 / (L + 0.05);
      let k = 1;
      while (k > 0.66 && white(lum(k)) < 5.5) k -= 0.02;
      let ok = white(lum(k)) >= 5.5;
      if (!ok) { k = 1; while (k > 0.74 && white(lum(k)) < 4.5) k -= 0.02; ok = white(lum(k)) >= 4.5; }
      if (!ok) k = 1;
      const fill = "#" + [1, 3, 5].map((i) => Math.round(parseInt(accent.slice(i, i + 2), 16) * k).toString(16).padStart(2, "0")).join("");
      root.style.setProperty("--mark-fill", fill);
      root.style.setProperty("--mark-ink", ok ? "#ffffff" : ink(lum(1)));
    } else {
      root.style.removeProperty("--accent");
      root.style.removeProperty("--accent-ink");
      root.style.removeProperty("--mark-ink");
      root.style.removeProperty("--mark-fill");
    }
    portal.setLook({ light: root.dataset.theme === "light", still: reduce });
    void q;
  }

  // ---- layout: the portal sits in the middle of the space right of the column ----
  function place() {
    const w = win.clientWidth, h = win.clientHeight;
    if (!w || !h) return;
    const dpr = window.devicePixelRatio || 1;
    const snap = (v) => Math.round(v * dpr) / dpr;
    const left = col.offsetLeft;
    const colW = col.offsetWidth;
    // the portal keeps 24 px from the words; its glow never reaches into them (keep, below)
    // (a small window lets it come 16 px close, so its art stays at 3 px a cell; the halo may clip at the edge)
    const small = w <= 720;
    const L = left + colW + (small ? 16 : 24), R = w - (small ? 12 : 20), T = 44, B = h;
    const fit = Math.min(((R - L) * 0.97) / window.Portal.FRAME_W, ((B - T) * 0.7) / window.Portal.FRAME_H);
    const cell = Math.max(1, Math.min(6, Math.floor(fit * dpr))) / dpr;
    const x = snap((L + R) / 2), y = snap(T + (B - T) * 0.48);
    portal.layout({ x, y, cell, keep: [0, 44, left + colW + 16, h], ceil: 50 });
    // the light look's ground sits under the portal, wherever it is
    stage.style.setProperty("--px", x + "px");
    stage.style.setProperty("--py", y + "px");
    stage.style.setProperty("--pr", Math.round(window.Portal.FRAME_H * cell * 1.9 * 1.15) + "px");
  }
  new ResizeObserver(() => { place(); if (current) fit(current); }).observe(win);

  // ---- screens ----
  // Each returns { kind: "hero" | "form", html, say }. The column swaps with a short fade up; focus goes to
  // the element marked data-focus (the primary action), and the live region reads the heading and lead.
  // a list that scrolls fades at the edge where more is waiting
  function fade(box) {
    if (!box) return;
    const set = () => {
      box.classList.toggle("is-more", box.scrollTop + box.clientHeight < box.scrollHeight - 2);
      box.classList.toggle("is-less", box.scrollTop > 2);
      // a list says how many rows sit out of sight above and below
      const vers = box.classList.contains("vers");
      const bar = box.parentElement.querySelector(vers ? ".vers__more" : ".rows__more");
      if (bar) {
        const rows = [...box.querySelectorAll(vers ? ".ver" : ".row")];
        const above = rows.filter((r) => r.offsetTop + r.offsetHeight / 2 < box.scrollTop).length;
        const below = rows.filter((r) => r.offsetTop + r.offsetHeight / 2 > box.scrollTop + box.clientHeight).length;
        const [up, down, count] = [bar.querySelector('[data-scroll="up"]'), bar.querySelector('[data-scroll="down"]'), vers ? bar.firstElementChild : null];
        up.textContent = above ? `\u2191 ${vers ? W.newerAbove(above) : W.moreAbove(above)}` : "";
        down.textContent = below ? `\u2193 ${vers ? W.olderBelow(below) : W.moreBelow(below)}` : "";
        up.hidden = !above;
        down.hidden = !below;
        if (count) count.hidden = !!(above || below);
      }
    };
    set();
    if (!box.dataset.fade) { box.dataset.fade = 1; box.addEventListener("scroll", set, { passive: true }); }
  }
  // The folder can be typed as well as chosen. Enter or leaving the field asks the program about it; Escape
  // puts back what was there. At rest the field shows the end of the path, the part that names the folder.
  function pathField(f) {
    if (!f) return;
    const was = f.value;
    const show = f.parentElement.querySelector(".path__show");
    const rest = () => { f.scrollLeft = f.scrollWidth; if (show) { show.dataset.path = f.value; fitPaths(f.parentElement); } };
    requestAnimationFrame(rest);
    const send = () => {
      const v = f.value.trim();
      if (v && v !== (S.folder?.dir || S.defaults.dir)) { S.folder = null; post("option", { key: "dir", value: v }); refresh(); }
      else rest();
    };
    f.addEventListener("keydown", (e) => {
      if (e.key === "Enter") { e.preventDefault(); send(); }
      if (e.key === "Escape") { e.preventDefault(); e.stopPropagation(); f.value = was; rest(); }
    });
    f.addEventListener("blur", () => { if (!S.redrawing) send(); });
  }
  // Headings carry versions from the data, so they shrink to fit the column rather than spill or wrap.
  // The working screen keeps room for the tallest note it could show (a slow line, a file fetched again,
  // "Stop now?"), measured in the words and width it has, so the figure and bar never move.
  function reserveSlot(el) {
    const slot = el.querySelector("#w-note");
    if (!slot) return;
    const r = W.retrying(3, 3);
    const probe = document.createElement("div");
    probe.style.cssText = "position:absolute;visibility:hidden;left:0;right:0;top:0";
    // the same room on every kind of work, so the figure sits at one height whatever is being done
    const asks = Object.values(W.stopSafe).map((f) => (typeof f === "function" ? f(S.target || S.installed?.version || "") : f));
    probe.innerHTML = [...asks.map((t) => note("warn", "alert", W.stopAsk, t)), note("warn", "skip", r.head, r.body), note("info", "info", W.slow.head, W.slow.body)].join("");
    slot.style.position = "relative";
    slot.appendChild(probe);
    let tall = 0;
    for (const n of probe.children) tall = Math.max(tall, n.getBoundingClientRect().height + parseFloat(getComputedStyle(n).marginTop));
    probe.remove();
    slot.style.minHeight = Math.ceil(tall) + "px";
  }
  function fit(el) {
    reserveSlot(el);
    fitNotes(el);
    typeset(el);
    fitNews(el);
    fitList(el);
    fitPaths(el);
    const rows = el.querySelector(".rows");
    if (rows) {
      // too many rows for the window: they scroll, and a line under them says how many wait out of sight
      const more = el.querySelector(".rows__more");
      rows.style.flex = "";
      rows.style.height = "";
      more.hidden = true;
      if (rows.scrollHeight > rows.clientHeight + 1) more.hidden = false;
      wholeRows(rows, ".row");
      fade(rows);
    }
    fitActs(el);
    el.querySelectorAll(".display, .hero").forEach((h) => {
      h.style.fontSize = "";
      let size = parseFloat(getComputedStyle(h).fontSize);
      const min = size * 0.55;
      while (h.scrollWidth > h.clientWidth + 1 && size > min) { size -= 2; h.style.fontSize = size + "px"; }
    });
  }

  // the chosen version stays in sight, whatever else the list does
  // and the list only ever rests on a whole row, never on the tail of the one above
  function showPicked(box) {
    const el = box && box.querySelector('[aria-checked="true"]');
    if (!el) return;
    // the chosen row in sight, with the whole row above it when both fit; never a part of a row
    const prev = el.previousElementSibling;
    const top = !prev ? 0 : el.offsetTop + el.offsetHeight - prev.offsetTop <= box.clientHeight ? prev.offsetTop : el.offsetTop;
    const seen = el.offsetTop >= box.scrollTop - 1 && el.offsetTop + el.offsetHeight <= box.scrollTop + box.clientHeight + 1;
    const cut = prev && prev.offsetTop < box.scrollTop - 1 && prev.offsetTop + prev.offsetHeight > box.scrollTop + 1;
    // the list's top padding takes the fade, so the row above sits just under it
    if (!seen || cut) box.scrollTop = Math.max(0, top - (prev ? 10 : 0));
  }
  // What's new shows whole points only; the rest is behind All notes
  function fitNews(el) {
    const ul = el.querySelector(".news ul");
    if (!ul) return;
    const items = [...ul.querySelectorAll("li:not(.news__more)")];
    const more = ul.querySelector(".news__more");
    const total = Number(ul.dataset.total) || items.length;
    const card = ul.closest(".news");
    card.classList.remove("is-cut");
    items.forEach((li) => (li.hidden = false));
    more.hidden = total <= items.length;
    const say = (n) => (more.innerHTML = `<button type="button" class="link" data-act="notes">${esc(W.moreNotes(n))}</button>`);
    say(total - items.length);
    const room = ul.clientHeight;
    const fits = (li) => li.hidden || li.offsetTop - ul.offsetTop + li.offsetHeight <= room + 1;
    let shown = items.length;
    while (shown > 1 && !(fits(items[shown - 1]) && fits(more))) {
      items[--shown].hidden = true;
      more.hidden = false;
      say(total - shown);
    }
    card.classList.toggle("is-cut", !more.hidden);
  }
  // A list rests on whole rows, and where it is cut, the cut falls through the next row's name, under
  // the fade: a long list never looks like a short one, and no row is ever sliced through its notes.
  // A row of actions too long for the column (a longer language) stacks, each still where text starts.
  function fitActs(el) {
    const acts = el.querySelector(".acts");
    if (!acts) return;
    acts.classList.remove("is-stacked");
    if (acts.scrollWidth > acts.clientWidth + 1) acts.classList.add("is-stacked");
  }
  function fitList(el) {
    const box = el && el.querySelector(".vers");
    if (!box) return;
    box.style.flex = "";
    box.style.height = "";
    // with little room (a warning below, a small window) only the chosen version shows its notes, so more
    // whole versions stay in sight
    box.classList.remove("is-tight");
    if (box.clientHeight < 200) box.classList.add("is-tight");
    showPicked(box);
    wholeRows(box, ".ver");
    fade(box);
  }
  // A list that scrolls ends on a whole row, or runs on through the next row's name under the fade; never a
  // sliver. (Its fade, and for versions the count under it, say what's further down.)
  function wholeRows(box, sel, peek = 30) {
    if (box.scrollHeight > box.clientHeight + 1) {
      const top = box.scrollTop, h = box.clientHeight;
      let end = 0, next = null;
      for (const r of box.querySelectorAll(sel)) {
        const a = r.offsetTop - top, b = a + r.offsetHeight;
        if (a >= -1 && b <= h + 1) end = b;
        else if (a > h - 1) break;
        else if (a > 0) { next = a; break; }
      }
      // a next row shows only if enough of it fits (versions: its name); otherwise the list stops on the last whole row
      if (end > 0 && next != null && h - next < peek) { box.style.flex = "none"; box.style.height = Math.min(Math.ceil(end + 2), Math.floor(next)) + "px"; }
    }
  }
  // A folder shows its end, the part that names it, with a leading … in place of what doesn't fit.
  const measure = document.createElement("canvas").getContext("2d");
  function fitPath(text, width, font) {
    measure.font = font;
    if (!text || measure.measureText(text).width <= width) return text || "";
    const parts = text.split(/(?=[\\/])/);
    const w = (t) => measure.measureText(t).width;
    // keep the end, which names the folder, and as much of the start as fits: C:\Users\…\Programs\PortalLauncher
    if (parts.length > 2) {
      let head = 1, tail = 1;
      const make = (h, t) => parts.slice(0, h).join("") + "\\…" + parts.slice(parts.length - t).join("");
      if (w(make(head, tail)) <= width) {
        for (let grew = true; grew; ) {
          grew = false;
          if (head + tail < parts.length - 1 && w(make(head, tail + 1)) <= width) { tail++; grew = true; }
          if (head + tail < parts.length - 1 && w(make(head + 1, tail)) <= width) { head++; grew = true; }
        }
        return make(head, tail);
      }
    }
    for (let i = 1; i < parts.length; i++) {
      const t = "…" + parts.slice(i).join("");
      if (measure.measureText(t).width <= width) return t;
    }
    let t = parts[parts.length - 1];
    while (t.length > 1 && measure.measureText("…" + t).width > width) t = t.slice(1);
    return "…" + t;
  }
  function fitPaths(el) {
    el.querySelectorAll("[data-path]").forEach((p) => {
      const box = p.parentElement;
      const width = box.clientWidth - (p.offsetLeft - box.offsetLeft) - 1;
      const cs = getComputedStyle(p);
      p.textContent = fitPath(p.dataset.path, width, `${cs.fontWeight} ${cs.fontSize} ${cs.fontFamily}`);
    });
  }

  const screens = {
    blank: () => ({ kind: "hero", html: "" }),

    welcome() {
      const size = S.plan?.installBytes ? bytes(S.plan.installBytes) : "";
      return {
        kind: "hero",
        html: `<div class="head">
            <p class="eyebrow">${esc(W.welcomeEyebrow(S.latest))}</p>
            <h1 class="hero">${esc(W.welcomeTitle)}</h1>
            <p class="lead">${esc(W.welcomeLead)}</p>
            <p class="meta">${esc(W.welcomeMeta(size))}</p>
            <p class="meta meta--note">${esc(W.welcomeStats)} <button type="button" class="link link--inline" data-act="privacy">${esc(W.whatsSent)}</button></p>
          </div>
          <div class="acts">${btn(W.install, "install", { primary: true, focus: true, icon: "arrow" })}${btn(W.options, "options", { ghost: true })}</div>`,
        say: `${W.welcomeTitle.replace("\n", " ")} ${W.welcomeLead}`,
      };
    },

    options() {
      const v = S.chosen || S.latest;
      const pinned = v && S.latest && cmp(v, S.latest) < 0;
      const f = S.folder;
      const need = S.plan?.installBytes;
      const dir = f?.dir || S.defaults.dir || "";
      let sub;
      if (!f) sub = `<span class="row__sub">${esc(W.folderChecking)}</span>`;
      else if (f.ok === false) sub = `<span class="row__sub is-bad">${esc(f.why || W.space.lead(dir.slice(0, 1).toUpperCase()))}</span>`;
      else sub = `<span class="row__sub num">${esc(W.folderFree(bytes(f.freeBytes), need ? bytes(need) : ""))}</span>`;
      const sw = (key, label, labelId) => `<button type="button" class="switch" role="switch" aria-checked="${!!S.opts[key]}" data-opt="${key}" aria-labelledby="${labelId}"></button>`;
      const chk = (key, label) => `<button type="button" class="toggle" role="switch" aria-checked="${!!S.opts[key]}" data-opt="${key}"><span class="switch" aria-hidden="true"></span>${esc(label)}</button>`;
      return {
        kind: "form",
        html: `<div class="head">
            <p class="eyebrow">${esc(W.optionsEyebrow(v || ""))}</p>
            <h1 class="display">${esc(W.optionsTitle)}</h1>
          </div>
          <div class="body"><div class="rows fade">
            <div class="row row--one"><div class="row__main row__line"><span class="row__name" id="l-ver">${esc(W.version)}</span><span class="row__sub" id="d-ver">${v ? esc(pinned ? W.versionPinned(v) : W.versionNewest(v)) : '<span class="skel"></span>'}</span></div>
              <div class="row__tools"><button type="button" class="link row__act" data-act="versions" id="b-ver" aria-labelledby="b-ver l-ver" aria-describedby="d-ver">${esc(W.change)}</button></div></div>
            <div class="row"><div class="row__main"><span class="row__name" id="l-dir">${esc(W.folder)}</span><span class="pathbox"><input class="path" id="i-dir" value="${esc(dir)}" spellcheck="false" autocomplete="off" aria-labelledby="l-dir" aria-describedby="d-dir" title="${esc(W.folderEdit)}"><span class="path__show" aria-hidden="true" data-path="${esc(dir)}"></span></span><span id="d-dir">${sub}</span></div>
              <div class="row__tools"><button type="button" class="link row__act" data-act="browse" id="b-dir" aria-labelledby="b-dir l-dir" aria-describedby="d-dir">${esc(W.change)}</button></div></div>
            <div class="row row--tap" data-tap="autoUpdate"><div class="row__main"><span class="row__name" id="l-auto">${esc(W.autoUpdate)}</span><span class="row__sub row__sub--wrap" id="d-auto">${esc(pinned ? W.autoUpdatePinned(v) : W.autoUpdateOn)}</span></div>${sw("autoUpdate", W.autoUpdate, "l-auto").replace("<button", '<button aria-describedby="d-auto"')}</div>
            <div class="row row--one row--tap" data-tap="desktopShortcut"><div class="row__main"><span class="row__name" id="l-desk">${esc(W.desktopShortcut)}</span></div>${sw("desktopShortcut", W.desktopShortcut, "l-desk")}</div>
            <div class="row row--one row--tap" data-tap="startMenu"><div class="row__main"><span class="row__name" id="l-start">${esc(W.startMenuShortcut)}</span></div>${sw("startMenu", W.startMenuShortcut, "l-start")}</div>
            <div class="row row--tap" data-tap="statistics"><div class="row__main"><span class="row__name" id="l-stats">${esc(W.statistics)}</span><span class="row__sub row__sub--wrap" id="d-stats">${esc(S.opts.statistics ? W.statisticsOn : W.statisticsOff)} <button type="button" class="link link--inline" data-act="privacy">${esc(W.whatsSent)}</button></span></div>${sw("statistics", W.statistics, "l-stats").replace("<button", '<button aria-describedby="d-stats"')}</div>
            <div class="row row--one row--tap" data-tap="launchAfter"><div class="row__main"><span class="row__name" id="l-launch">${esc(W.launchAfter)}</span></div>${sw("launchAfter", W.launchAfter, "l-launch")}</div>
          </div><div class="vers__more rows__more" hidden><button type="button" tabindex="-1" class="link" data-scroll="up" aria-hidden="true" hidden></button><button type="button" tabindex="-1" class="link" data-scroll="down" aria-hidden="true" hidden></button></div></div>
          <div class="acts">${btn(W.install, "install", { primary: true, focus: true, icon: "arrow", disabled: f && f.ok === false })}${btn(W.back, "back", { ghost: true })}</div>`,
        say: W.optionsTitle,
        after: (el) => pathField(el.querySelector("#i-dir")),
      };
    },

    versions() {
      const have = S.installed?.version;
      const list = (S.releases || []).filter((r) => S.prereleases || !r.prerelease);
      S.yearsVary = new Set(list.map((r) => new Date(r.published).getFullYear())).size > 1;
      const pick = S.pick || S.chosen || have || S.latest;
      const rel = list.find((r) => r.version === pick);
      let rows;
      if (!S.releases) rows = `<p class="empty">${S.relError ? esc(W.versionsOffline) : '<span class="skel" style="width:9em"></span>'}</p>`;
      else
        rows = list.map((r, i) => {
          const tags = [
            r.version === S.latest ? `<span class="tag tag--new">${esc(W.newest)}</span>` : "",
            r.prerelease ? `<span class="tag tag--pre">${esc(W.pre)}</span>` : "",
            r.version === have ? `<span class="tag">${esc(W.installedTag)}</span>` : "",
          ].join("");
          const on = r.version === pick;
          return `<div class="ver" role="radio" aria-checked="${on}" tabindex="${on ? 0 : -1}" data-ver="${esc(r.version)}"${on ? " data-focus" : ""} aria-labelledby="v${i} v${i}d" aria-describedby="v${i}n">
              <span class="ver__dot" aria-hidden="true"></span>
              <span class="ver__top" id="v${i}"><span class="ver__v">${esc(r.version)}</span>${tags}</span>
              <span class="ver__date" id="v${i}d">${esc(date(r.published))}</span>
              <span class="ver__notes" id="v${i}n" data-s="${esc(JSON.stringify(sentences(r.notes)))}"></span>
            </div>`;
        }).join("");
      let warn = "";
      if (rel && have && cmp(pick, have) < 0) { const w = W.warnOlder(pick, have); warn = note("warn", "alert", w.head, w.body); }
      else if (rel && rel.prerelease) warn = note("warn", "flask", W.warnPre.head, W.warnPre.body);
      else if (rel && S.latest && cmp(pick, S.latest) < 0) { const w = W.warnPinned(pick); warn = note("info", "info", w.head, w.body); }
      const modify = S.mode === "modify" || (S.installed && S.stack.includes("modify"));
      const same = modify && pick === have;
      const primary = same ? W.onIt(pick) : modify ? W.changeTo(pick || "") : W.use(pick || "");
      return {
        kind: "form",
        html: `<div class="head">
            <p class="eyebrow">${esc(have ? W.versionsEyebrowInstalled(have) : W.versionsEyebrowNew(S.releases ? list.length : 0))}</p>
            <h1 class="display">${esc(W.versionsTitle)}</h1>
          </div>
          <div class="body">
            <div class="vers fade${S.releases && list.length === 1 ? " vers--one" : ""}" role="radiogroup" aria-label="${esc(W.versionsTitle)}">${rows}</div>
            <div class="vers__foot"><span class="vers__more">${S.releases && list.length === 1 ? `<span class="vers__one">${esc(W.onlyOne)}</span>` : `<span class="bodybar__label num">${S.releases ? esc(W.versionsCount(list.length)) : ""}</span>`}<button type="button" tabindex="-1" class="link" data-scroll="up" aria-hidden="true"></button><button type="button" tabindex="-1" class="link" data-scroll="down" aria-hidden="true"></button></span>
              <button type="button" class="toggle" data-act="prereleases" role="switch" aria-checked="${S.prereleases}"><span class="switch" aria-hidden="true"></span>${esc(W.showPre)}</button></div>
            ${warn}
          </div>
          <div class="acts">${btn(primary, "use", { primary: true, disabled: !rel || same })}${btn(W.back, "back", { ghost: true, focus: !rel })}</div>`,
        kindOne: S.releases && list.length === 1,
        say: W.versionsTitle,
      };
    },

    work() {
      const a = S.action, v = S.target || S.installed?.version || "";
      const stop = a !== "uninstall";
      return {
        kind: "work",
        html: `<div class="head">
            <h1 class="eyebrow" id="w-what">${esc(W.doing[a](v))}</h1>
            <p class="fig" aria-hidden="true"><span id="w-pct">${a === "uninstall" ? N(S.plan?.remove || 0) : 0}</span>${a === "uninstall" ? `<small class="fig__words" id="w-unit">${esc(W.filesLeftWord(S.plan?.remove || 0, S.plan?.remove || 0))}</small>` : "<small>%</small>"}</p>
            <div class="meter is-unknown" id="w-meter" role="progressbar" aria-labelledby="w-what" aria-valuemin="0" aria-valuemax="100"><i></i></div>
            <p class="now" id="w-now">${esc(W.phase.resolving)}</p>
            ${a === "uninstall" ? "" : '<p class="rate" id="w-rate"></p>'}
            <p class="plan" id="w-plan"></p>
            <div class="slot" id="w-note"></div>
          </div>
          <div class="acts" id="w-acts">${stop ? btn(W.cancel, "cancel", { ghost: true, focus: true }) : `<span class="acts__say">${esc(W.removeNoStop)}</span>`}</div>`,
        say: W.doing[a](v),
        after: () => { S.lastText = 0; paintWork(true); },
      };
    },

    done() {
      const d = S.done || {};
      const a = d.action || S.action || "install";
      const v = d.version || S.target || "";
      const secs = (d.seconds ?? (now() - S.startedAt) / 1000);
      const p = S.plan || {};
      let key = a;
      if (a === "repair" && !p.fetch) key = "repairClean";
      const where = S.opts.desktopShortcut && S.opts.startMenu ? W.whereBoth : S.opts.desktopShortcut ? W.whereDesktop : "";
      const body = W.done[key].body(v, {
        where, auto: S.opts.autoUpdate, time: W.took(secs),
        changed: p.fetch != null ? W.doneChanged(p.fetch, p.keep) : "",
        pinned: S.latest && cmp(v, S.latest) < 0, files: (p.fetch || 0) + (p.keep || 0), fixed: p.fetch || 0,
      });
      const gone = a === "uninstall";
      const acts = gone
        ? btn(W.close, "close", { primary: true, focus: true })
        : btn(W.openPortal, "launch", { primary: true, focus: true, icon: "arrow" }) + btn(W.close, "close", { ghost: true });
      return {
        kind: "hero",
        html: `<div class="head">
            <p class="eyebrow">${esc(W.doneEyebrow(gone ? S.installed?.version || v : v, W.doneVerb[a === "repair" && !(S.plan && S.plan.fetch) ? "repairClean" : a] || W.doneVerb.install, W.took(secs)))}</p>
            <h1 class="hero">${esc(W.done[key].title)}</h1>
            <p class="lead">${esc(body)}</p>
          </div>
          <div class="acts">${acts}</div>`,
        say: `${W.done[key].title} ${body}`,
      };
    },

    update() {
      const have = S.installed?.version, v = S.latest;
      const p = S.plan;
      const rel = (S.releases || []).find((r) => r.version === v);
      const pts = points(rel?.notes);
      const lead = p && p.to === v ? W.updateLead(p.fetch, bytes(p.downloadBytes), p.keep) : W.updateLeadWait;
      return {
        kind: pts.length ? "form" : "hero",
        html: `<div class="head">
            <p class="eyebrow">${esc(W.updateEyebrow(have))}</p>
            <h1 class="display">${esc(W.updateTitle(v))}</h1>
            <p class="lead num">${esc(lead)}</p>
          </div>
          <div class="body">
            ${pts.length ? `<section class="news" aria-labelledby="n-head">
              <div class="news__head"><span class="bodybar__label" id="n-head">${esc(W.whatsNew)}</span>
                <button type="button" class="link" data-act="notes">${esc(W.allNotes)}${icon("out")}</button></div>
              <ul data-total="${pts.length}">${pts.slice(0, 12).map((t) => `<li>${esc(t)}</li>`).join("")}<li class="news__more" hidden></li></ul>
            </section>` : rel ? `<p class="news__none">${esc(W.noNotes)}</p>` : ""}
            ${S.running ? note("info", "info", W.running.eyebrow, W.runningNote) : ""}
          </div>
          <div class="acts">${btn(W.update, "update", { primary: true, focus: true, icon: "arrow" })}${btn(W.otherOptions, "modify", { ghost: true })}</div>`,
        say: `${W.updateTitle(v)}. ${lead}`,

      };
    },

    current() {
      const v = S.installed?.version;
      const lead = W.currentLead(S.opts.autoUpdate !== false);
      return {
        kind: "hero",
        html: `<div class="head">
            <p class="eyebrow">${esc(W.currentEyebrow(v))}</p>
            <h1 class="hero">${esc(W.currentTitle)}</h1>
            <p class="lead">${esc(lead)}</p>
          </div>
          <div class="acts">${btn(W.openPortal, "launch", { primary: true, focus: true, icon: "arrow" })}${btn(W.otherOptions, "modify", { ghost: true })}</div>`,
        say: `${W.currentTitle.replace("\n", " ")} ${lead}`,
      };
    },

    checking() {
      return {
        kind: "hero",
        html: `<div class="head">
            <p class="eyebrow">${esc(W.currentEyebrow(S.installed?.version || ""))}</p>
            <h1 class="lead" style="margin-top:14px">${esc(W.checking)}</h1>
            <div class="meter is-unknown" role="progressbar" aria-label="${esc(W.checking)}"><i></i></div>
          </div><div class="acts"></div>`,
        say: W.checking,
      };
    },

    modify() {
      const v = S.installed?.version || "";
      const newer = S.latest && v && cmp(S.latest, v) > 0;
      const c = W.choices;
      const choice = (act, ic, t, cls = "") =>
        `<button type="button" class="choice ${cls}" data-act="${act}" aria-labelledby="c-${act}" aria-describedby="c-${act}-s"><span class="choice__icon">${icon(ic)}</span><span><b id="c-${act}">${esc(t.title)}</b><span id="c-${act}-s">${esc(t.sub)}</span></span>${icon("chevron").replace("<svg", '<svg class="choice__go"')}</button>`;
      const up = newer ? choice("update", "up", c.update(S.latest, S.plan?.to === S.latest ? bytes(S.plan.downloadBytes) : ""), "choice--accent") : "";
      return {
        kind: "form",
        html: `<div class="head">
            <p class="eyebrow">${esc(W.modifyEyebrow)}</p>
            <h1 class="display">${esc(W.modifyTitle(v))}</h1>
            <p class="where" title="${esc(S.installed?.dir)}"><span class="pfit" data-path="${esc(S.installed?.dir || "")}"></span></p>
          </div>
          <div class="body"><div class="choices" role="group" aria-label="${esc(W.modifyTitle(v))}">
            ${up}${choice("versions", "layers", c.version)}${choice("repair", "wrench", c.repair)}${choice("remove", "trash", c.remove, "choice--danger")}
          </div></div>
          <div class="acts">${btn(W.close, "close", { ghost: true })}</div>`,
        say: W.modifyTitle(v),
        focus: ".choice",
      };
    },

    uninstall() {
      const v = S.installed?.version || "";
      return {
        kind: "hero",
        html: `<div class="head">
            <p class="eyebrow">${esc(W.removeEyebrow(S.installed?.version))}</p>
            <h1 class="display">${esc(W.removeTitle)}</h1>
            <p class="lead">${esc(W.removeLead(v))}</p>
          </div>
          <div class="body">${note("good", "shield", W.removeKeep.head, W.removeKeep.body)}</div>
          <div class="acts">${btn(W.keepPortal, "keep", { primary: true, focus: true })}
            <button type="button" class="btn btn--lg btn--hold" data-hold data-label="${esc(W.holdRemove)}" aria-describedby="hold-help">${esc(W.holdRemove)}</button>
            <span class="sr" id="hold-help">${esc(W.holdHelp)}</span></div>`,
        say: `${W.removeTitle} ${W.removeLead(v)}`,
        after: (el) => holdButton(el.querySelector("[data-hold]"), () => begin("uninstall")),
      };
    },

    error() {
      const e = S.err || {};
      const code = e.code;
      if (code === "offline") {
        return {
          kind: "hero",
          html: `<div class="head"><p class="eyebrow">${esc(whatFor())}</p><h1 class="display">${esc(W.offline.title)}</h1><p class="lead">${esc(W.offline.lead)}</p></div>
            <div class="body"></div>
            <div class="acts">${btn(W.tryNow, "retry", { primary: true, focus: true })}${btn(S.stack.length ? W.back : W.close, S.stack.length ? "back" : "close", { ghost: true })}<p class="live" id="e-live" aria-live="off"><i></i><span id="e-count">${esc(W.retryNow)}</span></p></div>`,
          say: `${W.offline.title}. ${W.offline.lead}`,
          after: () => countdown(),
        };
      }
      if (code === "space") {
        const f = S.folder || {};
        const need = S.plan?.installBytes || e.need;
        const dir = f.dir || S.defaults.dir || "C:";
        const lead = W.space.lead(dir.slice(0, 1).toUpperCase());
        return {
          kind: "hero",
          html: `<div class="head"><p class="eyebrow">${esc(W.space.eyebrow(dir.slice(0, 1).toUpperCase()))}</p><h1 class="display">${esc(W.space.title)}</h1><p class="lead num">${esc(lead)}</p></div>
            <div class="body"><div class="need" aria-hidden="true"><div class="meter meter--need" style="--p:${Math.min(1, (f.freeBytes ?? e.free ?? 0) / (need || 1)).toFixed(3)}"><i></i></div>
              <p class="need__row num"><span>${esc(W.space.free(bytes(f.freeBytes ?? e.free)))}</span><span>${esc(W.space.need(bytes(need)))}</span></p></div></div>
            <div class="acts">${btn(W.space.other, "browse", { primary: true, focus: true })}${btn(W.tryAgain, "retry", { ghost: true })}</div>`,
          say: `${W.space.title}. ${lead}`,
        };
      }
      if (code === "running") {
        const lead = S.action === "uninstall" ? W.running.leadRemove : S.action === "update" || S.action === "version" ? W.running.leadUpdate : W.running.lead;
        return {
          kind: "hero",
          html: `<div class="head"><p class="eyebrow">${esc(W.running.eyebrow)}</p><h1 class="display">${esc(W.running.title)}</h1><p class="lead">${esc(lead)}</p></div>
            <div class="body"></div>
            <div class="acts"><p class="live" id="e-live" role="status"><i></i><span>${esc(W.running.waiting)}</span></p>${btn(S.action === "uninstall" ? W.keepPortal : S.action === "update" || S.action === "version" ? W.updateLater : W.notNow, "abandon", { ghost: true, focus: true })}</div>`,
          say: `${W.running.title}. ${lead}`,
        };
      }
      const why = W.failed[code] || e.message || "";
      return {
        kind: "hero",
        html: `<div class="head"><p class="eyebrow">${esc(whatFor())}</p><h1 class="display">${esc(W.failed.title)}</h1>
            <p class="lead">${esc(why)} ${esc(W.failed.still(S.installed?.version))}</p>
            </div>
          <div class="body">${code ? `<details class="details"><summary>${esc(W.notOpened.details)}</summary><p class="code">${esc(code)}${S.tries > 1 ? ` · ${esc(W.tries(S.tries))}` : ""}</p></details>` : ""}</div>
          <div class="acts">${btn(W.tryAgain, "retry", { primary: true, focus: true })}${btn(W.getHelp, "help", { ghost: true, icon: "out" })}</div>`,
        say: `${W.failed.title}. ${why}`,
      };
    },

    // Portal was opened and watched, and it got stuck, closed, or never finished starting
    notopened() {
      const o = S.opened || {};
      const T = W.notOpened;
      const v = S.installed?.version || S.done?.version || "";
      const lead = (T[o.state] || T.crashed)(o.doing);
      return {
        kind: "hero",
        html: `<div class="head"><p class="eyebrow">${esc(T.eyebrow(v))}</p><h1 class="display">${esc(T.title)}</h1>
            <p class="lead">${esc(W.sentences(lead, T.after))}</p></div>
          <div class="body">${o.code ? `<details class="details"><summary>${esc(T.details)}</summary><p class="code">${esc(T.code(o.code))}${o.state ? ` · ${esc(o.state)}` : ""}</p></details>` : ""}</div>
          <div class="acts">${btn(T.safe, "safe", { primary: true, focus: true })}${btn(W.tryAgain, "launch", { ghost: true })}${btn(W.getHelp, "help", { ghost: true, icon: "out" })}</div>`,
        say: `${T.title}. ${lead}`,
      };
    },
  };

  // ---- moving between screens ----
  let current = null;
  function go(name, { push = false, replace = false } = {}) {
    if (push && S.screen && S.screen !== name) S.stack.push(S.screen);
    if (replace) S.stack = [];
    S.screen = name;
    clearTimeout(S.countT);
    const def = screens[name]();
    const el = document.createElement("section");
    el.className = `view view--${def.kind} is-in${def.kindOne ? " view--one" : ""}`;
    el.innerHTML = def.html;
    el.dataset.screen = name;
    const old = current;
    if (old) {
      old.classList.remove("is-in");
      old.classList.add("is-out");
      old.setAttribute("aria-hidden", "true");
      old.inert = true;
      setTimeout(() => old.remove(), 90);
    }
    col.appendChild(el);
    current = el;
    const arrived = (e) => { if (e.target !== el) return; el.classList.remove("is-in"); el.removeEventListener("animationend", arrived); };
    el.addEventListener("animationend", arrived);
    def.after && def.after(el);
    fit(el);
    focusIn(el, def.focus);
    if (def.say) announce(def.say);
    portalFor(name);
    place();
  }
  // draw the current screen again where it stands, keeping focus, after new facts arrive
  function refresh() {
    if (!current || S.screen === "work" || S.opening) return;
    const name = S.screen;
    const active = document.activeElement;
    const key = active && current.contains(active) ? active.dataset.ver || active.dataset.act || active.dataset.opt : null;
    const scroll = current.querySelector(".vers")?.scrollTop;
    // a field being typed in keeps its text and caret through a redraw
    const typing = active && active.tagName === "INPUT" && current.contains(active) ? { id: active.id, v: active.value, a: active.selectionStart, b: active.selectionEnd } : null;
    const def = screens[name]();
    S.redrawing = true;
    current.innerHTML = def.html;
    S.redrawing = false;
    if (scroll != null && current.querySelector(".vers")) current.querySelector(".vers").scrollTop = scroll;
    def.after && def.after(current);
    fit(current);
    if (typing) {
      const f = current.querySelector("#" + typing.id);
      if (f) { f.value = typing.v; f.focus({ preventScroll: true }); f.setSelectionRange(typing.a, typing.b); }
    }
    if (key) {
      const again = current.querySelector(`[data-ver="${CSS.escape(key)}"], [data-act="${CSS.escape(key)}"], [data-opt="${CSS.escape(key)}"]`);
      if (again) again.focus({ preventScroll: true });
    }
  }
  function focusIn(el, sel) {
    let t = el.querySelector(sel || "[data-focus]:not([disabled])") || el.querySelector("button:not([disabled]), [tabindex='0']");
    // nothing to press (removing): the heading takes focus, so it never falls to the page
    if (!t && (t = el.querySelector("h1"))) t.tabIndex = -1;
    if (t) requestAnimationFrame(() => t.focus({ preventScroll: true }));
  }
  function announce(text) {
    say.textContent = "";
    setTimeout(() => (say.textContent = text), 30);
  }
  function back() {
    const to = S.stack.pop();
    if (to) go(to);
  }

  function portalFor(name) {
    if (name === "notopened") portal.set("dim"); // the install is fine: the swirl dims, the frame keeps its colour
    else if (name === "work") portal.set(S.action === "uninstall" ? "remove" : "work", S.pct / 100);
    else if (name === "done") portal.set(S.action === "uninstall" ? "out" : "done");
    else if (name === "error" && S.err && !["offline", "running", "space", "cancelled"].includes(S.err.code)) portal.set("work", 0);
    else if (name !== "error") portal.set("idle");
  }

  // ---- doing the work ----
  function begin(action) {
    S.action = action;
    if (action !== "uninstall") S.holdP = 0;
    S.tries = action === S.lastAction ? S.tries : 0;
    S.lastAction = action;
    S.pct = 0;
    S.phase = null;
    S.prog = null;
    S.speed = 0;
    S.dlSince = 0;
    S.slow = false;
    S.note = null;
    S.asking = false;
    S.startedAt = now();
    if (action === "install" || action === "version") S.target = S.chosen || S.latest;
    else if (action === "update") S.target = S.latest;
    else S.target = S.installed?.version;
    // on the modify screen the program is told first what the next start is for
    if (S.mode === "modify") post("option", { key: "mode", value: action === "repair" ? "repair" : action === "uninstall" ? "uninstall" : "update" });
    post("start", { action, version: S.target });
    go("work");
  }

  // where each phase sits in the whole: downloads are most of a fresh install, hashing most of a repair
  function span(phase) {
    const a = S.action;
    if (a === "uninstall") return { applying: [0, 1], done: [1, 1] }[phase] || [0, 0];
    if (a === "repair") return { resolving: [0, 0.02], scanning: [0.02, 0.55], downloading: [0.55, 0.88], verifying: [0.88, 0.93], applying: [0.93, 1], done: [1, 1] }[phase] || [0, 0];
    return { resolving: [0, 0.02], scanning: [0.02, 0.07], downloading: [0.07, 0.9], verifying: [0.9, 0.95], applying: [0.95, 1], done: [1, 1] }[phase] || [0, 0];
  }

  function onProgress(p) {
    const phase = String(p.phase || "").toLowerCase();
    const t = now();
    if (phase !== S.phase) {
      S.phase = phase;
      if (phase === "downloading") S.dlSince = t;
      // a file fetched again has checked out once the run moves past the download
      if (phase === "verifying" || phase === "applying") S.note = null;
      S.phaseChanged = true;
    }
    S.prog = p;
    const [a, b] = span(phase);
    const f = p.total > 0 ? Math.min(1, p.done / p.total) : 0;
    S.pct = Math.max(S.pct, (a + (b - a) * f) * 100);
    if (phase === "downloading" && p.bytesPerSecond > 0) {
      // a second's worth of smoothing, so the figure reads and does not flicker
      S.speed = S.speed ? S.speed + (p.bytesPerSecond - S.speed) * 0.08 : p.bytesPerSecond;
      const left = (p.total - p.done) / S.speed;
      S.slow = t - S.dlSince > 4000 && S.speed < 600 * 1024 && left > 45;
    }
    paintWork(false);
  }

  // The bar and the portal move with every message; the words change at most eight times a second.
  function paintWork(force) {
    const el = current;
    if (!el) return;
    const pct = S.pct;
    const drain = S.action === "uninstall";
    const pr = S.prog || {};
    const filesTotal = drain ? pr.filesTotal ?? (S.phase === "applying" ? pr.total : 0) ?? 0 : 0;
    const filesLeft = filesTotal ? Math.max(0, filesTotal - (pr.filesDone ?? pr.done ?? 0)) : S.plan?.remove ?? 0;
    const leftFrac = filesTotal ? filesLeft / filesTotal : 1 - pct / 100;
    // removing: the figure, the bar and the frame go down together (the frame keeps what holding took)
    // (from what holding took, so it moves from the first file on)
    const h = S.holdP || 0;
    portal.set(drain ? "remove" : "work", drain ? h + (1 - h) * (1 - leftFrac) : pct / 100);
    const meter = el.querySelector("#w-meter");
    if (meter && S.prog) {
      meter.classList.remove("is-unknown");
      meter.style.setProperty("--p", (drain ? leftFrac : pct / 100).toFixed(4));
      meter.setAttribute("aria-valuenow", Math.floor(pct));
    }
    const t = now();
    if (!force && !S.phaseChanged && t - (S.lastText || 0) < 125) return;
    S.lastText = t;
    const p = S.prog || {};
    const phase = S.phase || "resolving";
    const pctEl = el.querySelector("#w-pct");
    if (pctEl && drain) {
      // removing counts down what's left, in files; the bar and the frame drain with it
      pctEl.textContent = N(filesLeft);
      const unit = el.querySelector("#w-unit");
      if (unit) unit.textContent = W.filesLeftWord(filesLeft, filesTotal || S.plan?.remove || filesLeft);
    } else if (pctEl) pctEl.textContent = Math.floor(pct);
    let nowText, rate = "";
    if (phase === "downloading" && p.total) {
      nowText = `${W.phase.downloading} · ${W.ofBytes(bytes(p.done), bytes(p.total))}`;
      if (S.speed) rate = `${W.speed(bytes(S.speed))}${t - S.dlSince > 1500 ? " · " + timeLeft((p.total - p.done) / S.speed) : ""}`;
    } else if (phase === "scanning") {
      nowText = S.action === "repair" ? W.phase.scanningRepair : W.phase.scanning;
      if (p.total) rate = W.ofFiles(p.done, p.total);
    } else if (phase === "applying" && S.action === "uninstall") {
      nowText = W.phase.applyingRemove;
    }
    else nowText = W.phase[phase] || W.phase.resolving;
    const nowEl = el.querySelector("#w-now");
    if (nowEl && nowEl.textContent !== nowText) nowEl.textContent = nowText;
    const rateEl = el.querySelector("#w-rate");
    if (rateEl && rateEl.textContent !== rate) rateEl.textContent = rate;
    if (meter) meter.setAttribute("aria-valuetext", drain ? `${W.leftPct(Math.ceil(100 - pct))}, ${nowText}` : `${Math.floor(pct)}%, ${nowText}`);
    const planEl = el.querySelector("#w-plan");
    if (planEl) {
      const pl = S.plan;
      let txt = "";
      if (S.action === "uninstall") txt = W.planRemove;
      else if (pl && S.action === "repair") txt = phase === "scanning" || phase === "resolving" ? W.planRepair : W.planRepaired(pl.fetch, pl.keep);
      else if (pl && pl.from && pl.fetch === 0) txt = W.planNothing(pl.keep);
      else {
        // files counted as they arrive, once the download has begun
        const live = p.filesTotal > 0 && phase !== "resolving" && phase !== "scanning";
        const got = live ? Math.min(p.filesDone || 0, p.filesTotal) : 0;
        if (pl && pl.from) txt = live ? W.planChangedLive(got, p.filesTotal, pl.keep) : W.planChanged(pl.fetch, pl.keep);
        else if (live) txt = W.planFreshLive(got, p.filesTotal);
        else if (pl && pl.fetch) txt = W.planFresh(pl.fetch, bytes(pl.downloadBytes));
      }
      const html = txt ? icon(S.action === "uninstall" ? "trash" : S.action === "repair" ? "wrench" : pl && pl.from ? "skip" : "down") + `<span>${esc(txt)}</span>` : "";
      if (planEl.dataset.t !== txt) { planEl.innerHTML = html; planEl.dataset.t = txt; }
    }
    // a word to know while it works: a slow line, or a file being fetched again
    const noteEl = el.querySelector("#w-note");
    if (noteEl) {
      let want = "", key = "";
      if (S.asking) { key = "ask"; want = note("warn", "alert", W.stopAsk, stopSafe()); }
      else if (S.note) { key = "retry" + S.note.n; const r = W.retrying(S.note.n, 3); want = note("warn", "skip", r.head, r.body); }
      else if (S.slow && phase === "downloading") { key = "slow"; want = note("info", "info", W.slow.head, W.slow.body); }
      if (noteEl.dataset.k !== key) {
        noteEl.dataset.k = key;
        // with nothing to say, a quiet line about what isn't touched; a real note takes its place
        noteEl.innerHTML = want || `<p class="quiet">${esc(W.untouched[S.action] || "")}</p>`;
        if (want) { noteEl.firstChild.classList.add("is-in"); announce(noteEl.textContent); }
      }
    }
    // the last step can't be stopped part way
    const acts = el.querySelector("#w-acts");
    if (acts && phase === "applying" && acts.querySelector("[data-act=cancel], [data-act=stopyes]")) {
      if (S.asking) { S.asking = false; paintWork(true); }
      acts.innerHTML = `<span class="acts__say">${esc(W.waitingFinish)}</span>`;
    }
    if (S.phaseChanged) {
      S.phaseChanged = false;
      announce(nowText);
    }
  }

  function onDone(m) {
    // the contract calls a change of version "change"; the page's words know it as "version"
    const action = m.action === "change" ? "version" : m.action || S.action;
    S.done = Object.assign({ seconds: (now() - S.startedAt) / 1000 }, m, { action });
    S.pct = 100;
    if (m.version && action !== "uninstall") S.installed = { version: m.version, dir: S.installed?.dir || S.folder?.dir || S.defaults.dir };
    go("done", { replace: true });
    chime(action);
    // asked to open Portal when done: a moment to read it, then the hand-off
    if (S.opts.launchAfter && action === "install") {
      openingLine();
      setTimeout(() => launch(false), root.dataset.motion === "reduce" ? 900 : 1500);
    }
  }

  function onError(e) {
    S.err = e;
    const working = S.screen === "work";
    if (e.code === "cancelled") {
      if (S.closeAfter) return post("close");
      const to = S.stack.pop() || (S.installed ? "update" : "welcome");
      go(to);
      announce(W.stopped);
      return;
    }
    // a check that failed: fetch it again from where it stopped, three times, then say so
    if (working && e.retry && e.code !== "offline" && e.code !== "running" && S.tries < 3) {
      S.tries++;
      S.note = { n: S.tries + 0 };
      paintWork(true);
      setTimeout(() => {
        if (S.screen !== "work") return;
        post("start", { action: S.action, version: S.target });
      }, 1800);
      return;
    }
    if (working) S.resume = S.action;
    if (S.screen !== "error" || S.err?.code !== e.code) {
      if (S.screen !== "error" && S.screen !== "work" && S.screen !== "checking") S.stack.push(S.screen);
      go("error");
    } else refresh();
  }

  // offline: try again on its own, waiting a little longer each time
  function countdown() {
    let n = Math.min(30, 5 * 2 ** Math.min(3, S.offlineTries || 0));
    const span = $("#e-count");
    const tick = () => {
      if (S.screen !== "error") return;
      if (n <= 0) return retry();
      if (span) span.textContent = W.retryIn(n);
      n--;
      S.countT = setTimeout(tick, 1000);
    };
    tick();
  }

  function retry() {
    clearTimeout(S.countT);
    const code = S.err?.code;
    if (code === "offline") S.offlineTries = (S.offlineTries || 0) + 1;
    const span = $("#e-count");
    if (span) span.textContent = W.retryNow;
    if (S.resume) {
      const a = S.resume;
      S.resume = null;
      S.tries = 0;
      return begin(a);
    }
    // the list of versions never came: ask again, and the answer moves us on
    S.relError = null;
    post("releases", { prereleases: S.prereleases });
    if (code !== "offline") back();
  }

  // Opening Portal is a hand-off: the portal opens, the buttons give way to a live line, and the window
  // closes the moment the program says Portal is up. If Portal gets stuck or closes, the page says so.
  function openingLine() {
    const acts = current && current.querySelector(".acts");
    if (!acts || acts.querySelector("#o-live")) return;
    acts.querySelectorAll("button").forEach((b) => (b.hidden = true));
    acts.insertAdjacentHTML("beforeend", `<p class="live" id="o-live" role="status"><i></i><span>${esc(W.opening)}</span></p>`);
    announce(W.openingSay);
  }
  function launch(safe) {
    S.opening = { at: now() };
    post("launch", safe ? { safeMode: true } : undefined);
    portal.set("open");
    openingLine();
  }
  // Portal's start, after the page's own Open Portal, or from PortalUpdate.exe (the program started with
  // --not-opened sends this right after hello): a problem goes straight to "Portal didn't open", unless work
  // is under way.
  function onOpened(m) {
    const state = String(m.state || "").toLowerCase();
    if (!S.opening) {
      if (state === "open" || !state || S.screen === "work") return;
      S.opened = { state, doing: m.doing || "", code: m.code || "" };
      return go("notopened", { replace: true });
    }
    const at = S.opening.at;
    S.opening = null;
    if (state === "open") {
      // let the opening finish before the window goes
      const wait = root.dataset.motion === "reduce" ? 0 : Math.max(0, 820 - (now() - at));
      return setTimeout(() => post("close"), wait);
    }
    S.opened = { state, doing: m.doing || "", code: m.code || "" };
    go("notopened", { replace: true });
  }

  // one soft sound, once, when the work is done: only in front, and never with Windows sounds off
  let sound = null;
  function chime(action) {
    if (action === "uninstall" || S.system.sounds === false || !document.hasFocus()) return;
    try {
      sound = sound || new Audio("sound/done.mp3");
      sound.volume = 0.35;
      sound.currentTime = 0;
      sound.play().catch(() => {});
    } catch (e) { /* no audio device: silence is fine */ }
  }

  // ---- Hold to remove: a press held for 1.2 s. A screen reader's click arms it; a second click removes. ----
  function holdButton(b, fire) {
    if (!b) return;
    const MS = 1200;
    let start = 0, raf = 0, v = 0, from = 0, held = false, armedT = 0, guard = now() + 500;
    // while held, the button fills and the portal's frame begins to drain with it
    const setV = (x) => { v = x; b.style.setProperty("--hold", x.toFixed(3)); if (S.screen === "uninstall") { portal.set(x > 0 ? "hold" : "idle", x / 4); S.holdP = x >= 1 ? 0.25 : 0; } };
    const loop = () => {
      const t = now();
      if (held) {
        setV(Math.min(1, from + (t - start) / MS));
        if (v >= 1) { held = false; cancelAnimationFrame(raf); fire(); return; }
      } else {
        setV(Math.max(0, from - (t - start) / 200));
        if (v <= 0) return;
      }
      raf = requestAnimationFrame(loop);
    };
    const down = () => {
      if (held || now() < guard) return;
      held = true; from = v; start = now();
      cancelAnimationFrame(raf); raf = requestAnimationFrame(loop);
    };
    const up = () => {
      if (!held) return;
      held = false; from = v; start = now();
      cancelAnimationFrame(raf); raf = requestAnimationFrame(loop);
    };
    let pressed = 0;
    b.addEventListener("pointerdown", (e) => { if (e.button === 0) { pressed = now(); b.setPointerCapture(e.pointerId); down(); } });
    b.addEventListener("pointerup", up);
    b.addEventListener("pointercancel", up);
    b.addEventListener("lostpointercapture", up);
    b.addEventListener("keydown", (e) => {
      if (e.key === " " || e.key === "Enter") { e.preventDefault(); pressed = now(); if (!e.repeat) down(); }
    });
    b.addEventListener("keyup", (e) => { if (e.key === " " || e.key === "Enter") { e.preventDefault(); up(); } });
    b.addEventListener("click", (e) => {
      e.stopPropagation();
      // a click with no press behind it comes from assistive technology: arm, and ask once more
      if (now() - pressed < 1500 && pressed) return;
      if (b.classList.contains("is-armed")) return fire();
      b.classList.add("is-armed");
      b.textContent = W.holdAgain;
      b.dataset.label = W.holdAgain;
      announce(W.holdAgainSay);
      clearTimeout(armedT);
      armedT = setTimeout(() => { b.classList.remove("is-armed"); b.textContent = W.holdRemove; b.dataset.label = W.holdRemove; }, 6000);
    });
  }

  document.addEventListener("click", (e) => {
    const b = e.target.closest("[data-scroll]");
    if (!b) return;
    const box = b.closest(".body")?.querySelector(".vers, .rows");
    if (box) box.scrollBy({ top: (b.dataset.scroll === "up" ? -1 : 1) * box.clientHeight * 0.8, behavior: root.dataset.motion === "reduce" ? "auto" : "smooth" });
  });

  // ---- what the person does ----
  function act(name, el) {
    switch (name) {
      case "minimize": return post("minimize");
      case "close":
        if (S.screen === "work") {
          // removing, and the last step of any work, can't be stopped part way: the window stays until done
          if (S.action === "uninstall" || S.phase === "applying") return;
          S.closeAfter = true;
          return askStop();
        }
        return post("close");
      case "install": return begin(S.installed && S.chosen && S.chosen !== S.installed.version ? "version" : "install");
      case "options": return go("options", { push: true });
      case "versions": S.pick = null; return go("versions", { push: true });
      case "back": return back();
      case "browse": return post("browse");
      case "prereleases":
        S.prereleases = !S.prereleases;
        post("releases", { prereleases: S.prereleases });
        post("option", { key: "prereleases", value: S.prereleases });
        return refresh();
      case "use": {
        const v = S.pick || S.chosen;
        if (!v) return;
        if (S.installed && S.stack.includes("modify")) {
          S.chosen = v;
          post("choose", { version: v });
          return begin("version");
        }
        S.chosen = v;
        S.plan = null;
        post("choose", { version: v });
        return back();
      }
      case "update": return begin("update");
      case "modify": return go("modify", { push: true });
      case "repair": return begin("repair");
      case "remove": return go("uninstall", { push: true });
      case "keep": return S.stack.length ? back() : post("close");
      case "launch": return launch(false);
      case "safe": return launch(true);
      case "notes": {
        // The release's own page, as the data gives it (the frozen exe never builds a tag's address itself); the
        // help page only when the data has none.
        const r = (S.releases || []).find((x) => x.version === S.latest);
        return post("open", { url: (r && r.page) || "https://portallauncher.com/help" });
      }
      case "help": return post("open", { url: "https://portallauncher.com/help" });
      case "privacy": return post("open", { url: "https://portallauncher.com/privacy#statistics" });
      case "retry": return retry();
      case "abandon":
        post("cancel");
        S.resume = null;
        return go(S.stack.pop() || (S.installed ? "update" : "welcome"));
      case "cancel": S.closeAfter = false; return askStop();
      case "stopyes":
        post("cancel");
        return;
      case "stopno": {
        S.closeAfter = false;
        S.asking = false;
        paintWork(true);
        const acts = $("#w-acts");
        if (acts) { acts.innerHTML = btn(W.cancel, "cancel", { ghost: true }); acts.querySelector("button").focus(); }
        return;
      }
    }
  }

  function stopSafe() {
    const a = S.action;
    return a === "install" ? W.stopSafe.install : W.stopSafe[a] ? W.stopSafe[a](S.installed?.version || "") : "";
  }
  // the question takes the note's place above the buttons, so nothing moves
  function askStop() {
    const acts = $("#w-acts");
    if (!acts || S.phase === "applying") return;
    S.asking = true;
    acts.innerHTML = `${btn(W.keepGoing, "stopno", { primary: true })}${btn(W.stop, "stopyes", { ghost: true })}`;
    paintWork(true);
    acts.querySelector("button").focus();
  }

  // Choosing a version changes the rows' marks, the note and the button, and nothing else, so a screen
  // reader keeps its place in the list.
  function pick(v) {
    S.pick = v;
    const box = current && current.querySelector(".vers");
    if (!box) return refresh();
    box.querySelectorAll(".ver").forEach((r) => {
      const on = r.dataset.ver === v;
      r.setAttribute("aria-checked", String(on));
      r.tabIndex = on ? 0 : -1;
    });
    const tmp = document.createElement("div");
    tmp.innerHTML = screens.versions().html;
    current.querySelector(".body > .note")?.remove();
    const n = tmp.querySelector(".body > .note");
    if (n) current.querySelector(".body").appendChild(n);
    current.querySelector(".acts").innerHTML = tmp.querySelector(".acts").innerHTML;
    fitNotes(current);
    fitList(current);
    fitActs(current);
  }

  function toggleOpt(key) {
    S.opts[key] = !S.opts[key];
    post("option", { key, value: S.opts[key] });
    const sw = current.querySelectorAll(`[data-opt="${key}"]`);
    sw.forEach((s) => s.setAttribute("aria-checked", String(S.opts[key])));
    // the line under the switch says what the choice means, so it changes with it (the link stays)
    if (key === "statistics") {
      const d = current.querySelector("#d-stats");
      if (d && d.firstChild && d.firstChild.nodeType === 3) d.firstChild.textContent = `${S.opts.statistics ? W.statisticsOn : W.statisticsOff} `;
    }
  }

  document.addEventListener("click", (e) => {
    const t = e.target.closest("[data-act], [data-opt], [data-ver], [data-tap]");
    if (!t || t.disabled) return;
    if (t.dataset.act) return act(t.dataset.act, t);
    if (t.dataset.opt) return toggleOpt(t.dataset.opt);
    if (t.dataset.tap) return toggleOpt(t.dataset.tap);
    if (t.dataset.ver) pick(t.dataset.ver);
  });

  // focus rings show once the keyboard is in use, and go when the pointer is
  addEventListener("keydown", (e) => { if (e.key === "Tab" || e.key.startsWith("Arrow") || e.key === " " || e.key === "Enter") root.classList.add("kb"); }, true);
  addEventListener("pointerdown", () => root.classList.remove("kb"), true);

  document.addEventListener("keydown", (e) => {
    if (e.key === "Escape") {
      if (S.screen === "work") return;
      if (S.stack.length) { e.preventDefault(); back(); }
      return;
    }
    // arrows move through a list of choices
    const t = document.activeElement;
    if (!t || !["ArrowDown", "ArrowUp", "Home", "End"].includes(e.key)) return;
    const group = t.closest("[role=radiogroup], .choices");
    if (!group) return;
    const items = [...group.querySelectorAll("[role=radio], .choice")];
    let i = items.indexOf(t);
    if (i < 0) return;
    e.preventDefault();
    i = e.key === "Home" ? 0 : e.key === "End" ? items.length - 1 : Math.max(0, Math.min(items.length - 1, i + (e.key === "ArrowDown" ? 1 : -1)));
    if (t.getAttribute("role") === "radio") { pick(items[i].dataset.ver); items[i].focus({ preventScroll: true }); }
    else items[i].focus();
  });

  // the title bar drags the window (the program does the moving)
  document.getElementById("drag").addEventListener("pointerdown", (e) => {
    if (e.button === 0) post("drag");
  });

  // ---- what the program says ----
  function onMessage(m) {
    if (typeof m === "string") { try { m = JSON.parse(m); } catch (e) { return; } }
    if (!m || !m.type) return;
    switch (m.type) {
      case "hello": return onHello(m);
      case "releases": {
        S.releases = (m.list || []).slice().sort((a, b) => cmp(b.version, a.version));
        S.latest = m.latest || S.releases.find((r) => !r.prerelease)?.version || null;
        S.relError = null;
        if (!S.chosen) S.chosen = S.latest;
        if (S.screen === "error" && S.err?.code === "offline" && !S.resume) { S.err = null; return route(); }
        if (S.screen === "checking") return route();
        if ((S.mode === "install" || S.screen === "update" || S.screen === "modify") && S.latest && !S.planAsked) {
          S.planAsked = true;
          post("choose", { version: S.installed && S.chosen === S.installed.version && S.latest ? S.latest : S.chosen });
        }
        return refresh();
      }
      case "plan": S.plan = m; return S.screen === "work" ? paintWork(true) : refresh();
      case "folder":
        S.folder = m;
        if (S.screen === "error" && S.err?.code === "space" && m.ok !== false) { S.err = null; return back(); }
        return refresh();
      case "progress": if (S.screen === "work") onProgress(m); return;
      case "system":
        applySystem(m);
        place();
        refresh();
        return current && fit(current);
      case "opened": return onOpened(m);
      case "closing": return act("close");
      case "done": return onDone(m);
      case "error":
        if (S.screen === "checking" || (!S.releases && (S.screen === "welcome" || S.screen === "versions"))) S.relError = m;
        return onError(m);
      case "running": {
        S.running = !!m.running;
        if (S.screen === "error" && S.err?.code === "running" && !S.running) {
          const live = $("#e-live");
          if (live) { live.classList.add("is-good"); live.querySelector("span").textContent = W.running.closed; }
          announce(W.running.closed);
          setTimeout(() => { if (S.screen === "error") { const a = S.resume; S.resume = null; begin(a || S.action); } }, 700);
        } else refresh();
        return;
      }
    }
  }

  function onHello(m) {
    S.mode = m.mode || "install";
    S.installed = m.installed || null;
    S.defaults = m.defaults || {};
    S.running = !!m.running;
    S.opts = {
      autoUpdate: S.defaults.autoUpdate !== false,
      desktopShortcut: S.defaults.desktopShortcut !== false,
      startMenu: S.defaults.startMenu !== false,
      launchAfter: !!S.defaults.launchAfter,
      statistics: S.defaults.statistics !== false,
    };
    S.folder = m.folder || S.folder;
    applySystem(m.system || {});
    if (S.mode === "uninstall") return go("uninstall", { replace: true });
    if (S.mode === "repair") { go("blank"); return begin("repair"); }
    post("releases", { prereleases: false });
    route();
  }

  // the first screen for the mode, once the program has said enough
  function route() {
    const m = S.mode;
    if (m === "modify") return go("modify", { replace: true });
    if (m === "install" && !S.installed) return go("welcome", { replace: true });
    if (!S.releases) return go("checking", { replace: true });
    if (S.latest && cmp(S.latest, S.installed.version) > 0) {
      if (!S.planAsked) { S.planAsked = true; post("choose", { version: S.latest }); }
      return go("update", { replace: true });
    }
    return go("current", { replace: true });
  }

  // ---- start ----
  function connect(b) {
    bridge = b;
    b.addEventListener("message", (e) => onMessage(e.data));
    applySystem({});
    place();
    // the live portal comes once the page has painted; the still is there until then
    setTimeout(() => portal.start(), 30);
    post("ready");
  }

  if (window.chrome && window.chrome.webview) connect(window.chrome.webview);
  else {
    // a normal browser: the stand-in host plays the program (dev/host.js)
    const s = document.createElement("script");
    s.src = "dev/host.js";
    s.onload = () => connect(window.chrome.webview);
    document.head.appendChild(s);
  }

  window.__portalInstaller = { S, go, place, begin, portal };
})();
