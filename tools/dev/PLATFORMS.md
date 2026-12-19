# Linux and macOS

Linux and macOS are **switched off** in `.github/workflows/build.yml`: the matrix
entries for `ubuntu-24.04` and `macos-26` are commented out in both the build job and
the test job. They were paused for the 2.1.0 release. Everything else for them is on
the branch: the code and test fixes, the packaging actions, the packaged-app check and
the release handling. Windows is unchanged and green.

The work was on the `all-platforms` branch, CI runs 50472851951 to 50482448046.

## Where each platform stands

| | Build | Tests | Package | Packaged app opens the new interface |
|---|---|---|---|---|
| Windows | green | green (106/106) | unchanged | unchanged (ShellSmoke) |
| Linux x86_64 | green | **green, 106/106** (run 50479397185, 7c5d6a006) | AppImage and tarball made | **failed** at 7c5d6a006; fix in 33f378422 not run yet |
| macOS universal | green | 3 failed at 1c1d0eb0c; fixes in 7c5d6a006 not run on a Mac yet | dmg made, arm64 + x86_64 | **passed** at 1c1d0eb0c (run 50475626243), to be checked again with the stricter check |

### Linux: still broken, or not yet known to work

Step **Package (Linux) > Check the AppImage opens the new interface**, run 50479397185
(commit 7c5d6a006). The AppImage stopped before it showed a window:

```
qt.qpa.plugin: Could not find the Qt platform plugin "xcb" in ""
This application failed to start because no Qt platform plugin could be initialized.
shell: the launcher exited by itself with code 134 after 1s
```

The cause: sharun keeps Qt's plugins under `shared/lib` at the path they had on the
runner (`shared/lib/home/runner/work/PortalLauncher/Qt/6.11.2/gcc_64/plugins`), because
aqt's Qt is not in a folder it knows, and nothing told Qt to look there. Commit
33f378422 writes `Plugins = <that folder>` into both qt.conf files and stops if sharun
did not bring `platforms/libqxcb.so`. That run was cancelled before it got there, so
this is **not verified**.

Untested after that, in the order they would turn up:

1. **WebEngine's sandbox.** Chromium's renderer wants unprivileged user namespaces.
   Ubuntu 24.04 can restrict them (`kernel.apparmor_restrict_unprivileged_userns=1`),
   and an AppImage cannot use the setuid sandbox. If the check's web probe fails with
   "No usable sandbox" or `PORTAL_WEB_PROBE renderer ended`, the next thing to try is
   to look in `main.cpp` (before `QtWebEngineQuick::initialize()`) whether a user
   namespace can be made, and set `QTWEBENGINE_DISABLE_SANDBOX=1` only when it cannot.
   Setting it for everyone would be the easy and the wrong fix.
2. **OpenGL under Xvfb.** The check installs `libgl1-mesa-dri` for llvmpipe. If Qt Quick
   cannot make a context with what sharun bundled, the log says "could not draw".
   Look at which `libGL*`/`libEGL*` ended up in `shared/lib` (the step prints the
   whole AppDir in a group).
3. **`--appimage-extract`.** The check unpacks the AppImage rather than mounting it (no
   FUSE on the runner). It worked at 7c5d6a006.

### macOS: still to confirm

- **Tests.** At 1c1d0eb0c (run 50475626243) three failed. All three are fixed in
  7c5d6a006 and pass on Linux, but that run was cancelled before macOS's tests finished:
  - `SettingsBackend::anArchivedInstanceComesBackAsItWas`: "The archive could not be
    unpacked". libarchive's `ARCHIVE_EXTRACT_SECURE_SYMLINKS` refuses any path with a
    symbolic link in it, and on macOS `/var` (where every temporary folder lives) is one.
    This is a real bug, not only in tests: it also hits `/home` on Fedora's atomic
    desktops and instances folders linked to another drive. `MMCZip::extractSubDir` now
    writes under the target's real path (not on Windows, whose writer does not do this check).
  - `SyncEngine::keyModifiersTravelOnlyToLoadersThatReadThem`: the test kept a pointer into
    a `Plan` that had already been freed. It passed on MSVC and GCC by luck.
  - `PlayFlow::readsFilesAndPackAddresses`: Windows paths, see below.
- **The packaged-app check.** It passed at 1c1d0eb0c (first frame in 2.3 s, WebEngine showed
  the probe page, `lipo` arm64 x86_64). But install-qt-action had left `QML2_IMPORT_PATH`
  and `QT_PLUGIN_PATH` pointing at the runner's Qt, which could have covered for a missing
  module. 33f378422 unsets those in `smoke-packaged-app.sh`, and adds an `otool -L` check
  that no library in the bundle loads anything from outside it. Neither has run yet.
- **Not verifiable in CI:** real Apple hardware, the Intel half on an Intel Mac, and
  Gatekeeper. The app is ad-hoc signed, so it runs on Apple Silicon. A downloaded copy
  still needs right-click > Open the first time, because it is not notarised.

## What was changed

### For both

- **Natural sort under the C locale.** CI runs with `LANG=C.UTF-8`. For the C locale,
  Qt's `QCollator` ignores numeric mode and gives empty sort keys, so "Pack 10" came
  before "pack 2" (ShellLibraryView, ExportFiles). `StringUtils::naturalCollator()`
  collates the C locale as English, and every place that set up a numeric collator by
  hand uses it (LibraryView, ExportTree, CliLibrary, InstanceList, InstanceProxyModel).
- **Paths the way each system writes them:**
  - `Onboarding::shortPlace` reads `~/.local/share/PrismLauncher`, not a whole raw path.
  - `programCandidates` looks for app bundles in /Applications and ~/Applications on a Mac.
    On Linux it looks for nothing, because an ELF file carries no icon.
  - `pathDrive` treats everything as hanging from `/`.
  - `readPasted` takes `/…` and `~/…` (a drive letter is no path there).
  - The tests check each system's own way. Rules that only exist on Windows stay
    Windows-only, with the reason written in the test: backslashes in `isSharedPath`,
    GPU-preference path normalising, and a file held open being Busy (elsewhere a name
    can be swapped under an open file, so it is Linked).
  - `RuntimeLoaderInjection` used a `C:/…` layer folder. Its `:` is the list separator
    outside Windows, so FML would have split it.
- **AppImage update file.** `release.yml` publishes `PortalLauncher-Linux-x86_64.AppImage.zsync`
  next to the AppImage. AppImageUpdate needs it, and the AppImage's update information
  points at it. Without it the in-app update on Linux could never work. It fails the
  release if an AppImage comes without its zsync. Windows and `portal-latest.txt` are untouched.
- **Release notes** (`write-release-body.py`) say how each platform updates.

### Linux packaging (`.github/actions/package/linux/action.yml`)

- `deploy-qml-modules.py` asks Qt's `qmlimportscanner` what the interface imports.
  It copies exactly those modules into `qml/`, the way windeployqt/macdeployqt `-qmldir`
  do, and hands their plugins to sharun. Nothing did this before, so a Linux package
  would have fallen back to the classic window. It only insists on modules the interface
  imports itself (Qt's own modules also list libraries such as `QtQuickControls2`).
- WebEngine's `QtWebEngineProcess`, `resources/` and `qtwebengine_locales` are bundled.
- `qt.conf` in `bin/` and `shared/bin/` names the QML, plugin, helper and data folders.
- Updater on Linux: from an AppImage the launcher runs the bundled AppImageUpdate, which
  needs the zsync above. `validReleaseArtifacts` accepts `PortalLauncher-Linux-x86_64.AppImage`
  (it ends in appimage, names linux, and is neither arm64 nor portable).

### macOS packaging (`.github/actions/package/macos/action.yml`, `launcher/CMakeLists.txt`)

- OpenSSL builds with `no-asm` for the `universal-osx` triplet. Its x86_64 assembly broke
  the arm64 half, so the configure step failed.
- macdeployqt gets `-qmldir=launcher/qml`. The bundle's `qt.conf` says
  `Plugins = PlugIns` and `QmlImports = Resources/qml`. Before, Prism's install step
  overwrote it with a blank one.
- `QtWebEngineProcess.app` is signed with `program_info/WebEngineProcess.entitlements`
  (JIT, unsigned executable memory, library validation off), inside-out. Under the
  hardened runtime the renderer cannot start without them.
- Before signing, the action checks the bundle has the QML modules, qt.conf, the cocoa
  plugin and the WebEngine helper, and that it is universal.
- **Updates on a Mac.** No updater binary is built and there is no Sparkle appcast, yet
  `UPDATER_ENABLED` was true. So Settings showed an update row that could never work.
  Now `updaterEnabled()` is false on macOS without Sparkle. Settings > General >
  "Check for updates" (`SettingsSourceUpdate`, way `download`) says when a release is
  out and opens `PortalLauncher-macOS-<ver>.dmg` from that release. `release.yml`
  already publishes that name.

### The packaged-app check (`.github/scripts/smoke-packaged-app.sh`)

This runs on both platforms as the last packaging step. The AppImage is unpacked and
run under Xvfb; the `.app` is copied out of the dmg and run. It does two runs, each
with a throwaway data folder (update checks off):

1. The real interface has to log `scene loaded` and `first frame`. It must not fall
   back to the classic window or log a missing module, plugin or broken binding.
2. A probe window, loaded with `PORTAL_QML_DIR`, imports every Qt module the
   interface's QML imports anywhere (pages load lazily, so run 1 cannot see them all).
   It shows a page in WebEngine, as Discover does.

## Switching them back on

1. In `.github/workflows/build.yml`, uncomment the `ubuntu-24.04` and `macos-26` entries.
   Do it in **both** the build matrix and the test matrix. The test job already sets
   `MACOSX_DEPLOYMENT_TARGET` from the matrix and `QT_QPA_PLATFORM=offscreen` on Linux.
2. Push the branch and run `./ci.sh dispatch <branch>`, then work through the list
   above: the Linux packaged-app check first, then macOS tests and its check.
3. A full run takes about 40 minutes; the macOS build is the long one.
4. Nothing in `release.yml` needs to change. It publishes the AppImage, its zsync and the
   dmg next to the Windows files whenever the build produced them.
