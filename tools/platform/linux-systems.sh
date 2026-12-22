#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Opens the unpacked AppImage on other Linux systems, each in a container with what any desktop of that system has
# (a display, Mesa, a font) and nothing else, and says which libraries it misses there.
#
#   linux-systems.sh <unpacked AppImage> <out folder> [system ...]
#
# Portal runs as an ordinary user: WebEngine refuses to start as root.
set -u
app=$(cd "$1" && pwd)
mkdir -p "$2"
out=$(cd "$2" && pwd)
shift 2
repo=$(cd "$(dirname "$0")/../.." && pwd)
systems=("$@")
[ ${#systems[@]} -gt 0 ] || systems=(ubuntu:22.04 debian:12 fedora:latest archlinux:latest opensuse/tumbleweed:latest)

inside='
set -u
case "$SYSTEM" in
  ubuntu*|debian*) export DEBIAN_FRONTEND=noninteractive
    apt-get update -q && apt-get install -y -q --no-install-recommends xvfb xauth libgl1 libegl1 libgl1-mesa-dri fonts-dejavu-core dbus file ;;
  fedora*) dnf install -y -q xorg-x11-server-Xvfb xorg-x11-xauth mesa-libGL mesa-libEGL mesa-dri-drivers dejavu-sans-fonts dbus-daemon findutils which file ;;
  arch*) pacman -Syu --noconfirm --needed xorg-server-xvfb xorg-xauth mesa libglvnd ttf-dejavu dbus which file ;;
  opensuse*) zypper -n -q install xvfb-run xauth Mesa-libGL1 Mesa-libEGL1 Mesa-dri dejavu-fonts dbus-1 which findutils file tar gzip ;;
esac > /tmp/install.log 2>&1 || { echo "INSTALL FAILED"; tail -20 /tmp/install.log; exit 3; }
echo "glibc: $(ldd --version 2>&1 | head -1)"
useradd -m player
su player -c "cd /tmp && RUNNER_TEMP=/tmp xvfb-run -a -s \"-screen 0 1600x1000x24\" bash /repo/.github/scripts/smoke-packaged-app.sh /app/AppRun"
'
pids=()
names=()
for system in "${systems[@]}"; do
  name=$(echo "$system" | tr ':/' '--')
  timeout 900 docker run --rm --security-opt seccomp=unconfined --security-opt apparmor=unconfined --shm-size=1g \
    -e SYSTEM="$system" -v "$app":/app:ro -v "$repo":/repo:ro "$system" bash -c "$inside" > "$out/$name.log" 2>&1 &
  pids+=($!)
  names+=("$name")
done
failed=0
for i in "${!pids[@]}"; do
  if wait "${pids[$i]}"; then
    said="opens the interface and shows web pages"
  else
    said="FAILED"
    failed=1
  fi
  glibc=$(grep -m1 '^glibc:' "$out/${names[$i]}.log" | sed 's/^glibc: *//')
  echo "${systems[$i]} ($glibc): $said"
  [ -n "${GITHUB_STEP_SUMMARY:-}" ] && echo "- ${systems[$i]} ($glibc): $said" >> "$GITHUB_STEP_SUMMARY"
  if [ "$said" = FAILED ]; then
    echo "::error::${systems[$i]}: the AppImage does not work there"
    grep -vE '^(Get|Fetched|Selecting|Preparing|Unpacking|Setting up)' "$out/${names[$i]}.log" | tail -60
  fi
done
exit $failed
