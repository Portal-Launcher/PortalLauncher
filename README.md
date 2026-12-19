<p align="center">
  <img alt="Portal Launcher" src="/program_info/PortalLauncherBanner2.png" width="55%">
</p>

<h1 align="center">Portal Launcher</h1>

<p align="center">
  Portal Launcher is an <b>open-source Minecraft launcher</b> for sharing and automatically syncing modpacks <b>with friends</b>.<br />
  Built on <a href="https://prismlauncher.org"><b>Prism Launcher</b></a>, Portal adds <b>Modrinth Shared Instances</b>, automatic modpack syncing, a friends list, CurseForge and Modrinth browsing, safer mod updates, and multiplayer-focused tools.
  <br /><br />
  Share a Minecraft modpack once, update it whenever you want, and Portal keeps everyone on the same <b>mods, configs, Minecraft version, and mod loader</b> automatically.
  <br /><br />
  Portal Launcher is a <b>fork</b> of Prism Launcher and is <b>not endorsed by or affiliated with</b> the Prism Launcher project.
</p>

## Why does this exist?

Prism Launcher is a great launcher, but playing the same modpack with friends still means sending zips around, or everyone updating by hand and hoping the versions match. Modrinth built an official Shared Instances service for the Modrinth App; Portal brings that same service to a Prism-style launcher, along with a friends panel and the tools that make a shared pack easy to keep running. Packs shared from Portal work with the Modrinth App and vice versa, because it is the same service underneath.

## Differences from Prism Launcher

- **A new window.** Portal opens on Home, with a Library, Discover, a Wardrobe and Friends beside it, and Ctrl+K finds anything: instances, worlds, servers, installed mods, settings, friends. Each instance is one page with Overview, Content, Worlds, Servers, Screenshots, Logs and Settings. The classic Prism window still ships with it: start Portal with `--classic`.
- **Modrinth Shared Instances, built in.** Share any instance from its Share button and push an update whenever you change it. Friends' copies sync before they play: mods, configs, the pack icon, and Minecraft or loader version bumps. You are told when you have changes that are not pushed yet, members see what changed before they take an update, and they can leave out the mods you marked optional.
- **Invites that just work.** Invite friends from the share dialog or send a `modrinth.com/share` link. Paste a link anywhere in Portal and it is picked up, and `portal://` links open the launcher.
- **Friends.** See your shared packs, pending invites and which of your Modrinth friends are in game, and join what they are playing in one press.
- **Discover.** Modrinth and CurseForge side by side for modpacks, mods, resource packs, shaders and data packs, with real project pages (description, gallery, versions, changelog, and what a modpack contains) and an install queue you can keep browsing behind.
- **Favorites.** Star anything, sort your favorites into lists, and add a whole list to an instance in one go. Lists can be saved as a file and opened on another PC.
- **Mod updates you can read first.** A review shows what each update changes. Update everything or pick, hold a mod at a version, skip a version, and undo any change from the Content tab's History.
- **A way out of a crash.** When the game crashes the instance says what to try: more memory, the right Java, a missing mod, an update, undoing the last update, going back to the last set of mods that worked, or turning one mod off. If none of that fits, "Find the mod that breaks it" narrows it down test by test.
- **Each mod stored once, however many instances use it.** Portal keeps one copy of every mod file and links it into each instance that needs it, by itself. Files nothing uses any more are cleaned up, and Settings > Storage shows what it saved.
- **Wardrobe.** A 3D view of your skin with poses, capes and an elytra, a skin painter, outfits that can be worn automatically when a chosen instance launches, and a history of the skins each account has worn.
- **Game options that follow you.** Sync copies controls, video, audio, resource pack order, shader settings and the server list between your instances. It shows the changes first and can undo them.
- **Bring your instances with you.** The first run finds what you already have in Prism Launcher, MultiMC, PolyMC, the Modrinth App, CurseForge, the Minecraft Launcher, GDLauncher, ATLauncher, XMCL and Technic, and imports it with mods, worlds and settings. The other launcher keeps its copy.
- **Smaller things.** A Servers tab with live ping and player counts, world backups, tags for the mods of a big pack, pinned instances, a Library you can select many instances in at once, modpack update notices, and Undo on nearly everything that deletes.

Everything else works like Prism Launcher, and it reads the same data folder, so your existing instances, accounts, and settings carry over as-is.
## Installation

- **Installer (recommended):** download `PortalLauncher-Setup-*.exe` from the [latest release](https://github.com/Portal-Launcher/PortalLauncher/releases/latest) and run it. It installs for the current user only (no admin prompt), adds Start Menu and desktop shortcuts, and can be removed from Add or Remove Programs.
- **Portable zip:** download `PortalLauncher-Windows-MSVC-*.zip`, unzip it anywhere, and run `portallauncher.exe`. This is also what the in-app updater installs.
- Windows SmartScreen may warn because the build is not code signed yet: click "More info", then "Run anyway". If you would rather check the download than trust it, see [Security and privacy](#security-and-privacy) below: every file is built in public and can be verified against this repository.
- If you already use Prism Launcher, Portal picks up your existing instances and accounts automatically.
- Sign in with Modrinth on the Friends page to start sharing.

## Community & Support

Found a bug or have a suggestion? Open a [GitHub issue](https://github.com/Portal-Launcher/PortalLauncher/issues). Please do not ask the upstream Prism Launcher community for help with Portal: if something here is broken, it is this fork's fault, not theirs.

## Building

Portal builds the same way Prism Launcher does. Follow the upstream [build instructions](https://prismlauncher.org/wiki/development/build-instructions/), cloning this repository instead. The launcher lives on the `main` branch.

The new window asks for a little more than Prism does: Qt 6.8 or newer, with Qt Quick, Qt WebSockets and Qt WebEngine (which brings Qt WebChannel and Qt Positioning along) installed next to the usual modules.

## Security and privacy

Portal handles your Minecraft account and your Modrinth account, so here is exactly what it does with them.

- **Portal never sees your Microsoft password.** Signing in to Minecraft uses Microsoft's official device code flow, the same one Prism Launcher uses: the launcher shows you a short code, you type it on Microsoft's own sign-in page in your browser, and Microsoft hands the launcher a token. Your password is never typed into Portal and never passes through it.
- **Modrinth sign-in happens in your browser.** Portal opens Modrinth's own sign-in page and receives a session token back. The token is stored in `portallauncher.cfg` in your launcher data folder, the same file and the same way the Modrinth App and Prism store theirs, and it is only ever sent to `*.modrinth.com`. Sign out any time from the Friends page or Settings > Accounts.
- **No telemetry without a Portal account, and no ads.** Without a Portal account, Portal does not phone home. It talks to Microsoft and Mojang to sign you in and download the game, to Modrinth and CurseForge when you browse mods or sync a shared pack, to GitHub to check for launcher updates, and to Prism Launcher's metadata server for Minecraft version data. That is the entire list. With a Portal account, Portal also keeps your play statistics with it unless you turn them off in Settings > Portal account: your sessions, the packs and mods you play, the counts Minecraft keeps in your worlds and on servers, which launcher features you use and what kind of PC you play on. Never world names, seeds, coordinates or chat. You can see them on the website, Portal's admin can see them too, and you can delete them at any time.
- **The binaries here are built from this source, in public.** From 1.0.6 onwards every release is built by GitHub Actions from a specific commit and carries a signed build provenance attestation, so you do not have to take my word for what is in the download. With the [GitHub CLI](https://cli.github.com):

  ```
  gh attestation verify PortalLauncher-Setup-2.0.0.exe --repo Portal-Launcher/PortalLauncher
  ```

  Releases up to 1.0.5 were built on my own machine and have no attestation.

## License

The launcher code is licensed GPL-3.0-only, the same as the Prism Launcher code it forks. All upstream copyright notices are preserved. The Portal name, logo, and banner belong to this fork and are not covered by the upstream license.
