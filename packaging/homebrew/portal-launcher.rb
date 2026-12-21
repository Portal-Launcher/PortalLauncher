# Reference copy of the Homebrew cask, for Portal's own tap:
#   brew install --cask portal-launcher/tap/portal-launcher
# The submitted copy lives at Casks/portal-launcher.rb in the
# Portal-Launcher/homebrew-tap repository; see ../README.md.
#
# version and both sha256 values change every release.

cask "portal-launcher" do
  version "2.2.0"

  on_macos do
    sha256 "d22dc860e7222da3ce18587ec85afd39678f23ce7ae8740126c9be6b0c4dd920"

    url "https://github.com/Portal-Launcher/PortalLauncher/releases/download/#{version}/PortalLauncher-macOS-#{version}.dmg",
        verified: "github.com/Portal-Launcher/PortalLauncher/"

    depends_on macos: ">= :ventura"

    app "Portal Launcher.app"
    binary "#{appdir}/Portal Launcher.app/Contents/MacOS/portallauncher"

    uninstall quit: "io.github.portal_launcher.PortalLauncher"

    zap trash: [
      "~/Library/Application Support/PortalLauncher",
      "~/Library/Preferences/io.github.portal_launcher.PortalLauncher.plist",
      "~/Library/Saved Application State/io.github.portal_launcher.PortalLauncher.savedState",
    ]
  end

  on_linux do
    sha256 "93214158f701323875377708321b087cd30b04c55feabb2e82457e3e7c58eee4"

    url "https://github.com/Portal-Launcher/PortalLauncher/releases/download/#{version}/PortalLauncher-Linux-x86_64.AppImage",
        verified: "github.com/Portal-Launcher/PortalLauncher/"

    depends_on arch: :x86_64

    app_image "PortalLauncher-Linux-x86_64.AppImage", target: "PortalLauncher.AppImage"

    zap trash: "~/.local/share/PortalLauncher"
  end

  name "Portal Launcher"
  desc "Minecraft launcher for playing modpacks with friends"
  homepage "https://portallauncher.com/"

  livecheck do
    url :url
    strategy :github_latest
  end

  auto_updates true

  caveats <<~EOS
    If macOS says Portal Launcher can't be opened the first time, open
    System Settings > Privacy & Security and choose Open Anyway, or run:
      xattr -dr com.apple.quarantine "/Applications/Portal Launcher.app"
  EOS
end
