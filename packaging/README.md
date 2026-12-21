# Packaging Portal Launcher

Reference copies of the package manager manifests, and what to do with each
one. No build reads these files: every package manager keeps its own
repository, and this folder keeps the definitions next to the source so they
are reviewed with it and easy to copy when a release goes out.

Every file here is filled in for **2.2.0**, with the real sha256 of each
release asset, so it can be submitted as it is.

| Where | Who it reaches | Install command once accepted | Kept up to date by |
| --- | --- | --- | --- |
| winget | Windows 10 and 11, built in | `winget install PortalLauncher.PortalLauncher` | `.github/workflows/publish.yml` |
| Scoop, Games bucket | Windows power users | `scoop bucket add games` then `scoop install games/portallauncher` | Scoop's own bot |
| Chocolatey | Windows | `choco install portal-launcher` | by hand |
| AUR | Arch, Manjaro, EndeavourOS, SteamOS | `yay -S portal-launcher-bin` | by hand |
| Homebrew, Portal's own tap | macOS and Linux | `brew install --cask portal-launcher/tap/portal-launcher` | by hand |
| Flathub | Every Linux desktop, the Steam Deck | `flatpak install flathub io.github.portal_launcher.PortalLauncher` | by hand |

Order to do them in: **winget, Scoop, AUR, Chocolatey, Homebrew, Flathub.**
winget and Scoop take minutes and cover most players. Flathub is real work.

What the release looks like, which every manifest relies on:

- `PortalLauncher-Setup-<version>.exe`: NSIS installer, per user, no
  administrator rights, installs to `%LOCALAPPDATA%\Programs\PortalLauncher`,
  silent with `/S`, uninstall key `HKCU\...\Uninstall\PortalLauncher`.
- `PortalLauncher-Windows-MSVC-<version>.zip`: the same files with
  `portallauncher.exe` at the top, Visual C++ runtime DLLs included.
- `PortalLauncher-macOS-<version>.dmg`: `Portal Launcher.app`, universal
  (Apple silicon and Intel), macOS 13 or newer.
- `PortalLauncher-Linux-x86_64.AppImage`: no version in the name.
- The release has no separate `.sha256` files. The sha256 of every download is
  in the release notes, and GitHub shows one beside each asset.

Portal keeps its data in `%APPDATA%\PortalLauncher`,
`~/Library/Application Support/PortalLauncher` and `~/.local/share/PortalLauncher`,
outside every install folder, so uninstalling or updating through a package
manager never touches instances.

---

## winget

Package identifier `PortalLauncher.PortalLauncher`. Files: `winget/`.

**First submission, once.** winget-pkgs only takes pull requests from a fork:

1. Fork [microsoft/winget-pkgs](https://github.com/microsoft/winget-pkgs) on GitHub.
2. In your fork, add the three files from `winget/` under
   `manifests/p/PortalLauncher/PortalLauncher/2.2.0/`. GitHub's "Add file"
   button can create the folders as you type the path.
3. Open the pull request with the title `New package: PortalLauncher.PortalLauncher version 2.2.0`.

Or, on Windows: `winget install Microsoft.WingetCreate`, then
`wingetcreate submit --token <token> packaging\winget`.

A bot installs it in a clean Windows machine and scans it. Things a reviewer may
ask about:

- It is a per-user installer (`Scope: user`), so it never asks for
  administrator rights. A silent install skips the Visual C++ download, since
  the DLLs ship with Portal.
- The installer is not code signed yet. That is allowed. "Built in public by
  GitHub Actions, with a build provenance attestation on every release" is a
  good answer.

**Every release after that:** `.github/workflows/publish.yml` opens the update
pull request. It needs a repository secret `WINGET_TOKEN`: a classic personal
access token with `public_repo` scope, from the account that forked
winget-pkgs. Release events do not start Actions in this repository, so run
the Publish workflow by hand with the tag once a release is public.

## Scoop, Games bucket

Files: `scoop/portallauncher.json`. Prism Launcher lives in the same bucket
(`games/prismlauncher`), which is where Minecraft players look.

1. Fork [ScoopInstaller/Games](https://github.com/ScoopInstaller/Games).
2. Add `scoop/portallauncher.json` as `bucket/portallauncher.json`.
3. Open the pull request with the title `portallauncher: Add version 2.2.0`.

The manifest installs the portable zip and leaves out `PortalUpdate.exe` and
the old updater, so Scoop is what updates Portal. After it is merged, the
bucket's bot reads new GitHub releases (`checkver`), downloads the zip and
works out its sha256 itself (`autoupdate`), so later releases need nothing.

## Chocolatey

Files: `chocolatey/`. Needs a free account on
[community.chocolatey.org](https://community.chocolatey.org) and its API key.
On Windows with Chocolatey installed:

```
cd packaging\chocolatey
choco pack
choco apikey --key <your key> --source https://push.chocolatey.org/
choco push portal-launcher.2.2.0.nupkg --source https://push.chocolatey.org/
```

The package downloads the official installer from the GitHub release and checks
its sha256, so nothing is re-uploaded. A new package goes through automatic
checks and then a human moderator, which can take a while. Each release: change
the version in the `.nuspec`, the URL and `checksum64` in
`tools/chocolateyinstall.ps1`, then pack and push again.

## AUR

Files: `aur/PKGBUILD` and `aur/.SRCINFO`. Package `portal-launcher-bin`.

Needs an [AUR account](https://aur.archlinux.org/register) with your SSH public
key added. On Arch (or in an Arch container):

```
git clone ssh://aur@aur.archlinux.org/portal-launcher-bin.git
cp packaging/aur/PKGBUILD portal-launcher-bin/
cd portal-launcher-bin
makepkg --printsrcinfo > .SRCINFO
makepkg -si          # builds and installs it once, to check it starts
git add PKGBUILD .SRCINFO
git commit -m "portal-launcher-bin 2.2.0"
git push
```

The package unpacks the AppImage into `/opt/portal-launcher`, so it needs no
FUSE, puts `portallauncher` on the PATH, and installs the release's own desktop
entry, icons, metainfo and mime types under Portal's app id. Its updaters are
left out, since pacman updates it. Each release: change `pkgver`, put the new
AppImage's sha256 in `sha256sums` (the LICENSE line changes only if the licence
does), regenerate `.SRCINFO`, push.

## Homebrew, Portal's own tap

Files: `homebrew/portal-launcher.rb`. Covers macOS and, through Homebrew on
Linux, the AppImage too.

The main [homebrew-cask](https://github.com/Homebrew/homebrew-cask) list turns
down apps whose GitHub repository has few stars, forks or watchers, and is
removing casks that macOS Gatekeeper rejects, which an app that is not
notarized is. So the way in for now is a tap: a public repository of Portal's
own, which Homebrew installs from by name.

1. Create a public repository `Portal-Launcher/homebrew-tap`. The `homebrew-`
   prefix is what lets people type `portal-launcher/tap`.
2. Add `homebrew/portal-launcher.rb` to it as `Casks/portal-launcher.rb`.
3. Check it on a Mac: `brew install --cask portal-launcher/tap/portal-launcher`.

Each release: change `version` and both `sha256` lines. Once the macOS build is
notarized and the repository has a following, submit the same cask to
homebrew-cask.

## Flathub

The most work of all of them.

**The app id is Portal's own now.** It is `io.github.portal_launcher.PortalLauncher`
(`program_info/CMakeLists.txt`), with the `program_info/` desktop, metainfo,
mime, icon and svg files named to match, and the AppImage step of
`.github/actions/package/linux/action.yml` updated. It used to be
`org.prismlauncher.PrismLauncher`, which Flathub would have rejected (a domain
we do not control) and which would have collided with Prism's own entry.

Things worth knowing about that id:

- `Launcher_AppID` reaches exactly one place in the code,
  `BuildConfig.LAUNCHER_APPID`, which is used for `setDesktopFileName` and for
  the flatpak shortcut command. Both are Linux and macOS only.
- It does **not** touch the data folder. That is `Launcher_CommonName`
  (`PortalLauncher`). Up to 2.0.1 it was `PrismLauncher`, so Portal shared
  Prism's data folder; on first start Portal now offers to copy that folder
  into its own and leaves the old one alone. Prism instances can still be
  brought over any time with "Import from another launcher".
- Windows is completely unaffected. Nothing on Windows reads the app id.
- The underscore is not a typo: Flathub derives the id from the GitHub account
  that owns the Pages site, and normalises the hyphen in `Portal-Launcher` to
  an underscore. Worth confirming with the reviewers on the submission PR
  rather than guessing, since the id cannot be changed afterwards.

Once that is done, `flathub/io.github.portal_launcher.PortalLauncher.yml` is a
starting point, not a working manifest. The realistic path is to fork
[flathub/org.prismlauncher.PrismLauncher](https://github.com/flathub/org.prismlauncher.PrismLauncher),
swap the id, source and metadata for Portal's, keep their module files (cmark,
tomlplusplus, libdecor, glfw with its Wayland patches, gamemode), build it with
`flatpak-builder` on a Linux machine until it runs, and only then open the
submission pull request at
[flathub/flathub](https://github.com/flathub/flathub). Their manifest exists
because this program needs all of that to work in a sandbox, and rebuilding
that knowledge from scratch would be wasted effort.

## nixpkgs

`flake.nix`, `default.nix` and `nix/` are still upstream Prism's, and
`.github/workflows/nix.yml` no longer runs on its own for that reason. Worth
picking up after Flathub, not before.

---

## When a release goes out

1. Publish the release on GitHub.
2. Run the Publish workflow with the tag: it opens the winget update.
3. Scoop updates itself.
4. Chocolatey, AUR and the Homebrew tap each need the version and sha256
   changed and pushed. Each takes a couple of minutes.
