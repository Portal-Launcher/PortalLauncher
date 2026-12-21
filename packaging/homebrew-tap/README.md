# Portal Launcher for Homebrew

```
brew install --cask portal-launcher/tap/portal-launcher
```

Installs [Portal Launcher](https://portallauncher.com), the free, open-source Minecraft
launcher made for playing modpacks with friends: the app on macOS 13 or newer (Apple
silicon and Intel), and the AppImage with Homebrew on Linux (x86_64).

`brew upgrade --cask portal-launcher` brings it to the newest release. The cask follows
Portal's GitHub releases by itself (`.github/workflows/bump.yml`).

Portal for macOS is not notarized yet, so the first time it opens macOS may say it
can't check it. Open **System Settings > Privacy & Security** and choose **Open Anyway**.

Problems with Portal itself go to
[Portal-Launcher/PortalLauncher](https://github.com/Portal-Launcher/PortalLauncher/issues).
