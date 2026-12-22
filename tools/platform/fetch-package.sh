#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Puts a packaged Portal on a GitHub runner the way a player gets it, and says where its program is.
#
#   fetch-package.sh <release tag, or the id of a Build run> <folder>
#
# Needs GH_TOKEN. Writes to GITHUB_ENV: PORTAL (the program), PORTAL_FILE (the download), PORTAL_QML (the interface's
# source files of that same version, for the page walk).
set -euo pipefail
from=$1
mkdir -p "$2"
to=$(cd "$2" && pwd)
repo=${GITHUB_REPOSITORY:-Portal-Launcher/PortalLauncher}
case $(uname) in
  Darwin) system=mac pattern='PortalLauncher-macOS-*.dmg' ;;
  Linux) system=linux pattern='PortalLauncher-Linux-*x86_64.AppImage' ;;
  *) system=windows pattern='PortalLauncher-Windows-MSVC-[0-9a-f]*' ;;
esac

if [[ $from =~ ^[0-9]{9,}$ ]]; then
  commit=$(gh api "repos/$repo/actions/runs/$from" --jq .head_sha)
  gh run download "$from" -R "$repo" -p "$pattern" -D "$to/download"
else
  commit=refs/tags/$from
  gh release download "$from" -R "$repo" -p "$pattern" -D "$to/download"
fi
# A Windows build's artifact arrives unpacked; the release has it as a zip
file=$(find "$to/download" -type f \( -name '*.dmg' -o -name '*.AppImage' -o -name '*Windows*.zip' -o -name portallauncher.exe \) | head -1)
test -n "$file"
echo "$from is $commit: $(basename "$file"), $(du -h "$file" | cut -f1)"

git fetch -q --depth 1 origin "$commit"
mkdir -p "$to/source"
git archive FETCH_HEAD launcher/qml | tar -x -C "$to/source"

if [ $system = windows ]; then
  case $file in
    *.zip) mkdir -p "$to/unpacked" && unzip -q "$file" -d "$to/unpacked" && program=$(find "$to/unpacked" -name portallauncher.exe | head -1) ;;
    *) program=$file ;;
  esac
  program=$(cygpath -m "$program") file=$(cygpath -m "$file") to=$(cygpath -m "$to")
elif [ $system = mac ]; then
  mount=$(mktemp -d)
  hdiutil attach -quiet -nobrowse -readonly -mountpoint "$mount" "$file"
  ls -la "$mount"
  ditto "$mount/Portal Launcher.app" "/Applications/Portal Launcher.app"
  hdiutil detach -quiet "$mount"
  program="/Applications/Portal Launcher.app/Contents/MacOS/portallauncher"
else
  chmod +x "$file"
  mkdir -p "$to/unpacked"
  (cd "$to/unpacked" && "$file" --appimage-extract > /dev/null)
  program="$to/unpacked/squashfs-root/AppRun"
  if grep -q '^rework=true' tools/platform/try.env; then
    sudo apt-get install -y -q patchelf > /dev/null
    bash .github/scripts/use-system-libraries.sh "$to/unpacked/squashfs-root"
  fi
fi
test -x "$program"
{
  echo "PORTAL=$program"
  echo "PORTAL_FILE=$file"
  echo "PORTAL_QML=$to/source/launcher/qml"
} >> "$GITHUB_ENV"
