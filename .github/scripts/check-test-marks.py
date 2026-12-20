#!/usr/bin/env python3
"""Refuses to ship a Windows program that holds a test hook or a test build of the update engine.

    check-test-marks.py <file>...       every .exe and .dll in each zip, Setup (NSIS, unpacked with 7z) or program
    check-test-marks.py --selftest      the check finds what it should, and passes what it should

What is looked for, as 8-bit text and as UTF-16 at either byte alignment:
    PORTAL_INSTALLER_SANDBOX, PORTAL_INSTALLER_RELEASES   the installer's test hooks (installer/host)
    PORTAL-UPDATE-TEST-BUILD                              a test build of the engine (libraries/portal-update,
                                                          portal_update_hooked), which trusts the tests' own keys
A file that cannot be opened or unpacked fails the check: what is not looked at is not passed.
"""

import io
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

MARKS = ["PORTAL_INSTALLER_SANDBOX", "PORTAL_INSTALLER_RELEASES", "PORTAL-UPDATE-TEST-BUILD"]
PROGRAMS = (".exe", ".dll")


def marks_in(data: bytes) -> list[str]:
    found = []
    for mark in MARKS:
        # UTF-16LE found anywhere covers both alignments: a search of the bytes does not care where it starts
        if mark.encode("ascii") in data or mark.encode("utf-16-le") in data:
            found.append(mark)
    return found


def check_bytes(name: str, data: bytes, problems: list[str]) -> int:
    for mark in marks_in(data):
        problems.append(f"{name} holds {mark}")
    return 1


def check_zip(name: str, data: bytes, problems: list[str]) -> int:
    checked = 0
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        for entry in z.infolist():
            if entry.filename.lower().endswith(PROGRAMS):
                checked += check_bytes(f"{name}:{entry.filename}", z.read(entry), problems)
    return checked


def check_setup(path: str, problems: list[str]) -> int:
    # the Setup's own bytes, then everything it unpacks
    with open(path, "rb") as f:
        checked = check_bytes(path, f.read(), problems)
    seven = shutil.which("7z") or shutil.which("7za") or shutil.which("7z.exe")
    if not seven:
        problems.append(f"{path}: 7z is not here, so what the Setup installs could not be looked at")
        return checked
    with tempfile.TemporaryDirectory() as out:
        result = subprocess.run([seven, "x", "-y", f"-o{out}", path], capture_output=True)
        if result.returncode != 0:
            problems.append(f"{path}: 7z could not unpack it: {result.stderr.decode('utf-8', 'replace').strip()[:300]}")
            return checked
        inside = 0
        for root, _, files in os.walk(out):
            for file in files:
                if file.lower().endswith(PROGRAMS):
                    with open(os.path.join(root, file), "rb") as f:
                        inside += check_bytes(f"{path}:{os.path.relpath(os.path.join(root, file), out)}", f.read(), problems)
        if inside == 0:
            problems.append(f"{path}: 7z unpacked no program from it, so it was not looked at")
        return checked + inside


def check(paths: list[str]) -> tuple[int, list[str]]:
    problems: list[str] = []
    checked = 0
    for path in paths:
        try:
            with open(path, "rb") as f:
                data = f.read()
            if path.lower().endswith(".zip"):
                checked += check_zip(path, data, problems)
            elif "setup" in os.path.basename(path).lower() and path.lower().endswith(".exe"):
                checked += check_setup(path, problems)
            else:
                checked += check_bytes(path, data, problems)
        except (OSError, zipfile.BadZipFile) as e:
            problems.append(f"{path}: {e}")
    return checked, problems


def selftest() -> int:
    with tempfile.TemporaryDirectory() as d:
        clean = os.path.join(d, "clean.zip")
        dirty = os.path.join(d, "dirty.zip")
        with zipfile.ZipFile(clean, "w") as z:
            z.writestr("portallauncher.exe", b"MZ" + b"\0" * 64 + "PORTAL_INSTALLER".encode("utf-16-le"))
            z.writestr("readme.txt", b"PORTAL-UPDATE-TEST-BUILD in a text file is not a program")
        with zipfile.ZipFile(dirty, "w") as z:
            z.writestr("a/x.dll", b"\x01" + "PORTAL_INSTALLER_SANDBOX".encode("utf-16-le"))  # odd alignment
            z.writestr("PortalUpdate.EXE", b"PORTAL-UPDATE-TEST-BUILD: trusts the tests' manifest keys")
            z.writestr("b.exe", "PORTAL_INSTALLER_RELEASES".encode("utf-16-le"))
        checked, problems = check([clean])
        if problems or checked != 1:
            print(f"selftest: the clean zip was refused or not looked at: {problems}, {checked}")
            return 1
        checked, problems = check([dirty])
        if checked != 3 or len(problems) != 3:
            print(f"selftest: the dirty zip gave {problems}, {checked} programs")
            return 1
        _, problems = check([os.path.join(d, "missing.zip")])
        if not problems:
            print("selftest: a file that is not there passed")
            return 1
    print("selftest: the marks are found as 8-bit text and as UTF-16 at either alignment, and only in programs")
    return 0


def main() -> int:
    if sys.argv[1:] == ["--selftest"]:
        return selftest()
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    checked, problems = check(sys.argv[1:])
    for p in problems:
        print(f"::error::{p}")
    if problems:
        return 1
    if checked == 0:
        print("::error::no program was looked at")
        return 1
    print(f"{checked} programs hold no test hook and no test build of the update engine")
    return 0


if __name__ == "__main__":
    sys.exit(main())
