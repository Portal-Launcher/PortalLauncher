# Linux and macOS

Every build makes Linux next to Windows, and tests both: `.github/workflows/build.yml`
has `ubuntu-24.04` next to `windows-2022`, and `test-one.yml` runs the tests. A Windows or
Linux test that fails stops a release.

**No tests run on a Mac, and no ordinary build asks GitHub for one.** GitHub seldom has a
Mac free, and nobody here owns one. That is the owner's decision (2026-12-27): do not start
Mac jobs, wait for them or look for Mac faults on your own. Players report what is wrong
on a Mac, and that is then put right.

Every release still has its Mac download, and `release.yml` builds it. When GitHub had no
Mac for it, "Re-run failed jobs" on the release's run starts it again and keeps what the
others made. `with-mac` on a Build run started by hand builds it outside a release.

| | What people download | How it updates |
|---|---|---|
| Windows | `PortalLauncher-Setup-<ver>.exe`, `PortalLauncher-Windows-MSVC-<ver>.zip` | the update engine and `portal-files.json` (libraries/portal-update) |
| Linux x86_64 | `PortalLauncher-Linux-x86_64.AppImage` (one name in every release) | appimageupdatetool (AppImageUpdate without a window), from `PortalLauncher-Linux-x86_64.AppImage.zsync` in the newest release |
| macOS 13+, Apple silicon and Intel | `PortalLauncher-macOS-<ver>.dmg`, one universal app | Portal says when a release is out, and Settings > General > Check now asks at once; both download its dmg (no Sparkle feed yet) |

## What CI checks

- **Tests.** The same tests on Windows and Linux, none on macOS (above). Time budgets (the cape, settings search and sync
  planning) are only checked in optimized builds: pull requests build Debug.
- **The packaged app opens the new interface** (`.github/scripts/smoke-packaged-app.sh`).
  The AppImage is unpacked and run under Xvfb; the `.app` is copied out of the dmg and run.
  It must load the scene, draw a frame and show a page in WebEngine.
- **Linux:** the AppImage's update information names the release's `.zsync`, the `.zsync`
  describes the file, and `appimageupdatetool.AppImage`, the updater and the menu entry are inside.
- **macOS, when its download is built:** the bundle has the QML modules, `qt.conf`, the cocoa plugin and WebEngine's
  helper, is universal, and loads nothing from outside itself. Only the SQLite Qt Sql driver
  is kept (the Modrinth App import), as on Windows.

- **Played, once for each release when it is published, and by hand before that:** `platform-check.yml` opens the packages people download on a real desktop session,
  starts real games in them and takes pictures ([tools/platform](../platform/README.md)).

## The Linux AppImage on a desktop

An AppImage has no installer, so the launcher does what the Windows installer does for
the Start menu: on every start it writes or refreshes
`~/.local/share/applications/io.github.portal_launcher.PortalLauncher.desktop` with the
AppImage's path, copies its icons and the `.mrpack` type, and makes Portal the app for
`modrinth://`, `curseforge://`, `portal://` and `portallauncher://` links where no app is set
(`launcher/DesktopIntegration.*`). It never touches an entry it did not write, leaves
AppImageLauncher's and Gear Lever's entries alone, and does not bring back an entry
somebody deleted. `PORTAL_NO_DESKTOP_ENTRY=1` turns it off.

## macOS signing

The app is ad-hoc signed and not notarized: there is no Apple Developer account. On Apple
silicon it runs, but the first open of a downloaded copy is refused until the person allows
it under System Settings > Privacy & Security > Open Anyway (on macOS 13 and 14,
Control-click > Open). Notarizing needs a paid Apple Developer Program membership; the
`APPLE_CODESIGN_*` and `APPLE_NOTARIZE_*` secrets then make `package/macos` sign with a
Developer ID and notarize, and the warning goes away.

## Adding Linux and macOS to a release that went out without them

A new release does not wait for its Mac download. The release tag also starts
`add-to-release.yml`, which builds only that, waits until the release is published and adds
it. If that run fails, the release stays as it is and the failed job can be run again.

By hand, for an older release:
`add-to-release.yml` (workflow_dispatch, input `tag`) builds both for that version
(`build.yml`'s `for-release`), attaches them with build provenance, writes the release
notes' download sections and checksums again, and checks that nothing Windows updates
from changed. Then it runs `check-updates.yml`, which can also be run alone for any
release: an older AppImage updates itself to the published one, the Mac download address
answers, and `portal-latest.txt` and the zip's checksum match the release.

AppImageUpdate looks up the newest release through GitHub's API without signing in, and
the API turns away CI runners that share an address once they have asked too often. When
that happens the check makes the same update with zsync2 (the library inside
AppImageUpdate) from the `.zsync` address directly, and still needs the exact published
file at the end. A person's own computer is not turned away like that.

## Not verifiable in CI

Real Apple hardware beyond the runner, the Intel half on an Intel Mac, Gatekeeper on a
downloaded copy, and a real Linux desktop (the menu entry is unit tested,
`tests/DesktopIntegration_test.cpp`).
