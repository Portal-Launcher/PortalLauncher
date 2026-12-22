# Packaging Portal Launcher

How Portal gets onto package managers, and how each one keeps up with new releases.
The files here are filled in for **2.2.0**, with the sha256 GitHub publishes for each
release asset, so they can be submitted as they are.

| Where | Install command | State | Kept current by |
| --- | --- | --- | --- |
| winget | not out yet (will be `PortalLauncher.PortalLauncher`) | first version goes in by hand | `.github/workflows/publish.yml` (`WINGET_TOKEN`) |
| Scoop, Portal's bucket | `scoop bucket add portal https://github.com/Portal-Launcher/scoop-bucket` then `scoop install portal/portallauncher` | needs the repository | the bucket's own Excavator workflow |
| Homebrew, Portal's tap | `brew install --cask portal-launcher/tap/portal-launcher` | needs the repository | the tap's own Bump workflow |
| Chocolatey | not out yet (the name is free until the first push) | ready | `.github/workflows/publish.yml` (`CHOCO_API_KEY`) |
| AUR | not out yet (the name is free until the first push) | needs an AUR account | `.github/workflows/publish.yml` (`AUR_SSH_KEY`) |
| Flathub | | not possible yet, see below | |

An install command goes in this table, and anywhere else people read, once the package is
out under Portal's own account. Until then the name can be anybody's.

`publish.yml` runs every morning and when started by hand. It finds the newest
published release, and each channel with its secret set gets that release unless it
already has it. A channel without its secret skips itself with a note in the run's
summary, so nothing fails while a channel is not set up.

## Why not the main Scoop buckets and homebrew-cask

- **Scoop Extras and Games** take apps that are "reasonably well-known and widely
  used", which their request form puts at about 100 stars or 50 forks. Prism Launcher
  is in Games. Portal's own bucket works today; move to Games once the repository has
  that following (open an issue there first, as their contributing guide asks).
- **homebrew-cask** asks for 225 stars, 90 forks or 90 watchers when the developer
  submits their own app, and since September 2026 removes casks whose app fails
  Gatekeeper, which an app that is not notarized does. Notarizing needs the Apple
  Developer Program (99 USD a year). Portal's own tap works today; the same cask can
  go to homebrew-cask once both are true.

## What a release looks like

Every file here relies on these names:

- `PortalLauncher-Setup-<version>.exe`: NSIS, per user, no administrator rights,
  installs to `%LOCALAPPDATA%\Programs\PortalLauncher`, silent with `/S`, uninstall key
  `HKCU\...\Uninstall\PortalLauncher` with `DisplayVersion`.
- `PortalLauncher-Windows-MSVC-<version>.zip`: the same files with
  `portallauncher.exe` at the top and the Visual C++ runtime DLLs beside it.
- `PortalLauncher-macOS-<version>.dmg`: `Portal Launcher.app`, universal, macOS 13+.
- `PortalLauncher-Linux-x86_64.AppImage`: the same name in every release.
- No `.sha256` files: every workflow here takes the sha256 from the `digest` GitHub's
  API gives each asset.

Data lives in `%APPDATA%\PortalLauncher`, `~/Library/Application Support/PortalLauncher`
and `~/.local/share/PortalLauncher`, outside every install folder, so a package manager
updating or removing Portal never touches instances.

---

## winget

Identifier `PortalLauncher.PortalLauncher`. Files: `winget/`.

**The first version, once.** winget-pkgs only takes pull requests, and the person
opening the first one signs Microsoft's contributor agreement on it.

1. Fork [microsoft/winget-pkgs](https://github.com/microsoft/winget-pkgs).
2. In the fork, add the three files from `winget/` under
   `manifests/p/PortalLauncher/PortalLauncher/2.2.0/`.
3. Open the pull request titled `New package: PortalLauncher.PortalLauncher version 2.2.0`.

Or on Windows: `winget install Microsoft.WingetCreate`, then
`wingetcreate submit --token <token> packaging\winget`.

A bot installs it as a standard user on a clean Windows machine and scans it with
several antivirus engines; a moderator then approves it. Answers for review:

- Per-user installer (`Scope: user`), never asks for administrator rights.
- Not code signed yet. winget does not require it.
- Installers from 2.2.1 on skip the Visual C++ download in a silent install
  (`program_info/CMakeLists.txt`), since the DLLs ship with Portal. The 2.2.0 Setup
  still runs that download, which asks for administrator rights on a PC without the
  runtime. Prism's installer, which is in winget, does the same; if validation stops
  on it, submit 2.2.1 instead.

**After that:** make a second GitHub account that has only a fork of winget-pkgs and is
not a member of Portal-Launcher. A classic token works on everything its account can
write to, so it must not come from an account that can write to Portal. Set the
repository secret `WINGET_TOKEN` to a classic personal access token of that account with
`public_repo` scope (fine-grained tokens do not work), and the repository variable
`WINGET_FORK_USER` to its name. Publish
opens the update pull request for each release.

## Scoop, Portal's bucket

Files: `scoop-bucket/`, a whole repository.

1. Create a public repository `Portal-Launcher/scoop-bucket`.
2. Copy everything in `scoop-bucket/` to it (`bucket/`, `bin/`, `.github/`, `README.md`).
3. Add the `scoop-bucket` topic to it so it shows up on scoop.sh.

The manifest installs the portable zip and leaves out `PortalUpdate.exe` and the old
updater: with neither, Portal never offers an update of its own (`Flow::way()` is
`None`), and `scoop update portallauncher` does it. The Excavator workflow reads new
releases every four hours, hashes the zip and commits the new manifest.

## Homebrew, Portal's tap

Files: `homebrew-tap/`, a whole repository. Covers macOS, and the AppImage for
Homebrew on Linux.

1. Create a public repository `Portal-Launcher/homebrew-tap` (the `homebrew-` prefix
   is what makes `portal-launcher/tap` work).
2. Copy everything in `homebrew-tap/` to it.
3. On a Mac: `brew install --cask portal-launcher/tap/portal-launcher`.

Homebrew keeps the download quarantined, so the first open still needs Open Anyway,
as the cask's caveat says. The Bump workflow moves the cask to each release once it
has both the dmg and the AppImage.

## Chocolatey

Files: `chocolatey/`. The package downloads the release's own Setup, checks its
sha256 and runs it with `/S`.

1. Make a free account on [community.chocolatey.org](https://community.chocolatey.org)
   and copy the API key from your account page.
2. Add it as the repository secret `CHOCO_API_KEY`.
3. Run Publish. It packs and pushes the newest release.

Every new package, and every version of it until the package is trusted, waits for a
human moderator. Or by hand on Windows: `choco pack`, then
`choco push portal-launcher.2.2.0.nupkg --source https://push.chocolatey.org/ --api-key <key>`.

## AUR

Files: `aur/PKGBUILD`, `aur/.SRCINFO`. Package `portal-launcher-bin`.

The AUR has had new accounts limited since its June 2026 malicious-packages incident,
so registering may not work yet: try [aur.archlinux.org/register](https://aur.archlinux.org/register).
With an account:

1. Make an SSH key just for this, add the public half to the AUR account, and add the
   private half as the repository secret `AUR_SSH_KEY`.
2. Run Publish. Pushing to a package name the AUR does not have yet creates it.

Before the first push it is worth building it once on Arch:
`makepkg -si` in a folder with the PKGBUILD. The package unpacks the AppImage into
`/opt/portal-launcher` (no FUSE needed), puts `portallauncher` on the PATH, installs
the release's desktop entry, icons, metainfo and mime types under Portal's app id, and
leaves out the updaters, since pacman updates it.

## Flathub: not possible yet

Three of Flathub's rules (docs.flathub.org/docs/for-app-authors/requirements) stand
in the way today:

- **AI.** "Flathub manifests must not contain AI-generated or AI-assisted content",
  "AI tools or agents must not open or automate Flathub submission pull requests",
  and other AI-generated material in the app must be disclosed. The manifest and the
  pull request have to be written by a person. The draft manifest that used to sit
  here was removed for that reason.
- **Forks.** "Multiple submissions of a forked app with minimal changes" are turned
  down unless the fork has its own established userbase.
- **History.** Apps that "have only existed for a very short period of time" are
  generally turned down. Portal's repository dates from August 2026.

When those are met: Flathub builds from source only (no AppImage repack), with no
network during the build, so the manifest lists every dependency as a source, as
[flathub/org.prismlauncher.PrismLauncher](https://github.com/flathub/org.prismlauncher.PrismLauncher)
does. Build with `-DLauncher_BUILD_PLATFORM=flatpak` and leave `Launcher_BUILD_ARTIFACT`
empty so no updater is built. The metainfo also needs screenshots (from a tag or commit
URL) and release notes, which `program_info/io.github.portal_launcher.PortalLauncher.metainfo.xml.in`
does not have yet. The app id `io.github.portal_launcher.PortalLauncher` is valid.

## Snap and nixpkgs

Not worth it yet. Prism's own snap is a community build stuck on the beta channel.
`flake.nix`, `default.nix` and `nix/` are still upstream Prism's and need rebranding
before Nix is worth doing.

---

## When a release goes out

1. Publish the release on GitHub.
2. Nothing else. Within a day Publish sends it to winget, Chocolatey and the AUR, the
   bucket picks it up within four hours and the tap within six. To go sooner, run
   Publish by hand.
