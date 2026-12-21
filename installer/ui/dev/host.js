// The stand-in host: plays PortalLauncherInstaller.exe in a normal browser, so the page can be built and
// reviewed without the program. It answers the bridge as tools/dev/INSTALLER.md says, with a fake engine
// behind it, and puts a picker beside the window that starts any scenario at any screen.
//
//   index.html?s=update&at=work&freeze=42&theme=light&motion=reduce&contrast=more&accent=3d8fe0&size=640x440
//   &bare=1 drops the picker and the frame: the page fills the browser as it fills the real window.
//   &data=long|short swaps in much longer or shorter versions, notes, folders and words, to check the page
//   holds up with whatever the releases bring (the installer is one file for years).
//   &shot=1 (dev/shots.py) makes every arrival, transition and portal change land at once: headless Edge's
//   virtual clock can stall an animation part-way, which would capture a half-faded screen, a bar behind its
//   figure or a frame still draining. Time itself runs (the swirl turns). It also marks a list that holds more
//   than it shows without saying so, for dev/shots.py to fail on.
//   The picker's Look, Motion, Contrast and Accent send a live `system` message, as the program does.
//
// Never shipped behaviour: the program does not load this file.
"use strict";

(function () {
  const q = new URLSearchParams(location.search);
  const P = {
    s: q.get("s") || "install",
    at: q.get("at") || "",
    freeze: q.has("freeze") ? Number(q.get("freeze")) / 100 : null,
    theme: q.get("theme") || (matchMedia("(prefers-color-scheme: light)").matches ? "light" : "dark"),
    motion: q.get("motion") || "full",
    contrast: q.get("contrast") || "",
    accent: q.get("accent") || "",
    size: q.get("size") || "",
    bare: q.get("bare") === "1",
    data: q.get("data") || "",
    lang: q.get("lang") || "",
    shot: q.get("shot") === "1",
    // &statistics=off: a PC where play statistics were turned off before (the switch starts off)
    statistics: q.get("statistics") || "",
  };
  const MB = 1024 * 1024;

  // ---- the fake releases ----
  const RELEASES = [
    { version: "2.2.0", published: "2026-12-20T12:00:00Z", prerelease: false, notes: "## What's new\n- Updates fetch only the files that changed, so most take a few seconds.\n- A new installer that installs, updates, changes version, repairs and removes Portal.\n- One **Update automatically** switch, the same in Settings and in the installer.\n- Pick any version from the installer, and come back to the newest in one press.\n- Faster start on machines with many instances.\n- Fixed a crash when a modpack's icon was missing." },
    { version: "2.2.0-beta.2", published: "2026-12-14T16:00:00Z", prerelease: true, notes: "- Trying out updates that fetch only what changed.\n- The installer's new window, for testing." },
    { version: "2.1.1", published: "2026-12-12T10:00:00Z", prerelease: false, notes: "- A copy from an older Portal or Prism Launcher picks up where it stopped and checks for space first.\n- The installer clears an old entry whose files are gone." },
    { version: "2.1.0", published: "2026-12-02T10:00:00Z", prerelease: false, notes: "- Play stats: hours, sessions and streaks for every instance.\n- Friends can see what you're playing, if you let them." },
    { version: "2.0.2", published: "2026-11-18T10:00:00Z", prerelease: false, notes: "- Fixed sign-in on machines with a proxy.\n- Faster search in Discover." },
    { version: "2.0.1", published: "2026-11-09T10:00:00Z", prerelease: false, notes: "- Fixed the window remembering its place on a second screen." },
    { version: "2.0.0", published: "2026-10-28T10:00:00Z", prerelease: false, notes: "- Portal 2: a new home, a library with covers, and setup that takes a minute." },
    { version: "1.4.0", published: "2026-09-30T10:00:00Z", prerelease: false, notes: "- The last of the first Portal." },
  ];

  // much longer and much shorter than today, for &data=long|short
  if (P.data === "long") {
    RELEASES.unshift({ version: "12.10.0-beta.14", published: "2031-03-09T12:00:00Z", prerelease: true, notes: "- " + "An unusually long first point in the notes, going on about a feature in more words than anyone needs, with a [link](https://example.com) and **bold** in it. ".repeat(3) + "\n- A second point.\n- A third." });
    RELEASES.unshift({ version: "12.10.0", published: "2031-03-14T12:00:00Z", prerelease: false, notes: Array.from({ length: 40 }, (_, i) => `- Point ${i + 1}: ${"something changed, and here is what and why. ".repeat(1 + (i % 3))}`).join("\n") });
    for (let i = 0; i < 30; i++) RELEASES.push({ version: `1.${3 - Math.floor(i / 10)}.${9 - (i % 10)}`, published: `2025-0${1 + (i % 9)}-1${i % 9}T10:00:00Z`, prerelease: false, notes: "" });
  }
  if (P.data === "short") RELEASES.splice(1, RELEASES.length - 1), (RELEASES[0].notes = "");
  const DIR = P.data === "long"
    ? "D:\\Games and other things\\Launchers for Minecraft, the ones I actually use\\Portal Launcher (the new one)\\PortalLauncher"
    : P.data === "short" ? "D:\\Portal" : "C:\\Users\\Alex\\AppData\\Local\\Programs\\PortalLauncher";
  const LATEST = P.data === "long" ? "12.10.0" : "2.2.0";
  const OLD = P.data === "long" ? "1.3.9" : "2.1.1";
  const SC = {
    install:            { group: "Install", label: "Fresh install", mode: "install" },
    "install-slow":     { group: "Install", label: "Slow line", mode: "install", speed: 170 * 1024 },
    "install-offline":  { group: "Install", label: "No internet", mode: "install", offline: 2 },
    "install-space":    { group: "Install", label: "Not enough space", mode: "install", space: true },
    "install-checksum": { group: "Install", label: "A check fails, then passes", mode: "install", checksum: 1 },
    "install-fail":     { group: "Install", label: "A check keeps failing", mode: "install", checksum: 99 },
    update:             { group: "Update", label: "Update ready", mode: "update", installed: "2.1.1" },
    "update-running":   { group: "Update", label: "Update with Portal open", mode: "update", installed: "2.1.1", running: true },
    current:            { group: "Update", label: "Already up to date", mode: "update", installed: "2.2.0" },
    modify:             { group: "Manage", label: "Modify", mode: "modify", installed: "2.1.1" },
    "modify-newest":    { group: "Manage", label: "Modify, on the newest", mode: "modify", installed: "2.2.0" },
    repair:             { group: "Manage", label: "Repair", mode: "repair", installed: "2.1.1", broken: 2 },
    "repair-clean":     { group: "Manage", label: "Repair, nothing broken", mode: "repair", installed: "2.1.1", broken: 0 },
    uninstall:          { group: "Manage", label: "Remove", mode: "uninstall", installed: "2.2.0" },
    "uninstall-running":{ group: "Manage", label: "Remove with Portal open", mode: "uninstall", installed: "2.2.0", running: true },
    "open-stuck":       { group: "Opening", label: "Portal gets stuck starting", mode: "update", installed: "2.2.0", opened: { state: "stuck", doing: "loading your instances", code: "0x000005B4" } },
    "open-crashed":     { group: "Opening", label: "Portal closes while starting", mode: "update", installed: "2.2.0", opened: { state: "crashed", doing: "starting Java", code: "0xC0000005" } },
    "open-slow":        { group: "Opening", label: "Portal still starting after a minute", mode: "update", installed: "2.2.0", opened: { state: "starting", doing: "", code: "" } },
  };
  if (P.data === "long") for (const k in SC) SC[k].installed = SC[k].installed === "2.2.0" ? LATEST : SC[k].installed === "2.1.1" ? OLD : SC[k].installed;
  // Jumps for review: a scenario plus the presses that reach a screen, and where progress holds still.
  const JUMPS = [
    ["Install", [
      ["Welcome", { s: "install" }],
      ["Options", { s: "install", at: "options" }],
      ["Choose a version", { s: "install", at: "versions" }],
      ["An older version", { s: "install", at: "versions-old" }],
      ["A pre-release", { s: "install", at: "versions-pre" }],
      ["Installing", { s: "install", at: "work", freeze: 42 }],
      ["Slow line", { s: "install-slow", at: "work", freeze: 18 }],
      ["A check retries", { s: "install-checksum", at: "work", freeze: 70 }],
      ["Stop?", { s: "install", at: "stop", freeze: 30 }],
      ["Ready", { s: "install", at: "done" }],
      ["Opens Portal when done", { s: "install", at: "done-launch" }],
    ]],
    ["Update", [
      ["Update ready", { s: "update" }],
      ["Updating", { s: "update", at: "work", freeze: 64 }],
      ["Updated", { s: "update", at: "done" }],
      ["Already up to date", { s: "current" }],
      ["Close Portal", { s: "update-running", at: "work" }],
    ]],
    ["Manage", [
      ["Modify", { s: "modify" }],
      ["Change version", { s: "modify", at: "versions-old" }],
      ["Changed version", { s: "modify", at: "version-done" }],
      ["Repairing", { s: "repair", freeze: 30 }],
      ["Repaired", { s: "repair" }],
      ["All good", { s: "repair-clean" }],
      ["Remove?", { s: "uninstall" }],
      ["Removing", { s: "uninstall", at: "work", freeze: 55 }],
      ["Removed", { s: "uninstall", at: "done" }],
      ["Remove, Portal open", { s: "uninstall-running", at: "work" }],
    ]],
    ["Errors", [
      ["No internet", { s: "install-offline", at: "offline" }],
      ["Not enough space", { s: "install-space", at: "work" }],
      ["A check keeps failing", { s: "install-fail", at: "work" }],
    ]],
    ["Opening Portal", [
      ["Opening", { s: "current", at: "launch-hold" }],
      ["Stuck", { s: "open-stuck", at: "launch" }],
      ["Closed while starting", { s: "open-crashed", at: "launch" }],
      ["Still starting", { s: "open-slow", at: "launch" }],
    ]],
    ["Content", [
      ["Long: update", { s: "update", data: "long" }],
      ["Long: versions", { s: "install", at: "versions", data: "long" }],
      ["Long: options", { s: "install", at: "options", data: "long" }],
      ["Long: modify", { s: "modify", data: "long" }],
      ["Long: didn't open", { s: "open-stuck", at: "launch", data: "long" }],
      ["Short: update", { s: "update", data: "short" }],
      ["Short: versions", { s: "install", at: "versions", data: "short" }],
    ]],
  ];

  // headless review shots draw the live portal in software
  if (q.get("gl") === "soft" && window.Portal) window.Portal.software = true;
  const sc = SC[P.s] || SC.install;
  const state = {
    running: !!sc.running,
    offline: sc.offline || 0,
    checksum: sc.checksum || 0,
    staged: false,
    stageFrac: 0,
    run: null,
    folder: sc.space
      ? { dir: DIR, freeBytes: 61 * MB, ok: false, why: "Not enough space on C:. Portal needs 365 MB and 61 MB is free." }
      : { dir: DIR, freeBytes: 48.2 * 1024 * MB, ok: true, why: "" },
    plan: null,
  };

  // ---- the bridge ----
  const listeners = [];
  const toPage = (m) => setTimeout(() => listeners.forEach((f) => f({ data: JSON.parse(JSON.stringify(m)) })), 0);
  window.chrome = window.chrome || {};
  window.chrome.webview = {
    postMessage: (m) => { log("→ " + (m.type + (m.action ? " " + m.action : m.version ? " " + m.version : m.key ? ` ${m.key}=${m.value}` : ""))); fromPage(m); },
    addEventListener: (t, f) => t === "message" && listeners.push(f),
    removeEventListener: () => {},
  };

  const system = () => ({ theme: P.theme, accent: P.accent ? "#" + P.accent : "#b46cff", reducedMotion: P.motion === "reduce", highContrast: P.contrast === "more", scale: devicePixelRatio, lang: "en-US", sounds: true });
  // &lang=de: German-length words on the buttons, to see rows of actions hold up in longer languages
  function longWords() {
    const W = window.WORDS;
    if (P.lang !== "de" || !W) return;
    Object.assign(W, { tryAgain: "Erneut versuchen", getHelp: "Hilfe anfordern", cancel: "Abbrechen", back: "Zurück", close: "Schließen", openPortal: "Portal öffnen", otherOptions: "Weitere Optionen", install: "Portal installieren", options: "Optionen" });
    // Options, row by row: German runs about a third longer than English, so the rows have to hold it
    Object.assign(W, {
      optionsTitle: "Optionen", version: "Version", versionNewest: (v) => `${v}, die neueste`, change: "Ändern", folder: "Ordner",
      folderFree: (free, need) => (need ? `${free} frei · Portal braucht ${need}` : `${free} frei`),
      autoUpdate: "Automatisch aktualisieren", autoUpdateOn: "Neue Versionen kommen, wenn du Portal schließt.",
      desktopShortcut: "Verknüpfung auf dem Desktop", startMenuShortcut: "Verknüpfung im Startmenü", launchAfter: "Portal danach öffnen",
      statistics: "Spielstatistiken", statisticsOn: "Mit deinem Portal-Konto gespeichert: wann und was du spielst, nie Chat, Seeds oder Weltnamen.",
      welcomeStats: "Mit einem Portal-Konto speichert der Launcher Spielstatistiken für deinen Jahresrückblick. Du kannst sie unter Optionen abschalten.",
      whatsSent: "Was gesendet wird",
    });
    W.notOpened.safe = "Im abgesicherten Modus öffnen";
  }
  function hello() {
    longWords();
    toPage({
      type: "hello",
      mode: sc.mode,
      installed: sc.installed ? { version: sc.installed, dir: DIR } : null,
      defaults: { dir: DIR, autoUpdate: true, desktopShortcut: true, startMenu: true, launchAfter: P.at === "done-launch", statistics: P.statistics !== "off" },
      system: system(),
      running: state.running,
    });
    if (sc.mode === "install") setTimeout(() => toPage(Object.assign({ type: "folder" }, state.folder)), 120);
    // &at=not-opened: started by PortalUpdate.exe with --not-opened, so "opened" follows hello at once
    if (P.at === "not-opened" && sc.opened) toPage(Object.assign({ type: "opened" }, sc.opened));
  }

  function planFor(to, repair) {
    const from = sc.installed || "";
    if (sc.mode === "uninstall") return { from, to: from, downloadBytes: 0, installBytes: 0, fetch: 0, keep: 0, remove: 415, repair: false };
    if (repair) return { from, to: from, downloadBytes: sc.broken ? 1.3 * MB : 0, installBytes: 365 * MB, fetch: sc.broken, keep: 415 - sc.broken, remove: 0, repair: true };
    if (!from) return { from: "", to, downloadBytes: 152019153, installBytes: 365 * MB, fetch: 415, keep: 0, remove: 0, repair: false };
    if (from === to) return { from, to, downloadBytes: 0, installBytes: 365 * MB, fetch: 0, keep: 415, remove: 0, repair: false };
    const n = Math.abs(RELEASES.findIndex((r) => r.version === to) - RELEASES.findIndex((r) => r.version === from));
    const fetch = to === "2.2.0" && from === "2.1.1" ? 14 : 9 + n * 7;
    return { from, to, downloadBytes: fetch * 0.46 * MB, installBytes: 365 * MB, fetch, keep: 415 - fetch, remove: 1, repair: false };
  }

  function fromPage(m) {
    switch (m.type) {
      case "ready": return setTimeout(hello, 10);
      case "releases":
        return setTimeout(() => {
          if (state.offline > 0) {
            if (P.at !== "offline") state.offline--;
            return toPage({ type: "error", code: "offline", message: "No internet connection.", retry: true });
          }
          const list = RELEASES.filter((r) => m.prereleases || !r.prerelease);
          toPage({ type: "releases", list, latest: LATEST });
        }, 260);
      case "choose":
        state.plan = planFor(m.version, false);
        return setTimeout(() => toPage(Object.assign({ type: "plan" }, state.plan)), 140);
      case "option":
        // a folder typed by hand: answer as for one chosen with browse
        if (m.key === "dir") {
          const ok = /^[a-z]:\\/i.test(m.value) && !/[<>"|?*]/.test(m.value.slice(2));
          state.folder = ok ? { dir: m.value, freeBytes: (m.value[0].toUpperCase() === "C" ? 48.2 : 912) * 1024 * MB, ok: true, why: "" } : { dir: m.value, freeBytes: 0, ok: false, why: "That isn't a folder Portal can use. Start with a drive, like D:\\Games\\Portal." };
          return setTimeout(() => toPage(Object.assign({ type: "folder" }, state.folder)), 220);
        }
        if (m.key === "mode") toast("mode " + m.value);
        return;
      case "browse":
        return setTimeout(() => {
          state.folder = { dir: "D:\\Games\\Portal", freeBytes: 412 * 1024 * MB, ok: true, why: "" };
          toPage(Object.assign({ type: "folder" }, state.folder));
        }, 500);
      case "start": return startRun(m);
      case "cancel":
        if (state.run) { clearInterval(state.run.timer); state.run = null; }
        return toPage({ type: "error", code: "cancelled", message: "Stopped.", retry: false });
      case "launch":
        toast(m.safeMode ? "launch --safe-mode" : "launch");
        // the program watches Portal start; the stand-in answers sooner than the real minute
        if (P.at === "launch-hold") return;
        return setTimeout(() => toPage(sc.opened && !m.safeMode ? Object.assign({ type: "opened" }, sc.opened) : { type: "opened", state: "open", doing: "", code: "" }), sc.opened && !m.safeMode ? 2600 : 1400);
      case "close": {
        // the real window goes; the stand-in dims it so the moment is visible
        const w = document.querySelector(".win");
        if (w) { w.style.transition = "opacity .3s"; w.style.opacity = ".18"; w.style.pointerEvents = "none"; }
        return toast("close: the window is gone (reload to start again)");
      }
      case "minimize": case "drag": case "open":
        return toast(m.type === "open" ? "open " + m.url : m.type);
    }
  }

  // ---- the fake engine: phases at 30 messages a second ----
  function startRun(m) {
    if (state.run) clearInterval(state.run.timer);
    const action = m.action;
    if (sc.space && state.folder.ok === false) {
      return setTimeout(() => toPage({ type: "error", code: "space", message: "Not enough space.", retry: false }), 300);
    }
    const repair = action === "repair";
    let plan;
    if (action === "uninstall") plan = planFor("", false);
    else plan = repair ? planFor("", true) : state.plan && state.plan.to === m.version ? state.plan : planFor(m.version || LATEST, false);
    state.plan = plan;
    toPage(Object.assign({ type: "plan" }, plan));

    const speed = sc.speed || 26 * MB;
    const phases = [];
    if (action === "uninstall") phases.push(["Applying", 2200, 415]);
    else {
      if (!state.staged) {
        // a run picked up again goes straight back to its download
        if (!state.stageFrac) {
          phases.push(["Resolving", 350, 1]);
          phases.push(["Scanning", repair ? 1700 : 450, plan.fetch + plan.keep || 415]);
        }
        if (plan.downloadBytes) phases.push(["Downloading", (plan.downloadBytes / speed) * 1000, plan.downloadBytes]);
        if (plan.fetch) phases.push(["Verifying", 500, plan.fetch]);
      }
      phases.push(["Applying", 700, plan.fetch || 1]);
    }
    let pi = 0, t0 = performance.now(), last = t0;
    const run = { timer: 0 };
    state.run = run;
    // a run picked up again starts its download where the last one stopped
    let resumeFrac = state.stageFrac;
    run.timer = setInterval(() => {
      const [name, dur, total] = phases[pi];
      const t = performance.now();
      let f = Math.min(1, (t - t0) / dur);
      if (name === "Downloading") f = Math.min(1, resumeFrac + (t - t0) / dur);
      // where the review holds still
      if (P.freeze != null) {
        const hold = P.freeze;
        const want = name === "Downloading" || name === "Applying" && action === "uninstall" || (repair && name === "Scanning");
        if (want && f >= hold) f = hold;
      }
      // a failed check, partway through the download
      if (name === "Downloading" && state.checksum > 0 && f >= 0.55 && !(P.freeze != null && P.freeze < 0.55)) {
        state.checksum--;
        state.stageFrac = 0.55;
        clearInterval(run.timer);
        state.run = null;
        return toPage({ type: "error", code: "checksum", message: "A file did not match its checksum.", retry: true });
      }
      // Portal open: everything staged, then wait for it to close
      if (name === "Applying" && state.running && action !== "repair") {
        clearInterval(run.timer);
        state.run = null;
        state.staged = true;
        toPage({ type: "error", code: "running", message: "Portal is open.", retry: true });
        if (!P.at || P.at === "close-auto") setTimeout(() => { state.running = false; toPage({ type: "running", running: false }); }, 3500);
        return;
      }
      const jitter = name === "Downloading" ? speed * (0.86 + 0.28 * Math.sin(t / 370) * Math.sin(t / 910)) : 0;
      // file counts, as the program sends them: files fetched while downloading, files gone while removing
      const files = name === "Downloading" ? plan.fetch : name === "Applying" && action === "uninstall" || name === "Scanning" ? Math.round(total) : 0;
      const counts = files ? { filesDone: Math.round(files * f), filesTotal: files } : {};
      toPage(Object.assign({ type: "progress", phase: name, done: Math.round(total * f), total: Math.round(total), bytesPerSecond: f >= 1 ? 0 : jitter, file: "" }, counts));
      last = t;
      if (f >= 1) {
        pi++;
        t0 = t;
        resumeFrac = 0;
        if (pi >= phases.length) {
          clearInterval(run.timer);
          state.run = null;
          state.staged = false;
          state.stageFrac = 0;
          toPage({ type: "progress", phase: "Done", done: 1, total: 1, bytesPerSecond: 0 });
          // the contract's name for a change of version is "change"
          setTimeout(() => toPage({ type: "done", version: action === "uninstall" ? "" : plan.to, action: action === "version" ? "change" : action }), 120);
        }
      }
    }, 1000 / 30);
  }

  // ---- presses that take the page to a screen, for review ----
  const press = (sel) => new Promise((res) => {
    const tryIt = (n) => {
      const b = document.querySelector(`#col .view:last-child ${sel}`);
      if (b && !b.disabled) { b.click(); res(true); } else if (n > 0) setTimeout(() => tryIt(n - 1), 60); else res(false);
    };
    tryIt(60);
  });
  const waitFor = (fn, n = 80) => new Promise((res) => { const go = (k) => (fn() ? res(true) : k > 0 ? setTimeout(() => go(k - 1), 50) : res(false)); go(n); });
  async function jump() {
    const at = P.at;
    if (!at) return;
    const app = () => window.__portalInstaller?.S;
    await waitFor(() => app() && app().screen && app().screen !== "blank" && app().screen !== "checking");
    if (sc.mode === "install") await waitFor(() => app().releases);
    if (at === "options") return press("[data-act=options]");
    if (at.startsWith("versions")) {
      if (sc.mode === "install") { await press("[data-act=options]"); await press("[data-act=versions]"); }
      else await press("[data-act=versions]");
      await waitFor(() => document.querySelector(".ver"));
      if (at === "versions-old") return press('[data-ver="2.1.0"]');
      if (at === "versions-pre") { await press("[data-act=prereleases]"); await waitFor(() => document.querySelector('[data-ver="2.2.0-beta.2"]')); return press('[data-ver="2.2.0-beta.2"]'); }
      return;
    }
    if (at === "version-done") { await press("[data-act=versions]"); await press('[data-ver="2.1.0"]'); return press("[data-act=use]"); }
    if (at === "offline") return;
    if (at === "launch" || at === "launch-hold") return press("[data-act=launch]");
    if (["work", "done", "stop", "done-launch"].includes(at)) {
      if (sc.mode === "install") await press("[data-act=install]");
      else if (sc.mode === "update") await press("[data-act=update]");
      else if (sc.mode === "uninstall") {
        await waitFor(() => document.querySelector("[data-hold]"));
        window.__portalInstaller.begin("uninstall");
      }
      if (at === "stop") { await waitFor(() => document.querySelector("#w-pct") && Number(document.querySelector("#w-pct").textContent) > 10); return press("[data-act=cancel]"); }
    }
  }

  // ---- the review chrome ----
  function chrome() {
    if (P.shot) {
      if (window.Portal) window.Portal.snap = true;
      const css = document.createElement("style");
      css.textContent = `.view.is-in, .view.is-in *, .view.is-out, .note.is-in { animation-duration: 1ms !important; animation-delay: 0s !important; }
        *, *::before, *::after { transition-duration: 0s !important; transition-delay: 0s !important; }`;
      document.head.appendChild(css);
      // the overflow guard dev/shots.py reads back: a list that holds more than it shows has to say so (its
      // fade and counts), and Options fits whole at the full window size with the usual words
      const check = () => {
        // only a small window may scroll Options; longer words (data=long, lang=de) have to fit at full size
        const small = innerHeight <= 480;
        const out = [];
        for (const box of document.querySelectorAll(".view:not(.is-out) .rows, .view:not(.is-out) .vers")) {
          const over = box.scrollHeight - box.clientHeight;
          if (over <= 1) continue;
          const name = box.classList.contains("rows") ? "rows" : "vers";
          if (name === "rows" && !small) out.push(`rows +${over}px`);
          else if (!box.classList.contains("is-more") && !box.classList.contains("is-less")) out.push(`${name} +${over}px, no fade`);
          else if (name === "vers") {
            // a row cut at the foot shows at least its name, or isn't there at all
            const h = box.clientHeight, top = box.scrollTop;
            for (const r of box.querySelectorAll(".ver")) {
              const a = r.offsetTop - top, b = a + r.offsetHeight;
              if (a > 0 && a < h && b > h + 1 && h - a < 24) out.push(`vers row cut to ${Math.round(h - a)}px`);
            }
          }
        }
        if (out.length) document.documentElement.dataset.overflow = out.join("; ");
        else delete document.documentElement.dataset.overflow;
      };
      setInterval(check, 250);
    }
    if (P.bare) {
      if (P.size) {
        const [w, h] = P.size.split("x").map(Number);
        Object.assign(document.getElementById("win").style, { width: w + "px", height: h + "px" });
      }
      return;
    }
    const css = document.createElement("style");
    css.textContent = `
      body.dev { background: radial-gradient(1200px 800px at 70% 30%, #2a2340, #121018 60%, #0c0b10); display: grid; grid-template-columns: 260px 1fr; }
      :root[data-theme="light"] body.dev { background: radial-gradient(1200px 800px at 70% 30%, #dfe6f5, #c9cfdf 60%, #b9bfd0); }
      body.dev .win { grid-column: 2; align-self: center; justify-self: center; border-radius: 8px; box-shadow: 0 0 0 1px rgb(255 255 255 / .1), 0 32px 64px rgb(0 0 0 / .45), 0 2px 8px rgb(0 0 0 / .3); }
      :root[data-theme="light"] body.dev .win { box-shadow: 0 0 0 1px rgb(0 0 0 / .12), 0 32px 64px rgb(20 20 40 / .25), 0 2px 8px rgb(0 0 0 / .12); }
      .devpick { grid-row: 1; grid-column: 1; height: 100vh; overflow: auto; padding: 18px 14px 18px 18px; background: rgb(10 9 14 / .86); color: #d9d2ea; font: 500 12.5px/1.4 Inter, "Segoe UI", sans-serif; border-right: 1px solid rgb(255 255 255 / .08); user-select: none; }
      .devpick h2 { font: 500 10.5px/1 "JetBrains Mono", monospace; letter-spacing: .1em; text-transform: uppercase; color: #8d81ab; margin: 16px 0 6px; }
      .devpick h2:first-child { margin-top: 0; }
      .devpick a { display: block; padding: 5px 8px; border-radius: 6px; color: #d9d2ea; text-decoration: none; }
      .devpick a:hover { background: rgb(255 255 255 / .07); }
      .devpick a.on { background: #b46cff; color: #150a24; }
      .devpick .seg { display: flex; flex-wrap: wrap; gap: 4px; }
      .devpick .seg a { padding: 4px 8px; background: rgb(255 255 255 / .05); }
      .devpick .seg a.on { background: #b46cff; }
      .devlog { position: fixed; right: 16px; bottom: 14px; display: grid; gap: 6px; justify-items: end; pointer-events: none; z-index: 9; }
      .devlog p { background: rgb(10 9 14 / .9); color: #e8e1f6; font: 500 12px/1 "JetBrains Mono", monospace; padding: 8px 10px; border-radius: 6px; box-shadow: 0 0 0 1px rgb(255 255 255 / .1); }
    `;
    document.head.appendChild(css);
    document.body.classList.add("dev");
    const [w, h] = (P.size || "800x520").split("x").map(Number);
    Object.assign(document.getElementById("win").style, { width: w + "px", height: h + "px" });
    const link = (over) => {
      const u = new URLSearchParams();
      const all = Object.assign({ theme: P.theme, motion: P.motion, contrast: P.contrast, accent: P.accent, size: P.size, data: P.data }, over);
      for (const [k, v] of Object.entries(all)) if (v !== "" && v != null && !(k === "motion" && v === "full")) u.set(k, v);
      return "?" + u.toString();
    };
    const cur = { s: P.s, at: P.at, freeze: q.get("freeze") || undefined, data: P.data };
    const same = (j) => j.s === cur.s && (j.at || "") === (cur.at || "") && String(j.freeze ?? "") === String(cur.freeze ?? "") && (j.data || "") === (cur.data || "");
    let html = "";
    for (const [g, items] of JUMPS) {
      html += `<h2>${g}</h2>`;
      for (const [label, j] of items) html += `<a class="${same(j) ? "on" : ""}" href="${link(Object.assign({ s: undefined, at: undefined, freeze: undefined, data: "" }, j))}">${label}</a>`;
    }
    const keep = { s: P.s, at: P.at || undefined, freeze: q.get("freeze") || undefined };
    // live ones change the look in place, as the program's `system` message does; the rest reload
    const LIVE = ["theme", "motion", "contrast", "accent"];
    const seg = (name, key, opts) => `<h2>${name}</h2><div class="seg">${opts.map(([l, v]) => `<a class="${(P[key] || "") === v ? "on" : ""}" href="${link(Object.assign({}, keep, { [key]: v }))}"${LIVE.includes(key) ? ` data-sys="${key}" data-v="${v}"` : ""}>${l}</a>`).join("")}</div>`;
    html += seg("Look", "theme", [["Dark", "dark"], ["Light", "light"]]);
    html += seg("Motion", "motion", [["Full", "full"], ["Reduced", "reduce"]]);
    html += seg("Contrast", "contrast", [["Normal", ""], ["High", "more"]]);
    html += seg("Accent", "accent", [["Violet", ""], ["Blue", "3d8fe0"], ["Green", "2fe07a"], ["Orange", "ff9f43"], ["Pink", "ff4fd8"]]);
    html += seg("Window", "size", [["800 × 520", ""], ["640 × 440", "640x440"]]);
    html += seg("Content", "data", [["Today's", ""], ["Long", "long"], ["Short", "short"]]);
    html += `<h2>The program says</h2><div class="seg"><a href="#" data-ev="closing">Alt+F4</a><a href="#" data-ev="running">Portal opens / closes</a></div>`;
    const nav = document.createElement("nav");
    nav.className = "devpick";
    nav.setAttribute("aria-label", "Review states");
    nav.innerHTML = html;
    document.body.prepend(nav);
    nav.addEventListener("click", (e) => {
      const a = e.target.closest("a[data-sys], a[data-ev]");
      if (!a) return;
      e.preventDefault();
      if (a.dataset.ev === "closing") return toPage({ type: "closing" });
      if (a.dataset.ev === "running") { state.running = !state.running; toast("Portal " + (state.running ? "opened" : "closed")); return toPage({ type: "running", running: state.running }); }
      P[a.dataset.sys] = a.dataset.v;
      a.parentNode.querySelectorAll("a").forEach((x) => x.classList.toggle("on", x === a));
      history.replaceState(null, "", link(Object.assign({}, keep)));
      nav.querySelectorAll("a:not([data-sys]):not([data-ev])").forEach((x) => {
        const u = new URLSearchParams(x.getAttribute("href").slice(1));
        for (const k of LIVE) if (P[k] && !(k === "motion" && P[k] === "full")) u.set(k, P[k]); else u.delete(k);
        x.setAttribute("href", "?" + u);
      });
      toPage(Object.assign({ type: "system" }, system()));
    });
    const lg = document.createElement("div");
    lg.className = "devlog";
    document.body.appendChild(lg);
  }
  function toast(text) {
    const lg = document.querySelector(".devlog");
    if (!lg) return;
    const p = document.createElement("p");
    p.textContent = "program: " + text;
    lg.appendChild(p);
    setTimeout(() => p.remove(), 2600);
  }
  function log(text) { if (q.get("log") === "1") console.log(text); }

  if (document.readyState === "loading") document.addEventListener("DOMContentLoaded", chrome); else chrome();
  if (P.motion === "reduce") document.documentElement.dataset.motion = "reduce";
  setTimeout(jump, 0);
  window.__dev = { P, state, toPage };
})();
