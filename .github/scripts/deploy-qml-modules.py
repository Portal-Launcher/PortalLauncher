#!/usr/bin/env python3
"""Copy the Qt QML modules the new interface imports into a Linux install tree.

The interface itself is compiled into the launcher (qrc:/portal/qml), but the Qt
modules it imports (QtQuick, QtQuick.Window, QtQuick.Templates, QtWebEngine...)
are files Qt loads at run time. Nothing links against them, so neither
cmake --install nor sharun brings them along, and without them the launcher
quietly falls back to the classic window. On Windows windeployqt --qmldir does
this job and on macOS macdeployqt -qmldir; Linux has no such tool, so this
script asks Qt's own qmlimportscanner what the interface's QML imports, the way
both of those tools do, and copies exactly those modules.

    deploy-qml-modules.py --qt "$QT_ROOT_DIR" --source launcher/qml --dest install/qml \
        --plugins-out qml-plugins.txt

--plugins-out lists the plugin libraries that were copied, one a line, so the
caller can hand them to sharun to gather what they link against.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys

# Modules the interface cannot start without; a scan that does not find them is a
# broken Qt install, not something to ship.
ESSENTIAL = ["QtQuick", "QtQuick.Window", "QtQuick.Templates", "QtQml", "QtWebEngine"]


def scan(qt: str, source: str) -> list:
    scanner = os.path.join(qt, "libexec", "qmlimportscanner")
    if not os.path.isfile(scanner):
        scanner = os.path.join(qt, "bin", "qmlimportscanner")
    result = subprocess.run(
        [scanner, "-rootPath", source, "-importPath", os.path.join(qt, "qml")],
        check=True,
        capture_output=True,
        text=True,
    )
    return json.loads(result.stdout)


def direct_imports(source: str) -> set:
    """The modules the interface's own files name in an import line."""
    names = set()
    pattern = re.compile(r"^\s*import\s+([A-Za-z_][A-Za-z0-9_.]*)", re.MULTILINE)
    for here, _dirs, files in os.walk(source):
        for name in files:
            if name.endswith((".qml", ".js", ".mjs")):
                with open(os.path.join(here, name), encoding="utf-8", errors="replace") as text:
                    names.update(pattern.findall(text.read()))
    return names


def copy_module(src: str, dst: str, plugins: list) -> int:
    """Copy one module directory without the modules nested inside it.

    QtQuick/ holds QtQuick/Controls/, QtQuick/Shapes/ and so on, each a module
    of its own with its own qmldir. Those are copied only when the scan names
    them, so the package carries what the interface uses and not all of Qt.
    """
    count = 0
    for here, dirs, files in os.walk(src):
        if here != src and os.path.isfile(os.path.join(here, "qmldir")):
            dirs[:] = []
            continue
        target = os.path.join(dst, os.path.relpath(here, src))
        os.makedirs(target, exist_ok=True)
        for name in files:
            # Design-time and debug files are no use to a running launcher.
            if name.endswith((".debug", ".dbg")):
                continue
            from_path = os.path.join(here, name)
            to_path = os.path.join(target, name)
            shutil.copy2(from_path, to_path, follow_symlinks=True)
            count += 1
            if name.endswith(".so"):
                plugins.append(os.path.abspath(to_path))
        # Designer support folders never load at run time
        dirs[:] = [d for d in dirs if d != "designer"]
    return count


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--qt", required=True, help="the Qt installation ($QT_ROOT_DIR)")
    parser.add_argument("--source", required=True, help="the interface's QML (launcher/qml)")
    parser.add_argument("--dest", required=True, help="the qml folder of the install tree")
    parser.add_argument("--plugins-out", help="file to list the copied plugin libraries in")
    args = parser.parse_args()

    qml_root = os.path.realpath(os.path.join(args.qt, "qml"))
    found = {}
    missing = []
    named = direct_imports(args.source)
    for entry in scan(args.qt, args.source):
        if entry.get("type") != "module":
            continue
        name = entry.get("name", "")
        path = entry.get("path")
        # Portal and Portal.* are the launcher's own, compiled in.
        if name == "Portal" or name.startswith("Portal."):
            continue
        if not path:
            # The scan also lists what Qt's own modules depend on, some of which are
            # libraries rather than folders of QML (QtQuickControls2, for one); those come
            # with the module that needs them. Only a module the interface imports itself
            # has to be a folder here.
            if name in named:
                missing.append(name)
            else:
                print(f"{name:40} (no folder of its own: {json.dumps(entry)})")
            continue
        rel = os.path.relpath(os.path.realpath(path), qml_root)
        if rel.startswith(".."):
            print(f"::warning::{name} is outside Qt's qml folder ({path}); not copied")
            continue
        found[name] = rel

    if missing:
        print(f"::error::Qt has no module for these imports of the interface: {', '.join(sorted(set(missing)))}")
        return 1
    absent = [m for m in ESSENTIAL if m not in found]
    if absent:
        print(f"::error::The scan did not find {', '.join(absent)}; the interface could not load without it")
        return 1

    plugins = []
    total = 0
    for name in sorted(found):
        count = copy_module(os.path.join(qml_root, found[name]), os.path.join(args.dest, found[name]), plugins)
        total += count
        print(f"{name:40} {found[name]} ({count} files)")
    print(f"{len(found)} QML modules, {total} files, {len(plugins)} plugin libraries copied to {args.dest}")

    if args.plugins_out:
        with open(args.plugins_out, "w", encoding="utf-8") as out:
            out.write("".join(p + "\n" for p in plugins))
    return 0


if __name__ == "__main__":
    sys.exit(main())
