# Portal Launcher for Scoop

```
scoop bucket add portal https://github.com/Portal-Launcher/scoop-bucket
scoop install portal/portallauncher
```

Installs [Portal Launcher](https://portallauncher.com), the free, open-source Minecraft
launcher made for playing modpacks with friends, on Windows 10 and 11 (x64).

Scoop installs the portable build and updates it with `scoop update portallauncher`, so
Portal's own updater is left out. Instances and settings live in
`%APPDATA%\PortalLauncher` and stay when Portal is updated or uninstalled.

The manifest follows Portal's GitHub releases by itself (`.github/workflows/excavator.yml`).

Problems with Portal itself go to
[Portal-Launcher/PortalLauncher](https://github.com/Portal-Launcher/PortalLauncher/issues).
