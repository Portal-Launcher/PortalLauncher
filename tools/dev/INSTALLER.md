# Portal Installer: one program that installs, updates, changes version, repairs and removes Portal

This is the plan and the contract its four parts are built against. A change to the contract lands in this file
before anything is built on it.

## What it is

`PortalLauncherInstaller.exe`, about 3 MB, Windows 10 and 11, no administrator rights. The same program:

- **installs** Portal, the newest version or any version you pick;
- **updates** it by downloading only the files that changed, so a patch takes seconds;
- **changes version**, up or down, again only the files that differ;
- **repairs** a damaged install, by checking every file and fetching only the broken ones;
- **removes** Portal, from Windows Settings > Apps or from its own window;
- **is the same file for years.** The installer does not update itself and is not rebuilt for a release.

## One exe that never changes

The user's rule: there is one installer exe, byte for byte the same, so that Windows SmartScreen and antivirus
reputation build up on it and stop warning. That decides the design:

- **Everything that changes comes from data it downloads:** the release list, each release's
  `portal-files.json`, and the release notes. A new Portal release never needs a new installer.
- **The formats are made to last.**
  - `portal-files.json` and the release list only ever gain fields.
  - The installer ignores fields it does not know.
  - A `schema` it does not know makes it fall back to downloading the release's whole zip, which it can always
    do, never to failing.
  - These rules are written down next to the format.
- **The launcher applies its own updates** with `PortalUpdate.exe`, a small helper that ships inside the
  launcher's own files and is updated with every release. The installer is not involved, so nothing about
  updating the launcher can ever require a new installer. The helper and the installer use the same engine.
- **The installer copies itself into the install folder**, unchanged, for Windows Settings' Modify and Uninstall.
  It never downloads or replaces a newer installer.
- **Its page is built into the exe**, so it is designed once, to last. It shows no version-specific text,
  and everything version-specific (notes, sizes, dates) comes from the data.
- **CI builds the installer only when `installer/` or the engine changes, and publishes only by hand.** A
  launcher tag never rebuilds or republishes it. The published file's sha256 is recorded in
  `installer/PUBLISHED.txt`, and the workflow refuses to overwrite a published installer unless it is told
  to on purpose. That should happen rarely: a real bug, or a change that needs the program itself.
- **It is published unsigned, by decision.** There is no code-signing certificate, and signed installs are to
  come from the Microsoft Store. The unsigned exe keeps one hash, and SmartScreen's reputation builds on that hash.
  The workflow publishes the signed file whenever code signing is set up, and then never the unsigned one. Without
  it, the unsigned file goes up only when the run ticks `unsigned`. Signing the installer later makes a new file
  with a new hash, so its reputation starts over: a choice to make then, on purpose.
- **Waiting for the next time the file changes** (none is worth a new file by itself):
  - Changing down from an installed version (`warnOlder` in `installer/ui/words.js`) warns about settings and
    instances, and should also say that older versions miss security fixes. `warnPinned` already says they get no fixes.

One engine does all of it, inside the installer and inside the launcher. Updating is fast and dependable on
both sides for the same reasons.

The quality bar is world class: Apple, Rockstar, Naughty Dog. Design forward, overly polished, very
performance friendly. Systems that think together: the installer, the launcher, the release pipeline and the
website agree on every version, setting and file. Reviews use this scale:

- 1 to 3: not usable
- 4: okay
- 5: average
- 6: above average
- 7: serious
- 8: professional
- 9 and 10: world class

Nothing merges below 9.

## The four parts

| Part | Branch | Folder | Owns |
|---|---|---|---|
| Design and interface | `installer-ui` | `installer/ui/` | Art direction, every screen and state, motion, sound, words. The page that runs inside the installer, built against the bridge below with a stand-in host, so it runs in a browser too. |
| Update engine and releases | `update-engine` | `libraries/portal-update/`, `.github/workflows/release.yml`, `.github/scripts/` | The file manifest every release publishes, the C++ engine (versions, plan, download, check, apply, roll back), its tests and benchmarks. |
| Installer program | `installer-host` | `installer/host/`, `installer/apply/`, `.github/workflows/web-installer.yml` | `PortalUpdate.exe`, the small helper that ships in the launcher and applies its updates, with a tiny native window the design team specifies. And the Windows program: window, WebView2, the bridge, install and uninstall registration, shortcuts, the command line, the fallback without WebView2, the CI build and its size budget. |
| Launcher | `launcher-updates` | `launcher/updater/`, `launcher/ui/shell/`, `launcher/qml/Portal/` | Updates in the launcher: the check, the background fetch, the notice in Notifications, the switch in Settings and in the notice, and handing over to the installer. |

## Files of a release: the manifest

Every release publishes `portal-files.json` beside the zip. CI writes it from the zip it just made.

```json
{
  "schema": 1,
  "version": "2.2.0",
  "platform": "windows-x64",
  "published": "2026-12-20T12:00:00Z",
  "archive": { "name": "PortalLauncher-Windows-MSVC-2.2.0.zip", "size": 152019153, "sha256": "…" },
  "files": [
    { "path": "PortalLauncher.exe", "size": 9812000, "sha256": "…", "offset": 0, "csize": 4100000, "method": 8 }
  ]
}
```

- `path` uses `/`, relative to the install folder. Never absolute, never `..`, never a drive or UNC path:
  the same rules as `parseUpdateManifest`.
- `offset` is the offset of the entry's local file header in the archive, `csize` its compressed size and
  `method` its zip method (0 stored, 8 deflate). This lets a client fetch one file with one HTTP range request
  on the release's zip, with no new download files. Any version to any version works, with nothing kept per
  pair of versions.
- The manifest's own sha256 is written into `portal-latest.txt` (below) and into the release body's
  generated comment, beside the zip's.
- A Zip64 archive or a data descriptor is fine, as long as `offset`, `csize` and `method` are right. CI checks
  every entry by fetching it back by range from the local zip before publishing.

`portal-latest.txt` keeps its first three lines exactly as they are (version, Setup file name, Setup sha256),
because installers already out there read them. Line 4 is the manifest's file name and line 5 its sha256.

## Installed state

The install folder holds `portal-install.json`: the manifest of the installed version, plus:

```json
{ "installedAt": "…", "by": "installer|launcher", "channel": "stable", "index": [ { "path": "…", "mtime": 0 } ] }
```

`index` records each file's mtime when it was last checked, so the next plan rehashes only files whose size
or mtime changed. Repair ignores the index and hashes everything.

Files in neither manifest are never touched: a user's own files in the folder, `portable.txt`, and the rest.

## The engine

**The real header is `libraries/portal-update/include/portal/update.h` on `update-engine`, and the formats are in `libraries/portal-update/README.md`. Where they differ from the sketch below, they win.** GitHub serves single ranges and refuses multi-range, so the engine coalesces neighbouring files into one range over 4 connections: 2.1.0 to 2.1.1 is 7 files and 16.6 MB, not the 154 MB zip.

C++23, no Qt, so the installer stays small and the launcher can use it as it is. On Windows it uses WinHTTP,
BCrypt for SHA-256 and zlib for inflate. The header is `libraries/portal-update/include/portal/update.h`. The
API is below; names and fields may be refined; the header is the one that counts.

```cpp
namespace portal::update {

struct Release { std::string version, published, notes, manifestUrl, manifestSha256; bool prerelease = false; };

struct Plan {
    std::string from, to;              // from is empty for a fresh install
    uint64_t downloadBytes = 0;        // compressed bytes to fetch
    uint64_t installBytes = 0;         // size on disk afterwards
    int fetch = 0, keep = 0, remove = 0;
    bool repair = false;
};

enum class Phase { Resolving, Scanning, Downloading, Verifying, Applying, Done };

struct Progress { Phase phase; uint64_t done = 0, total = 0; double bytesPerSecond = 0; std::string file; };

struct Error { std::string code, message; bool retry = false; };  // code is stable, message is for people

class Engine {
public:
    explicit Engine(std::filesystem::path installDir);
    std::expected<std::vector<Release>, Error> releases(bool prereleases);
    std::expected<Plan, Error> plan(const Release& to, bool repair = false);
    // Fetches and checks every changed file into staging. Nothing in the install folder changes.
    std::expected<void, Error> stage(const Plan&, const std::filesystem::path& staging,
                                     std::function<void(const Progress&)>, std::stop_token);
    // Swaps staged files in. Old files are moved aside first and put back if anything fails.
    std::expected<void, Error> apply(const std::filesystem::path& staging, std::function<void(const Progress&)>);
};

}
```

Requirements:

- Range requests are coalesced: neighbouring entries become one request. Several connections run in
  parallel, and each file is checked against its sha256 as it lands.
- Fall back to downloading the whole zip once, when ranges are refused or the changes are most of it.
- `stage` can be cancelled and picked up again: what was already checked is kept.
- `apply` is all or nothing. It waits for the launcher to exit, and never runs while `PortalLauncher.exe`
  from that folder is running.
- The release list comes from the GitHub API (`releases?per_page=40`). When that fails or is rate limited,
  it comes from `https://portallauncher.com/releases.json`, which the website publishes from the same data.
  Drafts never show. Pre-releases only show when asked for.
- Budgets, measured on the CI runner and written to the job summary:
  - a plan with nothing to do: under 1 s;
  - a patch of a few changed files: under 10 s end to end at 50 Mbit/s;
  - a fresh install: the line is saturated;
  - hashing the whole install for a repair: under 3 s.

## The bridge (interface and program)

The page talks to the program with `window.chrome.webview.postMessage(json)`, and the program answers the same
way. Every message is `{ "type": …, … }`. The stand-in host, `installer/ui/dev/host.js`, plays the program in
a browser, every state included: slow line, no line, failure, a version being chosen, an update with
nothing to do.

Program to page:

| type | fields |
|---|---|
| `hello` | `mode` (`install`, `update`, `modify`, `repair`, `uninstall`), `installed` (`{version, dir}` or null), `defaults` (`{dir, autoUpdate, desktopShortcut, startMenu, launchAfter}`), `system` (`{theme: "dark" or "light", accent, reducedMotion, highContrast, scale, lang}`), `running` (Portal is open: bool) |
| `releases` | `list` (`[{version, published, notes, prerelease}]`), `latest` |
| `plan` | the engine's `Plan` |
| `progress` | the engine's `Progress`, at most 30 times a second; while downloading and while applying also `filesDone` and `filesTotal` ("212 of 415") |
| `done` | `{version, action}`, where `action` is `install`, `update`, `change`, `repair` or `uninstall` |
| `error` | the engine's `Error` |
| `folder` | `{dir, freeBytes, ok, why}`, after the folder was chosen or typed |
| `system` | `{theme, accent, reducedMotion, highContrast, scale, lang}`, sent again whenever one of them changes |
| `running` | `{running}`, when Portal opens or closes while the window is up |
| `closing` | the window was asked to close (Alt+F4, the taskbar) while work is going on: the page asks whether to stop |

Page to program: `ready`, `releases {prereleases}`, `choose {version}`, `option {key, value}` (among them `dir` for a folder typed by hand, answered with `folder`, and `mode` with `update`, `repair` or `uninstall`, which says what `start` does on the modify screen), `browse`,
`start`, `cancel`, `launch`, `close`, `minimize`, `drag` (the window is dragged from the page's own title
bar), `open {url}` (only portallauncher.com and the project's GitHub).

## The command line

```
PortalLauncherInstaller.exe                       the window
  --version 2.1.0                                 that version instead of the newest
  --dir <folder>                                  install there
  --quiet                                         no window; the exit code says how it went
  --no-statistics                                 a first install starts with play statistics off
  --repair | --uninstall
  --not-opened <state> [--code <code>] [--doing "<text>"]
```

`--not-opened` opens the window straight on the "Portal didn't open" state: `hello`, then `opened {state, code,
doing}` from the arguments, `<state>` one of `stuck`, `crashed` or `starting`. Without a state it reads them from
`startup.txt` (see "Opening Portal afterwards"). `PortalUpdate.exe` starts it when the version it put in place does
not come up.

The installer copies itself, unchanged, into the install folder as `PortalLauncherInstaller.exe`. That copy is what
Windows Settings runs for Modify and Uninstall. It never replaces itself.

`PortalUpdate.exe`, in the launcher's own files, takes `--apply <staging> --pid <launcher pid> [--relaunch]`.
It swaps its own file too, so first it moves its running file aside on the same drive (a running exe can be
renamed, not overwritten) and puts a copy back in its place for the engine to replace. It exits with the
installer's documented codes; 3 means it was stopped while waiting, and the update stays staged for next time.

- It waits up to a minute for the launcher's process to end. Then it waits, as long as it takes, for anything
  else that holds a file it replaces or removes, found with the Restart Manager. A game's `java.exe` holds
  Portal's agent jars, so its window says **Waiting for Minecraft to close**: Minecraft for a game, else the
  program's own name (`FileDescription`), else *another program*. **Cancel** (or Alt+F4) stops and keeps the
  update staged. After two minutes the line asks for it to be closed and the taskbar button flashes once.
- Portal itself, opened again from this install, is not waited for: after five seconds it stops with 3. The update stays
  staged, and that Portal hands it over again when it closes. With `--relaunch` it starts Portal all the same: an open
  one only comes forward, and what runs may have no window (an export from a terminal).
- Windows logging off or shutting down ends the wait too (3): the game it waited for closes then, and a swap begun at
  that moment would be cut off.
- One run at a time for each install. A newer run takes over from one that still waits (which stops with 3), and waits
  for one that swaps files already. A run whose version is in by then, from another run or from the installer, has
  nothing left to do: 0, and it opens Portal when asked to.
- Started as administrator with UAC on, `PortalUpdate.exe` and the installer run again as the person, with the
  desktop shell's token: an elevated engine changes only a folder no one but an administrator may change
  (`install.unsafe`). A folder under Program Files keeps the rights it needs.
- Its words come from `apply-words.json` in the staging folder, which the launcher writes in its own language:
  one JSON object of strings, `lang` (a BCP 47 tag) and the keys `title.updating`, `title.failed`,
  DESIGN.md's keys (`title.updating`, `title.failed`, `line.swapping`, `line.slow`, `line.opening`,
  `line.rolledBack`, `line.waiting`, `line.waitingLong`, `holder.minecraft`, `holder.other`, `button.cancel`) and
  two more, `line.unchanged` and `line.broken`, with `{version}` and `{holder}` filled in. A key that is missing
  is said in English. The second line wraps, and the window grows to fit.
- With `--relaunch` it watches the new version start as the installer does. On `stuck` or `crashed`, or
  `starting` after 60 s, it starts `PortalLauncherInstaller.exe --not-opened <state> [--code] [--doing]` from the
  install folder. After a
  swap that could not be undone it starts `PortalLauncherInstaller.exe --repair`.

## Registration, the same as the full installer

It writes exactly what `program_info/win_install.nsi.in` writes. This way an install from either one is the
same install, and either one updates or removes the other's:

- the install folder `%LOCALAPPDATA%\Programs\PortalLauncher`, recorded under `HKCU\Software\PortalLauncher`, `InstallDir`;
- the uninstall entry `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\PortalLauncher`, with the
  version, size, icon, publisher, Modify and Uninstall commands;
- the `portallauncher`, `modrinth` and `curseforge` link handlers (the launcher's own update leaves the last two, and
  `.mrpack`, with another program that has them by then, unless that program is gone);
- the file types the full installer registers;
- Start menu and desktop shortcuts.

A stale uninstall entry whose folder is gone is cleaned up, not reported as "Failed to uninstall" (see 2.1.1).

The installer never reads or writes the data folder (`%APPDATA%\PortalLauncher`). The one exception: a
fresh install leaves the first-start copy from an older Portal or Prism to the launcher, as it does today.

## The update settings, shared by the installer and the launcher

`HKCU\Software\PortalLauncher\Update`:

| value | type | meaning |
|---|---|---|
| `Auto` | DWORD | 1: updates download in the background and go in when Portal closes, or at once with Restart now. 0: Portal tells you and waits. Default 1. |
| `Channel` | string | `stable` or `beta`. Default `stable`. The launcher only follows `beta` for a tester, see below. |
| `Pinned` | string | A version you chose on purpose. While it is set, Portal does not update itself, and says so. It is cleared when you choose the newest again. |
| `LastCheck` | QWORD | Unix seconds, so the launcher and the installer don't both check. |

The launcher's **Update automatically** switch in Settings > General, and the same switch in its update
notice, read and write `Auto`. So does the installer's own option. There is one truth, and changing it in one
place changes it everywhere at once: the launcher watches the key with `RegNotifyChangeKeyValue`.

## Early versions, for testers

A version that isn't finished goes out as a GitHub pre-release with a tag that names its test: `2.4.0-beta.1`,
`2.4.0-worlds.3`. `beta` is the next version as a whole; any other lowercase word is one thing being tried, and can run
beside it. Tag it, let `release.yml` build it, and leave **Set as a pre-release** ticked. The first paragraph of its
notes is what testers read about it in Settings.

The launcher offers them only to somebody whose Portal account has the **Tester** badge, which is given on the
website's admin page (`tester` in the service's `GET /me`). Under Settings > General > **Early versions**
they have a switch for every early version and one for each test that is running, all off to start with. The rules are
in `launcher/updater/SelfUpdate.cpp` (`taken`, `wanted`, `findTests`):

- a newer finished version always comes, also to somebody in a test, and ends that test;
- Portal runs one version at a time. Of several tests of the same version, the one that came out last comes: their
  names say nothing about which is newer, the release's date does;
- turning a test off and another on moves over at once, also to one that came out earlier; a finished version is never
  replaced by an older one;
- without the badge, or once it is removed, only finished versions come, whatever `Channel` says. An early version
  that was fetched and not put in yet is dropped.

GitHub shows pre-releases to anybody, and the installer can be told to show them. So this decides who is offered a test,
and is not a lock: nothing secret belongs in one.

Who tests is remembered for the next start (`PortalTester`), which has no answer from the account at first. For a
scripted run, `PORTAL_UPDATE_TESTER=1` stands in for the badge; to see that memory work, run without it, with a made-up
player who has the badge.

## Play statistics, shared by the installer and the launcher

With a Portal account, the launcher keeps play statistics with it until they are turned off (portallauncher.com/privacy,
"Statistics"). SignPath Foundation's terms, which Portal's code signing depends on, ask that software which sends
data like this says so during installation and lets the person turn it off there. So the installer does both:

- **The welcome screen says it** in one line under the size, with **What’s sent**, which opens the privacy page.
- **Options has the switch**, Play statistics, on unless this PC turned them off before. Its line says what is
  kept and changes with the switch.
- **The native window** (no WebView2) asks the same before a first install, in one dialog with a checkbox.
- **`--no-statistics`** does it for a quiet install.

Only a first install asks. An update, a repair or a change of version leaves the choice as it is.

`HKCU\Software\PortalLauncher\Privacy`:

| value | type | meaning |
|---|---|---|
| `Statistics` | DWORD | This PC's last known choice: 1 on, 0 off. The installer writes it on a first install; the launcher keeps it in step with the account's own choice, so Options starts where the person left it. |
| `StatisticsOffAt` | string | When an installer last turned statistics off, in UTC (`2026-12-21T09:30:00Z`). Only the installer writes it. |
| `StatisticsOffDone` | string | The `StatisticsOffAt` the launcher last acted on. Only the launcher writes it. |

The installer can only turn statistics off, never on: an account whose owner turned them off stays off whatever an
install says. While `Statistics` is 0 and `StatisticsOffAt` differs from `StatisticsOffDone`, the launcher keeps
nothing and sends nothing, and once the Portal account is signed in it turns statistics off on the account and
writes `StatisticsOffDone` (launcher/portalaccount/InstallChoice.h). It says nothing about "Help make Portal better",
which the launcher asks by itself during setup: an answer the account has stays. After that the account's own switch, in the
launcher's Settings, on the website or on the year page, is the truth again. An uninstall removes the key with the
rest of `HKCU\Software\PortalLauncher`.

The full installer (`program_info/win_install.nsi.in`) does the same with a **Play statistics** part on its
Components page, and `/NoStatistics` for a silent install.

## In the launcher

- The check runs at every start (unless one ran in the last ten minutes) and every few hours after that, through the engine. It is never started while a game
  is launching.
- **With Auto on:** the changed files are fetched and checked in the background, at low priority, paused
  while a game runs. Notifications then shows **Portal 2.2.1 is ready**, with what's new, **Restart now**,
  and the **Update automatically** switch. Otherwise it goes in the next time Portal closes.
- **With Auto off:** the notice says **Portal 2.2.1 is out**, with **Update** and the same switch.
- **Pinned:** Settings says you are on 2.1.0 by choice, and offers **Go back to updates**.
- Applying: the launcher starts `PortalUpdate.exe --apply <staging> --pid <its pid> --relaunch` and
  quits. `PortalUpdate.exe` shows a small native window only if the swap takes more than a second, then opens Portal again.
- **Never while a game is running from Portal:** Restart now waits and says why.
- Installs older than 2.2.0 have no `PortalUpdate.exe`. They reach 2.2.0 through the old `prismupdater` path, a
  whole-zip download. From 2.2.0 on, `PortalUpdate.exe` is there, and `prismupdater` goes one release later.

## Opening Portal afterwards, and knowing it opened

Learned from 2.1.1, where an install succeeded but Portal never opened for one user:

- **Never start Portal elevated.** The installer runs as the user and asks for no rights. If someone starts
  it as administrator anyway, it still opens Portal as the normal user, through the shell's own token (the
  desktop's `IShellDispatch2::ShellExecute` route, or `explorer.exe`'s token), never by inheriting its own.
  The same holds for `PortalUpdate.exe --relaunch`.
- **Clear stale single-instance locks.** Installing, updating and repairing delete `%TEMP%\pl*-lockfile`. A
  running Portal keeps its own lock open, so the delete fails harmlessly on that one.
- **The VC++ runtime is app-local.** From 2.1.2, `msvcp140*.dll` and `vcruntime140*.dll` sit next to
  `portallauncher.exe` in the zip and the manifest. The installer never downloads or runs `vc_redist`.
- **Check that Portal really opened.** Portal 2.1.2 and later writes `%LOCALAPPDATA%\PortalLauncher\startup.txt`:
  - line 1 is the state: `starting`, `open`, `stuck` or `crashed`;
  - line 2 is what it was doing, in words that read after "while";
  - line 3 is the pid;
  - line 4 is an error code in hex.

  After opening Portal, the installer watches the file for up to 60 s. On `open` it is done and closes. On
  `stuck` or `crashed`, or `starting` after 60 s, it says plainly what happened, using line 2. It offers
  **Open in safe mode** (`portallauncher.exe --safe-mode`), **Try again**, and a link to help. The page has
  a state for this ("Portal didn't open"). A version older than 2.1.2 writes no file, so the installer only
  waits for its window. That window is never the small `PortalOpening` window that 2.1.2 and later show while
  starting; the installer ignores that one, and never moves or closes it.

## Safety

- Every file is checked against the manifest's sha256 before it goes in. The manifest is checked against the
  sha256 in `portal-latest.txt`, or in the release body, served over HTTPS from GitHub.
- Signing the manifest is a follow-up. The private key needs a secret the user adds to GitHub.
- No path in a manifest can reach outside the install folder.
- Tests never touch the user's real install or data folder. They use temporary folders and a local HTTP
  server with range support that serves fake releases.
- Logs never hold tokens or user names.
