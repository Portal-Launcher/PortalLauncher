// SPDX-License-Identifier: GPL-3.0-only
// The placeholder page's side of the bridge (tools/dev/INSTALLER.md, "The bridge").
"use strict";

const $ = (id) => document.getElementById(id);
const host = window.chrome && window.chrome.webview;
const post = (type, fields = {}) => host && host.postMessage({ type, ...fields });
const mb = (n) => (n / 1048576).toFixed(1) + " MB";
let mode = "install";
let busy = false;

function setMode(m) {
  mode = m;
  const words = { install: "Install", update: "Update", modify: "Update", repair: "Repair", uninstall: "Uninstall", apply: "Update" };
  $("start").textContent = words[m] || "Start";
  $("modes").hidden = !(m === "modify" || m === "update" || m === "repair" || m === "uninstall");
}

const handlers = {
  hello(m) {
    setMode(m.mode);
    $("title").textContent = m.installed ? "Portal Launcher " + m.installed.version : "Portal Launcher";
    $("line").textContent = m.running ? "Portal Launcher is open." : "";
    for (const k of ["startMenu", "desktopShortcut", "autoUpdate", "launchAfter", "statistics"]) $(k).checked = !!m.defaults[k];
    $("dir").value = m.defaults.dir;
    $("dir").disabled = $("browse").disabled = !!m.installed;
    document.documentElement.style.setProperty("--accent", m.system.accent);
    document.body.classList.add("in");
  },
  system(m) { document.documentElement.style.setProperty("--accent", m.accent); },
  running(m) { $("line").textContent = m.running ? "Portal Launcher is open." : ""; },
  releases(m) {
    const sel = $("versions");
    sel.replaceChildren(...m.list.map((r) => new Option(r.version + (r.prerelease ? " (pre-release)" : ""), r.version)));
    sel.value = m.latest;
  },
  plan(m) {
    $("versions").value = m.to;
    $("status").textContent = m.fetch
      ? `${m.fetch} files to fetch (${mb(m.downloadBytes)}), ${m.keep} kept, ${m.remove} to remove`
      : "Nothing to fetch: everything is in place.";
  },
  folder(m) {
    $("dir").value = m.dir;
    $("folder").textContent = m.ok ? mb(m.freeBytes) + " free" : "This folder cannot be used: " + m.why;
  },
  progress(m) {
    $("fill").style.width = m.total ? (100 * m.done / m.total).toFixed(1) + "%" : "100%";
    $("status").textContent = m.phase + (m.bytesPerSecond ? " " + mb(m.bytesPerSecond) + "/s" : "");
  },
  done(m) {
    busy = false;
    $("fill").style.width = "100%";
    $("status").textContent = `Done: ${m.action} ${m.version}`;
    $("start").textContent = "Close";
    mode = "done";
  },
  error(m) {
    busy = false;
    $("status").textContent = m.message + (m.retry ? " (try again)" : "") + " [" + m.code + "]";
  },
  closing() { post("cancel"); post("close"); },
};

if (host) {
  host.addEventListener("message", (e) => (handlers[e.data.type] || (() => {}))(e.data));
}

$("bar").addEventListener("mousedown", (e) => { if (e.button === 0 && e.target.tagName !== "BUTTON") post("drag"); });
$("min").onclick = () => post("minimize");
$("x").onclick = () => post("close");
$("browse").onclick = () => post("browse");
$("dir").onchange = () => post("option", { key: "dir", value: $("dir").value });
$("versions").onchange = () => post("choose", { version: $("versions").value });
$("pre").onchange = () => post("releases", { prereleases: $("pre").checked });
for (const k of ["startMenu", "desktopShortcut", "autoUpdate", "launchAfter", "statistics"]) $(k).onchange = () => post("option", { key: k, value: $(k).checked });
for (const b of document.querySelectorAll("[data-mode]")) b.onclick = () => { post("option", { key: "mode", value: b.dataset.mode }); setMode(b.dataset.mode); };
$("cancel").onclick = () => (busy ? post("cancel") : post("close"));
$("start").onclick = () => {
  if (mode === "done") return post("close");
  busy = true;
  post("start");
};
document.addEventListener("contextmenu", (e) => e.preventDefault());
post("ready");
