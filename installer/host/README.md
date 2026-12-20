# installer/host: PortalLauncherInstaller.exe

The Windows program of the Portal Installer (`tools/dev/INSTALLER.md`). One small, statically linked Win32
program, about 1.5 MB, that runs without administrator rights. It installs, updates, changes version,
repairs and removes Portal Launcher, and it applies the updates the launcher downloads for itself. The page
it shows is `installer/ui/`. The work is done by the update engine, `libraries/portal-update/`.

```
cmake -S installer -B build/installer -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/installer
installer\host\tools\build.ps1                 the same, from a plain PowerShell (finds Visual Studio)
installer\host\tests\run.ps1 -Exe build\installer\host\PortalLauncherInstaller.exe [-Window]
```

## How it is put together

| File | What it does |
|---|---|
| `main.cpp` | Starts up. Handles one instance at a time, `--quiet`, `--apply`, and the native window used when there is no WebView2. |
| `args.*` | The command line and the exit codes. |
| `operations.*` | Install, uninstall, apply and the folder checks, on top of the engine. The window, the native window and `--quiet` all call these. |
| `registration.*` | Everything Windows is told: the uninstall entry, the URL handlers, the file types, shortcuts, the `Update` settings, and stale entries. |
| `host.h`, `host_window.cpp` | The window: frameless, round on Windows 11 with the system's shadow, per-monitor DPI, dragging, closing. |
| `host_webview.cpp` | WebView2. The page is served from memory, and everything a browser adds is turned off. |
| `host_bridge.cpp` | The bridge between the page and the engine. Engine work runs on `worker.*`. |
| `progress_window.*` | The small Direct2D window used for `--apply` and when there is no WebView2. |
| `frame.*`, `system_info.*` | The frame, the look (dark or light, accent, contrast, motion, sounds) and the page's colours. |
| `pack.*`, `tools/pack.cpp` | The page, packed at build time into one XPRESS-compressed resource, unpacked while the window starts. |
| `places.*` | Known folders, and the sandbox the tests use. |
| `res/` | Version information, icon and manifest (per-monitor v2, long paths, asInvoker, UTF-8 code page). |

### Start-up

1. WebView2's browser process takes longest to start and needs no window, so it starts first.
2. The window is created and painted in the page's own window colour, `#0b0911` (dark) or `#f3f0f8` (light). In high contrast it uses the system's colour. CI measures this first paint at under 300 ms.
3. The page's files are unpacked on another thread meanwhile.
4. WebView2 runs over a transparent background and stays hidden until the page has loaded. The page is the same colour as the window behind it, so there is no white frame and no visible change.
5. Each step is logged with its time since start: `backdrop painted`, `browser started`, `web view made`, `first file asked for`, `page shown`.

### WebView2 in a release build

- No dev tools, context menu, zoom, browser keys, autofill, swipe or status bar. `-DPORTAL_INSTALLER_DEVTOOLS=ON` turns dev tools and the context menu back on for development.
- Requests go to `https://installer.invalid/`, which is never resolved: every one is answered from the pack, with a strict Content-Security-Policy.
- The page cannot navigate away. Links go through the bridge's `open`, which only accepts portallauncher.com and the project's GitHub pages, and hands them to the browser.
- The data folder is `%TEMP%\PortalLauncherInstaller.<pid>.webview`. It is removed when the window closes.

### Choices worth knowing

- **No WebView2 runtime → the native window, not a download.** The runtime is part of Windows 11 and comes with Edge on Windows 10, so this is rare. The native window runs the same engine with the same folder and registration, so the install is identical. The alternatives were worse: downloading the full Setup makes a different kind of install from a second file, and bootstrapping the runtime adds about 150 MB and a UAC prompt.
- **No Mica.** The page is opaque to every edge (`installer/ui/DESIGN.md`). A translucent backdrop would only show for the moment before the page draws, and then jump to the page's colour. The window paints that colour instead, so the switch cannot be seen.
- **A fixed size.** The window is 800 × 520 DIPs, and smaller on a small screen, down to 640 × 440. It has no maximize and does not snap to half the screen, because the page is laid out for that size. It can still be dragged (with Windows' own move, so it changes monitors and scale properly), minimized and moved with the keyboard.
- **`--apply` uses the native window, not the page.** A swap usually finishes in under a second, and starting a browser for it would cost more than the swap. The window shows only after the swap has taken one second, in the page's colours.
- **Engine folder.** Staged updates live in `<install>\.portal-update\<version>\`, as the engine does it. After an install, update or `--apply`, the launcher's `.portal-update\staged.json` and any update staged against the old version are discarded.

## Command line

```
PortalLauncherInstaller.exe                       the window: install, or Modify when run from the install
  --version 2.1.0                                 that version instead of the newest
  --dir <folder>                                  install there (a full path)
  --quiet                                         no window; the exit code says how it went
  --repair [--pid <launcher pid> [--relaunch]]    waits for the launcher to close first
  --uninstall
  --apply <staging> --pid <launcher pid> [--relaunch]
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
| 11 | the folder cannot be used: a relative path is code 2; this covers network, system, OneDrive, read-only or a file |
| 12 | the test sandbox could not be set up |

`--apply`:
- It waits up to 30 s for the launcher's process to exit, and lets helpers left in the install folder close.
- It swaps the staged files in, all or nothing, then brings the registration up to date.
- With `--relaunch` it starts Portal again: the new version, or the old one if the swap was rolled back.

When Portal is open, a quiet run asks it to close and ends it after 10 s. The window instead shows the page's "Close Portal" screen and carries on by itself once Portal has closed.

## Registration

The same as the full NSIS installer (`program_info/win_install.nsi.in`):

- `HKCU\Software\PortalLauncher` with `InstallDir`.
- The `PortalLauncher` uninstall entry. Its Modify and Uninstall run `PortalLauncherInstaller.exe` in the install folder, and its quiet uninstall is `--uninstall --quiet`.
- The `portallauncher`, `portal`, `modrinth` and `curseforge` URL handlers.
- The `.mrpack` file type and Portal in the "Open with" list for `.zip`.
- The Start menu and desktop shortcuts.

Stale entries are cleaned up as 2.1.1 does: an uninstall entry whose program has gone, and the old one under the `PrismLauncher` key.

`HKCU\Software\PortalLauncher\Update` holds `Auto`, `Channel`, `Pinned` and `LastCheck`, as the contract says.

The full installer and this program can each update or remove what the other installed. CI tests both directions (`tests/interop.ps1`).
- Installing over an NSIS install takes it over: `uninstall.exe` goes, and the registration becomes this program's.
- Installing NSIS over this program first runs this program's quiet uninstall. That also removes the `Update` settings, so after the switch they are back to their defaults.

The installer never reads or writes the data folder (`%APPDATA%\PortalLauncher`). Its log, `%TEMP%\PortalLauncherInstaller.log`, writes the profile folder as `%USERPROFILE%` and leaves out the account name.

## Tests

`tests/run.ps1` runs every mode end to end with the real engine and needs no network. Each test runs in a sandbox:
- `PORTAL_INSTALLER_SANDBOX=<folder>` loads a registry hive file from that folder as HKCU, and keeps the shortcuts, the temp folder and the default install folder inside it.
- Only in a sandbox, `PORTAL_INSTALLER_RELEASES=<address>` replaces GitHub and the website with a test server.

Nothing on the PC is touched.

| Tool | What it does |
|---|---|
| `portal-fake-releases` | Serves fake releases from a folder with the engine's own test server, on 127.0.0.1, as GitHub does: redirects, ranges, the release list, `portal-latest.txt`. |
| `portal-stage` | Stages an update as the launcher does, for the `--apply` tests. |
| `portal-fake-launcher` | The `portallauncher.exe` of the fake releases: a hidden window that closes when asked, or does not (`--stubborn`). |

Covered:
- the command line and its exit codes;
- a quiet install of an older version, then the update to the newest (only changed files are fetched);
- a repair of damaged and missing files;
- Portal open, including one that will not close;
- `--apply` with `--relaunch`;
- an uninstall from the copy in the install folder;
- a folder name with spaces and letters outside ASCII;
- a release from before `portal-files.json`;
- stale entries;
- two installers at once;
- on CI only: not enough space, on a real 24 MB disk.

`-Window` opens the window and measures start-up and memory. `-Interop` installs and removes the NSIS installer on the real HKCU, so it refuses to run anywhere but a CI runner.
