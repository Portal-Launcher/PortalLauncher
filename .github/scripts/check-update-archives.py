#!/usr/bin/env python3
"""Refuse to publish a Windows archive the in-app updater cannot install safely.

A release zip without manifest.txt makes the updater fall back to guessing at
the file list, which is exactly what emptied people's installs on every update
before 1.0.4. Shipping portable.txt in a normal build is the other way to ruin
someone's day: it moves the data folder into the install directory. Both are
cheap to check and worth failing a release over.

Run from the directory holding the packaged release files.
"""

import glob
import sys
import zipfile

REQUIRED = ["manifest.txt", "portallauncher.exe"]
# What the launcher adds to a game it starts. It checks the stats agent against the SHA-256 it was built with, so
# a zip with no jar, or with one the manifest does not list (an update would then prune it), loses it silently.
AGENTS = ["jars/portal-agent.jar", "jars/portal-stats-agent.jar"]
# Only the MSVC archives are ever handed to the in-app updater, so that is where
# the second stage updater has to be present.
# qml/QtQuick/Window: without it the new interface cannot load and the launcher
# quietly falls back to the classic window.
# PortalUpdate.exe: the helper that applies the launcher's own updates from 2.2.0 on (installer/apply).
REQUIRED_MSVC = ["portallauncher_updater.exe", "PortalUpdate.exe", "qml/QtQuick/Window/qmldir"]


def main() -> int:
    archives = sorted(glob.glob("PortalLauncher-Windows-*.zip"))
    if not archives:
        print("::error::No Windows archives were produced")
        return 1

    failed = False
    for path in archives:
        with zipfile.ZipFile(path) as zf:
            # Compress-Archive on PowerShell 5.1 stores backslash separators,
            # so never compare raw entry names.
            names = {n.replace("\\", "/") for n in zf.namelist()}

        required = list(REQUIRED)
        if "MSVC" in path:
            required += REQUIRED_MSVC

        required += AGENTS
        missing = [f for f in required if f not in names]
        if missing:
            print(f"::error::{path} is missing {', '.join(missing)}")
            failed = True

        if "manifest.txt" in names:
            with zipfile.ZipFile(path) as zf:
                listed = set(zf.read("manifest.txt").decode("utf-8-sig").splitlines())
            unlisted = [f for f in AGENTS if f in names and f not in listed]
            if unlisted:
                print(f"::error::{path}: manifest.txt does not list {', '.join(unlisted)}, so an update would remove them")
                failed = True

        if "portable.txt" in names and "Portable" not in path:
            print(f"::error::{path} ships portable.txt, which moves the data folder into the install")
            failed = True

        print(f"{path}: {len(names)} entries, manifest {'present' if 'manifest.txt' in names else 'MISSING'}")

    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
