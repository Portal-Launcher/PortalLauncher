# installer/host: PortalLauncherInstaller.exe

The Windows program of the Portal Installer (`tools/dev/INSTALLER.md`). One small, statically linked Win32
program, about 1.5 MB, that runs without administrator rights. It installs, updates, changes version,
repairs and removes Portal Launcher. The page it shows is `installer/ui/`. The work is done by the update engine,
`libraries/portal-update/`. It is one file that stays the same from release to release (it never updates
itself), so the reputation Windows gives it keeps growing.

The updates the launcher fetches for itself are applied by `PortalUpdate.exe`, which ships in Portal's own files
and is built from the same core (`installer/apply/`, below).

```
cmake -S installer -B build/installer -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/installer
installer\host\tools\build.ps1 [-Tests]         the same, from a plain PowerShell (finds Visual Studio)
cmake --build build/installer --target installer_tests      the test builds and tools, in build\installer\test
installer\host\tests\run.ps1 -Exe build\installer\test\PortalLauncherInstaller.exe [-Window]
```

The test builds (`installer_core_tests`, defined `PORTAL_INSTALLER_TEST_HOOKS`) are the only ones that read the
test variables under Tests below; the programs that ship have no such code, and CI checks their bytes for it.

`core.cmake` is the part both programs share, the `installer_core` library: everything below except the window,
the web view, the bridge and the native progress window.

## How it is put together

| File | What it does |
|---|---|
| `main.cpp` | Starts up. Handles one instance at a time, `--quiet`, and the native window used when there is no WebView2. |
| `args.*` | The command line and the exit codes. |
| `operations.*` | Install, uninstall, applying a staged update and the folder checks, on top of the engine. The window, the native window, `--quiet` and `PortalUpdate.exe` all call these. |
| `processes.*` | Portal's processes: closing them, waiting for them, finding Portal's window, and starting Portal as the person. |
| `opened.*` | After Portal is started: whether it really opened (below). |
| `registration.*` | Everything Windows is told: the uninstall entry, the URL handlers, the file types, shortcuts, the `Update` settings, and stale entries. |
| `host.h`, `host_window.cpp` | The window: frameless, round on Windows 11 with the system's shadow, per-monitor DPI, dragging, closing. |
| `host_webview.cpp` | WebView2. The page is served from memory, and everything a browser adds is turned off. |
| `host_bridge.cpp` | The bridge between the page and the engine. Engine work runs on `worker.*`. |
| `progress_window.*` | The small Direct2D window used when there is no WebView2. |
| `frame.*`, `system_info.*` | The frame, the look (dark or light, accent, contrast, motion, sounds) and the page's colours. |
| `pack.*`, `tools/pack.cpp` | The page, packed at build time into one XPRESS-compressed resource, unpacked while the window starts. |
| `places.*` | Known folders, and the sandbox the tests use. |
| `res/` | Version information, icon and manifest (per-monitor v2, long paths, asInvoker, UTF-8 code page). |

### Start-up

1. The page's files start unpacking on another thread.
2. The window is created and painted in the page's own window colour, `#0b0911` (dark) or `#f3f0f8` (light). In high contrast it uses the system's colour. CI measures this first paint at under 300 ms.
3. Only then does WebView2 start: creating its environment holds the thread for a few hundred milliseconds, which would otherwise come before the first paint.
4. WebView2 runs over a transparent background and stays hidden until the page has loaded. The page is the same colour as the window behind it, so there is no white frame and no visible change.
5. Each step is logged with its time since start: `backdrop painted`, `browser started`, `web view made`, `first file asked for`, `page shown`.
6. The page has 10 s to say `ready`. If it does not (a WebView2 that cannot run it), or WebView2 cannot start at all, the web view is torn down and the native window does the work, as with no runtime.

### WebView2 in a release build

- No dev tools, context menu, zoom, browser keys, autofill, swipe or status bar. `-DPORTAL_INSTALLER_DEVTOOLS=ON` turns dev tools and the context menu back on for development.
- Requests go to `https://installer.invalid/`, which is never resolved: every one is answered from the pack, with a strict Content-Security-Policy.
- The page cannot navigate away. Links go through the bridge's `open`, which only accepts portallauncher.com and the project's GitHub pages, and hands them to the browser: as the person, never as administrator (the desktop shell's own process opens it).
- The data folder is `%TEMP%\PortalLauncherInstaller.<pid>.webview`. It is removed when the window closes.

### Choices worth knowing

- **No WebView2 runtime → the native window, not a download.** The runtime is part of Windows 11 and comes with Edge on Windows 10, so this is rare. The native window runs the same engine with the same folder and registration, so the install is identical. The alternatives were worse: downloading the full Setup makes a different kind of install from a second file, and bootstrapping the runtime adds about 150 MB and a UAC prompt.
- **No Mica.** The page is opaque to every edge (`installer/ui/DESIGN.md`). A translucent backdrop would only show for the moment before the page draws, and then jump to the page's colour. The window paints that colour instead, so the switch cannot be seen.
- **A fixed size.** The window is 800 × 520 DIPs, and smaller on a small screen, down to 640 × 440. It has no maximize and does not snap to half the screen, because the page is laid out for that size. It can still be dragged (with Windows' own move, so it changes monitors and scale properly), minimized and moved with the keyboard.
- **Engine folder.** Staged updates live in `<install>\.portal-update\<version>\`, as the engine does it. After an install, update or applied update, the launcher's `.portal-update\staged.json` and any update staged against the old version are discarded.
- **Portal is never started with raised rights.** Someone may run the installer as administrator; a Portal started from it would be too, and leave files its normal starts cannot open. From an elevated process, Portal is started through the desktop shell (`IShellDispatch2::ShellExecute` on the desktop's own view), which uses the shell's token. Without Explorer running, `explorer.exe <portal>` does the same, without arguments.
- **Portal's stale locks go.** `%TEMP%\pl*-lockfile` left by a Portal that crashed are deleted on install, update and repair, so the next start does not think another Portal is running.

## Command line

```
PortalLauncherInstaller.exe                       the window: install, or Modify when run from the install
  --version 2.1.0                                 that version instead of the newest
  --dir <folder>                                  install there (a full path)
  --quiet                                         no window; the exit code says how it went
  --repair [--pid <launcher pid> [--relaunch]]    waits for the launcher to close first
  --no-statistics                                 a first install starts with play statistics off
  --uninstall
  --not-opened [stuck|crashed|starting] [--code <hex>] [--doing <what>]
                                                  straight to "Portal didn't open"
```

| Code | Meaning |
|---|---|
| 0 | done |
| 1 | failed, for any reason not below |
| 2 | bad arguments |
| 3 | cancelled |
| 4 | another installer is at work, and did not finish within 60 s |
| 5 | offline, or GitHub and the website could not be reached |
| 6 | not enough space |
| 7 | Portal stayed open, or another program holds one of its files |
| 8 | a download did not match its fingerprint |
| 9 | nothing is installed |
| 10 | no such version |
| 11 | the folder cannot be used: a relative path is code 2; this covers network, system, OneDrive, read-only or a file, and the engine's `install.denied` and `install.unsafe` |
| 12 | the test sandbox could not be set up |
| 13 | the swap failed half way and every file was put back (`PortalUpdate.exe`) |
| 14 | the swap failed and some files could not be put back: the installer's repair puts it right |

`--apply` was this program's until the contract moved it to `PortalUpdate.exe`; it is now a bad argument (2).

Only a word that starts with `-` or `/` is read as an option: `s` or `uninstall` alone is never `--quiet` or
`--uninstall`. With the window, an option it does not know, or a word that is no option, is logged (`ignored: …`)
and passed over, so a newer launcher or website can add one without breaking an older installer. A quiet run
refuses either (2): a typo such as `--uninstal` must never quietly install instead. One it knows with a bad value
is 2 either way. A `--not-opened` state it does not
know reads as `crashed`. `--code` keeps the first 8 hex digits, and a value that is not hex is dropped.

Before it does anything else, in every mode, it settles a cut-off update: for the saved folder, the uninstall
entry's and the default one, a journal (`.portal-update\apply.json`) or a backup left by a swap that a power cut
stopped is finished or undone by the engine (`Engine::settle()`). Nothing it does removes `.portal-update` while a
journal or a backup is there. A repair keeps the pinned version as it is. When the lock is held and no installer
window is up (PortalUpdate is swapping files in), the window says "Portal is finishing an update" and exits 4.

`--not-opened` goes alone (else 2) and needs an install (else 9, with no window). It opens the window on the page's
"Portal didn't open" screen: a normal `hello`, then `opened {state, code, doing}` from its arguments, as
`PortalUpdate.exe` gives them. With no state it reads `startup.txt`: a note that says `open` while no Portal window
is up, or no note at all, reads as `starting` while Portal runs and `crashed` when it does not. Should Portal's
window be up after all (`open` or `starting`), it exits 0 with nothing to say. Without WebView2 a task dialog
offers safe mode. `--code` and `--doing` go only with a state (else 2).

Started as administrator with UAC on, it runs again as the person, with the desktop shell's token, and gives that
run's exit code: an elevated engine changes only a folder no one but an administrator may change (`install.unsafe`).
A folder under Program Files keeps the administrator's rights. With UAC off there is no other token, and it carries
on. `PortalUpdate.exe` does the same.

When Portal is open, a quiet run asks it to close and waits up to 30 s; one that stays open is never ended by force (it may be saving an instance), and the run exits 7 with nothing changed. The window instead shows the page's "Close Portal" screen and carries on by itself once Portal has closed.

## Opening Portal, and knowing it opened

The page's "Open Portal" (`launch`, with `safeMode` for `--safe-mode`) starts Portal as the person (above) and
then watches for up to 60 s, a few times a second, without holding the window's thread:

- Portal 2.1.2 and later write `%LOCALAPPDATA%\PortalLauncher\startup.txt`: the state (`starting`, `open`, `stuck`, `crashed`), what the start was doing, its pid and an error code in hex. Only a note written after Portal was started counts.
- Older versions write nothing: Portal's own window coming up says it opened. A window is Portal's when it is a visible, unowned, uncloaked top-level window of a Portal process, at least 64 px, not a tool window, and neither the small `PortalOpening` window nor a message box.
- No Portal process for 2 s means it closed without opening.

The page gets `opened {state, doing, code}`: `open`; `stuck` or `crashed` with what it was doing and the code; or
`starting` when a minute went by without an answer.

## PortalUpdate.exe (`installer/apply/`)

```
PortalUpdate.exe --apply <install>\.portal-update\<version> --pid <launcher pid> [--relaunch]
```

The launcher stages its update with the engine, starts this from its own folder and quits.

1. It moves its own running file aside (a running program can be renamed on its drive, not replaced) and puts a copy back, so the engine can swap the new `PortalUpdate.exe` in like any other file. The one moved aside is swept the next time either program runs. This keeps it one process, so its exit code is the update's.
2. It waits up to 60 s for the launcher to exit (else 7). Then, as long as it takes, for any other program that holds a file it replaces or removes: the Restart Manager names them (`holders.*`). A game's `java.exe` is "Minecraft"; services, Explorer and Windows itself are not waited for. After two minutes the line asks for the program to be closed, the taskbar title says the same, and the taskbar button flashes once. Until the engine starts moving files, closing its window stops everything (3) and the update stays staged.
3. The engine swaps the staged files in, all or nothing. Then the registration is brought up to date and Portal's stale locks go.
4. With `--relaunch` it opens Portal again, as the person: the new version, or the old one when the swap was undone (13). It watches the new version start as the installer does. Its window goes once Portal's is up, or after 3 s, and it lets go of the installer's lock. If the start ends `stuck`, `crashed` or still `starting` after 60 s, it starts `PortalLauncherInstaller.exe --not-opened <state> [--code] [--doing]`.
5. When the undo itself failed (14), it starts `PortalLauncherInstaller.exe --repair` from the install folder.

It takes the installer's lock only for step 3, the swap, so the installer is free while a game holds files. During
the swap it asks Windows to hold off logging off (`ShutdownBlockReasonCreate`, and no to `WM_QUERYENDSESSION`;
a window still hidden in the swap's first second shows at once, so the reason has a window to stand beside), and
arms the `PortalLauncherUpdateRecovery` value of `Software\Microsoft\Windows\CurrentVersion\RunOnce`: in HKCU,
or in HKLM for a folder only an administrator may change. It runs
`<install>\.portal-update\PortalUpdate-recover.exe --recover <install>` at the next sign-in should the swap be cut
off, which settles it as the installer would: a copy kept in the install, never in %TEMP%, which no swap replaces
and no sweep removes while an update is cut off there. A clean finish removes the entry and the copy; a recovery
that cannot finish arms itself again, 3 times at most (`PortalUpdate-recover.count`, beside the copy), and then
leaves it to the next start of the installer or PortalUpdate. The HKLM entry, under UAC, has not been run in CI: the
runners have UAC off. The installer settles a cut-off update at every start too, in every place an
install may be (the folder it runs from included), and removes a recovery copy left where none is cut off.

As administrator, it puts no copy into, and removes none from, a folder a standard user may change (the engine's
`othersCanChange` guard): the next run as that user does it. When the installer cannot put its copy in the install folder, the uninstall entry keeps the commands it had while
their program is there, or else runs the copy that ran, unless that one is in Downloads or a temp folder: then the
entry has no commands until the next run of the installer puts its copy in the folder and completes it.

Its result is `%LOCALAPPDATA%\PortalLauncher\result-<launcher pid>.json`, beside `startup.txt`, written whole or
not at all (a `.part` file, then a rename) as the last thing before it exits, a cancel included:
`{"format":1,"pid":1234,"to":"2.2.0","exit":0,"finished":"2026-12-20T05:01:02Z","error":""}`: the launcher's pid,
the version it applied, the exit code above, when (UTC), and the engine's error code. Fields are only ever added.
The launcher takes it only when pid and to match its hand-over and finished is after it, reads it before the log,
and deletes it. An option it does not know
is logged and passed over.

It starts the installer only after letting go of the lock, which is its main thread's (a mutex belongs to the
thread that took it). Its words are the launcher's: `apply-words.json` in the staging folder, with
`installer/ui/DESIGN.md`'s keys, English for any that are missing; a right-to-left `lang` mirrors the window. The
second line wraps up to three lines, and the window grows about its centre to fit. While a program holds a file it
must replace, the line names it (Minecraft, else the program's own name, else *another program*) and **Cancel**, a
real button that Tab reaches, stops with 3 and leaves the update staged.

Its window (`installer/ui/DESIGN.md`, "PortalUpdate.exe: the window for a launcher update") shows only when all this takes more than a second,
on the monitor Portal was on. It waits for the same lock as the installer, so the two never work on one folder at
once. Its log is `%TEMP%\PortalUpdate.log`. The exit codes are the installer's.

The launcher's own build adds `installer/apply` after `libraries/portal-update` and installs `PortalUpdate.exe`
beside `portallauncher.exe`. There it builds `installer/` as a project of its own (`ExternalProject`), with the
installer's flags and with the C++ runtime and zlib inside the exe. The launcher's flags would take both from
DLLs beside `portallauncher.exe`, and the copy that has stepped aside loads DLLs from System32 only, while it
replaces those very files. CI here builds and tests it and holds it to 1 MB (fail above 2 MB).

## Registration

The same as the full NSIS installer (`program_info/win_install.nsi.in`):

- `HKCU\Software\PortalLauncher` with `InstallDir`.
- The `PortalLauncher` uninstall entry. Its Modify and Uninstall run `PortalLauncherInstaller.exe` in the install folder, and its quiet uninstall is `--uninstall --quiet`.
- The `portallauncher`, `portal`, `modrinth` and `curseforge` URL handlers.
- The `.mrpack` file type and Portal in the "Open with" list for `.zip`.
- The Start menu and desktop shortcuts.

Stale entries are cleaned up as 2.1.1 does: an uninstall entry whose program has gone, and the old one under the `PrismLauncher` key.

`HKCU\Software\PortalLauncher\Update` holds `Auto`, `Channel`, `Pinned` and `LastCheck`, as the contract says.
`HKCU\Software\PortalLauncher\Privacy` holds the play statistics choice of a first install (`Statistics`, and
`StatisticsOffAt` when it was off), which the launcher takes up (`tools/dev/INSTALLER.md`, "Play statistics").

The full installer and this program can each update or remove what the other installed. CI tests both directions (`tests/interop.ps1`).
- Installing over an NSIS install takes it over: `uninstall.exe` goes, and the registration becomes this program's.
- Installing NSIS over this program first runs this program's quiet uninstall. That also removes the `Update` settings, so after the switch they are back to their defaults.

The installer never reads or writes the data folder (`%APPDATA%\PortalLauncher`). Its log, `%TEMP%\PortalLauncherInstaller.log`, writes the profile folder as `%USERPROFILE%` and leaves out the account name.

## Tests

`tests/run.ps1` runs every mode end to end with the real engine and needs no network, on the test builds. CI runs
it as a standard user (`tests/as-standard-user.ps1` makes one for the run), since the runner's own account is an
administrator. Each test runs in a sandbox:
- `PORTAL_INSTALLER_SANDBOX=<folder>` loads a registry hive file from that folder as HKCU, and keeps the shortcuts, the temp folder and the default install folder inside it.
- Only in a sandbox, `PORTAL_INSTALLER_RELEASES=<address>` replaces GitHub and the website with a test server.

Nothing on the PC is touched.

| Tool | What it does |
|---|---|
| `portal-fake-releases` | Serves fake releases from a folder with the engine's own test server, on 127.0.0.1, as GitHub does: redirects, ranges, the release list, `portal-latest.txt`. |
| `portal-stage` | Stages an update as the launcher does, for the `PortalUpdate.exe` tests. |
| `portal-fake-launcher` | The `portallauncher.exe` of the fake releases: a window that closes when asked, or does not (`--stubborn`). A `fake-launcher.mode` file above it makes it start like Portal 2.1.2 and later (`open`, `opening`, `stuck`, `crash`), like an older one (`window`), or vanish. It finds its files from its own folder, since a Portal started through the desktop shell does not get the test's environment. |
| `portal-open-watch` | Opens Portal the way "Open Portal" does and prints what the watch saw. |

Covered:
- the command line and its exit codes;
- a quiet install of an older version, then the update to the newest (only changed files are fetched);
- a repair of damaged and missing files;
- Portal open, including one that will not close: waited for, never ended, and 7;
- `PortalUpdate.exe`: swapping itself, waiting for the launcher, `--relaunch`, closing it while it waits, bad arguments;
- a game (`java.exe`) holding one of Portal's files: the wait, named in the launcher's words from `apply-words.json`, closing it with the update kept staged, and going on once the game ends;
- with `-Window`: a new version that crashes as it starts, and the installer's `--not-opened` screen that follows; the window's 800 x 520 and its 640 x 440 floor;
- opening Portal in every state the watch knows, and an old `startup.txt` that must not count;
- Portal's stale locks;
- an uninstall from the copy in the install folder;
- a folder name with spaces and letters outside ASCII;
- a release from before `portal-files.json`;
- stale entries;
- two installers at once;
- on CI only: not enough space, on a real 24 MB disk.

`-Window` opens the window and measures start-up and memory. `-Interop` installs and removes the NSIS installer on the real HKCU, so it refuses to run anywhere but a CI runner.
