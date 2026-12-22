// Every word the installer says, in one place. Plain and short, sentence case, no "please", no
// "successfully", no exclamation marks, no keyboard-shortcut hints. Headings are set in capitals by the
// style sheet; write them in sentence case here.
"use strict";

// The page is built into an installer that stays the same file for years, so no word here names a version,
// a size or a date: those all come from the data. Counts are written the reader’s way (12,345): in the PC's
// regional format, which app.js keeps in window.FORMAT_LOCALE.
//
// This is English, and the fallback for anything a language leaves out. The other languages are in words/<code>.js,
// with the same keys; words/pick.js puts in the one that fits the PC (i18n/README.md in the repository says how to
// add one). A word that changes with a number goes through P(n, { one, few, many, other }), so each language uses
// its own plural rules: Russian needs one, few and many, Japanese only other.
const N = (n) => (typeof n === "number" ? n.toLocaleString(window.FORMAT_LOCALE || document.documentElement.lang || undefined) : n);
const P = (n, forms) => forms[new Intl.PluralRules(document.documentElement.lang || "en").select(n)] ?? forms.other;

window.WORDS = {
  app: "Portal",
  minimize: "Minimize",
  close: "Close",
  back: "Back",
  options: "Options",
  otherOptions: "Other options",
  openPortal: "Open Portal",
  tryAgain: "Try again",
  tryNow: "Try now",
  getHelp: "Get help",
  notNow: "Not now",
  updateLater: "Update later",
  keepPortal: "Keep Portal",
  change: "Change",
  newest: "Newest",
  installedTag: "Installed",
  pre: "Pre-release",

  // welcome
  welcomeEyebrow: (v) => (v ? `Portal ${v}` : "Portal"),
  welcomeTitle: "Step\nthrough.",
  welcomeLead: "Portal is a free launcher for Minecraft: Java Edition, and it keeps itself up to date.",
  welcomeMeta: (size) => (size ? `${size} · your user folder · no administrator needed` : "Your user folder · no administrator needed"),
  install: "Install Portal",
  // what's sent, said before anything is installed (SignPath's terms ask for it during installation)
  welcomeStats: "With a Portal account, the launcher keeps play statistics to show you your year. You can turn them off in Options.",
  whatsSent: "What’s sent",

  // options
  optionsEyebrow: (v) => `Portal ${v}`,
  optionsTitle: "Options",
  version: "Version",
  versionNewest: (v) => `${v}, the newest`,
  versionPinned: (v) => `${v}, kept until you choose the newest`,
  folder: "Folder",
  folderFree: (free, need) => (need ? `${free} free · Portal takes ${need}` : `${free} free`),
  folderChecking: "Checking the space there",
  autoUpdate: "Update automatically",
  autoUpdateOn: "New versions come in on their own when you close Portal.",
  autoUpdatePinned: (v) => `Paused while you stay on ${v}.`,
  shortcuts: "Shortcuts",
  desktop: "Desktop",
  desktopShortcut: "Desktop shortcut",
  startMenuShortcut: "Start menu shortcut",
  startMenu: "Start menu",
  launchAfter: "Open Portal when done",
  statistics: "Play statistics",
  statisticsOn: "Kept with your Portal account: when and what you play, never chat, seeds or world names.",
  statisticsOff: "Off from the start. You can turn them on in Settings later.",

  // versions
  versionsTitle: "Choose a version",
  versionsEyebrowInstalled: (v) => `You have ${v}`,
  versionsEyebrowNew: (n) => (n ? `Portal · ${N(n)} ${n === 1 ? "version" : "versions"}` : "Portal"),
  showPre: "Pre-releases",
  versionsCount: (n) => `${N(n)} ${n === 1 ? "version" : "versions"}`,
  folderEdit: "Type a folder, or choose one with Change",
  use: (v) => `Use ${v}`,
  changeTo: (v) => `Change to ${v}`,
  onIt: (v) => `You’re on ${v}`,
  warnOlder: (v, have) => ({
    head: "An older version may not read newer data",
    body: `Settings and instances saved by ${have} may not open in ${v}. Your worlds are kept either way.`,
  }),
  warnPinned: (v) => ({
    head: `Portal stays on ${v}`,
    body: "It won’t update itself until you choose the newest again. Older versions don’t get fixes.",
  }),
  warnPre: {
    head: "Pre-releases are for trying what’s next",
    body: "They can have rough edges. You can go back to the newest any time.",
  },
  versionsEmpty: "Finding the versions",
  versionsOffline: "The list needs the internet.",

  // working
  doing: {
    install: (v) => `Installing Portal ${v}`,
    update: (v) => `Updating to ${v}`,
    version: (v) => `Changing to ${v}`,
    repair: (v) => `Repairing Portal ${v}`,
    uninstall: () => "Removing Portal",
  },
  phase: {
    resolving: "Getting ready",
    scanning: "Looking at what’s already here",
    scanningRepair: "Checking every file",
    downloading: "Downloading",
    verifying: "Checking the files",
    applying: "Putting everything in place",
    applyingRemove: "Removing files",
    done: "Done",
  },
  ofBytes: (a, b) => `${a} of ${b}`,
  ofFiles: (a, b) => `${N(a)} of ${N(b)} files`,
  filesLeft: (n) => `${N(n)} ${n === 1 ? "file" : "files"} left`,
  filesLeftWord: (n, total) => `of ${N(total)} ${total === 1 ? "file" : "files"} left`,
  // the quiet line under the work, until there's something to say
  untouched: {
    install: "Your other files and apps aren\u2019t touched.",
    update: "Your worlds, instances and accounts aren\u2019t touched.",
    version: "Your worlds, instances and accounts aren\u2019t touched.",
    repair: "Your worlds, instances and accounts aren\u2019t touched.",
    uninstall: "Your worlds and instances stay in your data folder.",
  },
  leftPct: (n) => `${n}% left`,
  planFreshLive: (a, b) => `${N(a)} of ${N(b)} files downloaded`,
  planChangedLive: (a, b, keep) => `${N(a)} of ${N(b)} changed files fetched, ${N(keep)} already up\u00a0to\u00a0date`,
  speed: (s) => `${s}/s`,
  left: (t) => t,
  planFresh: (n) => `${N(n)} ${n === 1 ? "file" : "files"} to download`,
  planChanged: (n, keep) => `${N(n)} ${n === 1 ? "file" : "files"} to fetch, ${N(keep)} already up to date`,
  doneChanged: (n, keep) => `Fetched ${N(n)} ${n === 1 ? "file" : "files"}; ${N(keep)} were already up to date`,
  planNothing: (keep) => `All ${N(keep)} files already up to date`,
  planRepair: "Only damaged files are fetched again",
  planRepaired: (n, keep) => (n ? `${N(n)} damaged ${n === 1 ? "file" : "files"} fetched again, ${N(keep)} fine` : `All ${N(keep)} files fine`),
  planRemove: "Shortcuts, files and the entry in Settings",
  slow: {
    head: "Slow connection",
    body: "Leave it running. If you stop, what’s done is kept.",
  },
  retrying: (n, of) => ({
    head: "A file arrived damaged",
    body: "Fetching it again.",
  }),
  cancel: "Cancel",
  stopAsk: "Stop now?",
  stopSafe: {
    install: "Nothing is installed yet. What’s downloaded is kept for next time.",
    update: (v) => `Portal ${v} stays as it is.`,
    version: (v) => `Portal ${v} stays as it is.`,
    repair: () => "Nothing has been changed yet.",
  },
  keepGoing: "Keep going",
  stop: "Stop",
  stopped: "Stopped. Nothing was changed.",
  removeNoStop: "Removing can’t be stopped partway.",
  waitingFinish: "Finishing up. This can’t be stopped partway.",

  // done
  done: {
    install: { title: "Ready.", body: (v, o) => `Portal is installed${o.where}. ${o.auto ? "It keeps itself up to date." : "It tells you when there’s a new version."}` },
    update: { title: "Updated.", body: (v, o) => (o.changed ? `${o.changed[0].toUpperCase()}${o.changed.slice(1)}.` : `Portal is on ${v}.`) },
    version: { title: "Changed.", body: (v, o) => (o.pinned ? `Portal is on ${v}, and stays there until you choose the newest again.` : `Portal is on ${v}, the newest.`) },
    repair: { title: "Repaired.", body: (v, o) => `Checked all ${N(o.files)} files and replaced ${N(o.fixed)} damaged ${o.fixed === 1 ? "file" : "files"}.` },
    repairClean: { title: "All good.", body: (v, o) => `Checked all ${N(o.files)} files. Nothing needed fixing.` },
    uninstall: { title: "Removed.", body: () => "Portal is off this PC. Your worlds and instances are still in your data folder, if you come back." },
  },
  whereBoth: " with shortcuts on the desktop and in the Start menu",
  whereDesktop: " with a shortcut on the desktop",
  whereStart: " and in the Start menu",
  doneEyebrow: (v, verb, secs) => `Portal ${v} · ${verb} in ${secs}`,
  doneVerb: { install: "installed", update: "updated", version: "changed", repair: "repaired", repairClean: "checked", uninstall: "removed" },
  newerAbove: (n) => `${N(n)} newer`,
  olderBelow: (n) => `${N(n)} older`,
  moreAbove: (n) => `${N(n)} more`,
  moreBelow: (n) => `${N(n)} more`,
  onlyOne: "Older versions show here once there are some.",
  lookingUp: "Looking for versions",
  opening: "Opening Portal",
  openingSay: "Opening Portal. This window closes once it’s up.",

  // update
  updateEyebrow: (have) => `Update · you have ${have}`,
  updateTitle: (v) => `Portal ${v}`,
  updateLead: (n, size, keep) => `${N(n)} ${n === 1 ? "file" : "files"} to fetch, ${size}. ${keep ? `The other ${N(keep)} are already up to date.` : ""}`.trim(),
  noNotes: "This version came without notes.",
  updateLeadWait: "Working out what changed.",
  whatsNew: "What’s new",
  allNotes: "All notes",
  moreNotes: (n) => `+${N(n)} more`,
  update: "Update",
  runningNote: "Portal is open. The update downloads now and goes in when you close it.",

  // up to date
  currentEyebrow: (v) => `Portal ${v}`,
  currentTitle: "Up to\ndate.",
  currentLead: (auto) => `You have the newest Portal. ${auto ? "New versions come in on their own." : "Portal tells you when there’s a new one."}`,
  checking: "Checking for updates",

  // modify
  modifyEyebrow: "Installed",
  modifyTitle: (v) => `Portal ${v}`,
  modifyIn: "In",
  choices: {
    update: (v, size) => ({ title: `Update to ${v}`, sub: size ? `Only what changed: ${size}.` : "Only what changed." }),
    version: { title: "Change version", sub: "Newer or older. Only what differs is fetched." },
    repair: { title: "Repair", sub: "Checks every file, replaces damaged ones." },
    remove: { title: "Remove", sub: "Takes Portal off this PC. Your worlds stay." },
  },

  // uninstall
  removeEyebrow: (v) => (v ? `Portal ${v}` : "Portal"),
  removeTitle: "Remove Portal?",
  removeLead: (v) => `This takes Portal ${v} off this PC, with its shortcuts and its entry in Settings.`,
  removeKeep: { head: "Your worlds, instances and settings stay", body: "They’re in your data folder, ready if you come back." },
  keepPortal: "Keep Portal",
  holdRemove: "Hold to remove",
  holdHelp: "Press and hold for a second to remove Portal.",
  holdAgain: "Remove now",
  holdAgainSay: "Press again to remove Portal.",

  // errors
  offline: {
    title: "You’re offline",
    lead: "Portal can’t reach the internet. Nothing on this PC has changed.",
  },
  retryIn: (s) => `Trying again in ${s} ${s === 1 ? "second" : "seconds"}`,
  tries: (n) => `${n} tries`,
  retryNow: "Trying again",
  space: {
    eyebrow: (drive) => `Drive ${drive}`,
    title: "Not enough space",
    free: (n) => `${n} free`,
    need: (n) => `${n} needed`,
    lead: (drive) => `Portal needs more room than drive ${drive} has. Free some up, or choose another folder.`,
    other: "Choose another folder",
  },
  running: {
    eyebrow: "Portal is open",
    title: "Close Portal",
    leadUpdate: "Everything is downloaded and checked. The update goes in the moment Portal closes, or next time you open this.",
    leadRemove: "Removing carries on as soon as Portal closes.",
    lead: "This carries on as soon as Portal closes.",
    waiting: "Waiting for Portal to close",
    closed: "Portal closed. Carrying on.",
  },
  failed: {
    title: "That didn’t work",
    still: (v) => (v ? `Nothing on this PC has changed. Portal ${v} still works.` : "Nothing on this PC has changed."),
    checksum: "A file kept arriving damaged, so it wasn’t used.",
    server: "The list of versions couldn’t be reached on GitHub or portallauncher.com.",
    folder: "Portal couldn’t write to that folder.",
  },

  // Portal didn’t open: the installer watched it start, and it got stuck or closed
  notOpened: {
    eyebrow: (v) => (v ? `Portal ${v}` : "Portal"),
    title: "Portal didn’t open",
    stuck: (d) => `It stopped responding${d ? ` while ${d}` : ""}.`,
    crashed: (d) => `It closed${d ? ` while ${d}` : ""}.`,
    starting: (d) => `It was still starting a minute later${d ? `, while ${d}` : ""}.`,
    after: "The install itself is fine. Safe mode starts Portal with only what it needs.",
    safe: "Open in safe mode",
    help: "Get help",
    details: "Details",
    code: (c) => `Code ${c}`,
  },

  // two sentences one after the other: English puts a space between them; Chinese and Japanese put none
  sentences: (a, b) => `${a} ${b}`,

  // sizes and times
  units: ["bytes", "KB", "MB", "GB", "TB"],
  fewSeconds: "a few seconds left",
  aboutSeconds: (n) => `about ${n} seconds left`,
  aboutMinute: "about a minute left",
  aboutMinutes: (n) => `about ${n} minutes left`,
  aboutHours: (n) => `about ${n} hours left`,
  took: (s) => (s < 1.5 ? "under a second" : s < 90 ? `${Math.round(s)} seconds` : `${Math.round(s / 60)} minutes`),
};
