#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The parts of other people's work inside Portal, and what is publicly known to be wrong with them.

    list-parts.py write <version> <file>   the list for a release, in CycloneDX 1.6: read from this checkout and from
                                           vcpkg at the commit vcpkg-configuration.json names
    list-parts.py check <file> [--names]   asks osv.dev about each part. Says only how many need a look and how many could
                                           not be asked about; --names prints which, for the owner's own PC, never for a
                                           public log. Exits with 3 when something needs a look.

vcpkg's parts are followed all the way down, for every system together, so the list can name one that a certain system
leaves out, and never misses one.
"""
import json
import re
import sys
import time
import urllib.error
import urllib.request
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# only build vcpkg itself or the project, and are not in what ships
TOOLS = re.compile(r"^(vcpkg-|ecm$|pkgconf$)")


def fetch(url, body=None):
    request = urllib.request.Request(url, data=json.dumps(body).encode() if body is not None else None,
                                     headers={"content-type": "application/json", "user-agent": "list-parts"})
    for wait in (2, 8, 20, None):
        try:
            with urllib.request.urlopen(request, timeout=30) as reply:
                return reply.read().decode("utf-8", "replace")
        except urllib.error.HTTPError as error:
            if error.code < 500 and error.code != 429 or wait is None:
                raise
        except OSError:
            if wait is None:
                raise
        time.sleep(wait)


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def one(pattern, path):
    found = re.search(pattern, read(path))
    if not found:
        sys.exit(f"::error::{path} no longer says what list-parts.py looks for: {pattern}")
    return found.group(1)


def part(name, version, license="", source="", tag="", purl="", why="library"):
    """`source` and `tag`: the git repository and the tag it was taken at, which is how osv.dev knows C and C++ code."""
    made = {"type": why, "name": name, "version": version}
    if license:
        made["licenses"] = [{"expression": license}] if re.fullmatch(r"[\w.+-]+(?: (?:AND|OR|WITH) [\w.+-]+)*", license) else [{"license": {"name": license}}]
    if purl:
        made["purl"] = purl
    if source:
        made["externalReferences"] = [{"type": "vcs", "url": source}]
        made["properties"] = [{"name": "portal:tag", "value": tag or version}]
    return made


def names(dependencies):
    """The ports a list of dependencies brings in. One marked "host" is a tool for the build."""
    for one_ in dependencies:
        if isinstance(one_, str):
            yield one_
        elif not one_.get("host"):
            yield one_["name"]


def ports(baseline):
    base = f"https://raw.githubusercontent.com/microsoft/vcpkg/{baseline}"
    waiting, seen, made = list(names(json.loads(read("vcpkg.json"))["dependencies"])), set(), []
    while waiting:
        name = waiting.pop()
        if name in seen or TOOLS.match(name):
            continue
        seen.add(name)
        port = json.loads(fetch(f"{base}/ports/{name}/vcpkg.json"))
        version = next(port[key] for key in ("version", "version-semver", "version-date", "version-string") if key in port)
        waiting += names(port.get("dependencies", []))
        for feature in port.get("default-features", []):
            feature = feature if isinstance(feature, str) else feature["name"]
            waiting += names(port.get("features", {}).get(feature, {}).get("dependencies", []))
        for asked in json.loads(read("vcpkg.json"))["dependencies"]:
            if isinstance(asked, dict) and asked["name"] == name:
                for feature in asked.get("features", []):
                    waiting += names(port["features"][feature].get("dependencies", []))
        recipe = fetch(f"{base}/ports/{name}/portfile.cmake")
        github = re.search(r"vcpkg_from_github\((.*?)\)", recipe, re.S)
        source = tag = ""
        if github:
            repo, ref = (re.search(rf"\b{key}\s+\"?([^\s\"]+)", github.group(1)) for key in ("REPO", "REF"))
            if repo and ref:
                source = f"https://github.com/{repo.group(1)}"
                tag = ref.group(1).replace("${VERSION}", version)
        made.append(part(name, version, port.get("license") or "", source, tag, f"pkg:generic/{name}@{version}"))
    return sorted(made, key=lambda p: p["name"])


def write(version, path):
    qt = one(r"qt-version: ([\d.]+)", ".github/workflows/build.yml")
    asm = one(r"PORTAL_AGENT_ASM_VERSION \"?([\d.]+)", "libraries/portal-agent/CMakeLists.txt")
    parts = [
        part("Qt", qt, "LGPL-3.0-only", "https://github.com/qt/qtbase", f"v{qt}", f"pkg:generic/qt@{qt}", "framework"),
        *(part(name, asm, "BSD-3-Clause", purl=f"pkg:maven/org.ow2.asm/{name}@{asm}") for name in ("asm", "asm-commons")),
        # copies kept in this repository, changed by hand: listed for their licences, with no version to ask about
        part("libnbt++", "PrismLauncher's copy", "LGPL-3.0-or-later"),
        part("Prism Launcher", "forked", "GPL-3.0-only", why="application"),
        part("MurmurHash2", "copy", "Public domain"),
        part("qdcss", "copy", "LGPL-3.0-only"),
        part("rainbow (KGuiAddons)", "copy", "LGPL-2.1-or-later"),
        part("LocalPeer (Qt Solutions)", "copy", "BSD-3-Clause"),
        *ports(json.loads(read("vcpkg-configuration.json"))["default-registry"]["baseline"]),
    ]
    for made in parts:
        made["bom-ref"] = f"{made['name']}@{made['version']}"
    document = {
        "bomFormat": "CycloneDX", "specVersion": "1.6", "version": 1,
        # the same release gives the same list, byte for byte
        "serialNumber": f"urn:uuid:{uuid.uuid5(uuid.NAMESPACE_URL, 'https://portallauncher.com/' + version)}",
        "metadata": {"component": {"type": "application", "name": "Portal Launcher", "version": version, "bom-ref": "portal",
                                   "licenses": [{"license": {"id": "GPL-3.0-only"}}]}},
        "components": parts,
    }
    Path(path).write_text(json.dumps(document, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{len(parts)} parts in {path}")


def known(made):
    """What osv.dev has on one part; None when it cannot be asked."""
    purl = made.get("purl", "")
    source = next((ref["url"] for ref in made.get("externalReferences", [])), "")
    if purl.startswith("pkg:maven/"):
        body = {"package": {"purl": purl}}
    elif source:
        # C and C++ code is filed under its repository and tag there
        tag = next(p["value"] for p in made["properties"] if p["name"] == "portal:tag")
        body = {"version": tag, "package": {"name": source, "ecosystem": "GIT"}}
    else:
        return None
    found = json.loads(fetch("https://api.osv.dev/v1/query", body)).get("vulns", [])
    if not found and source and tag != made["version"]:
        found = json.loads(fetch("https://api.osv.dev/v1/query", {**body, "version": made["version"]})).get("vulns", [])
    return sorted(v["id"] for v in found if not v.get("withdrawn"))


def check(path, show):
    parts = json.loads(Path(path).read_text(encoding="utf-8"))["components"]
    look, unasked = {}, []
    for made in parts:
        found = known(made)
        if found is None:
            unasked.append(made["name"])
        elif found:
            look[f"{made['name']} {made['version']}"] = found
    print(f"{len(parts)} parts: {len(look)} to look at, {len(unasked)} that osv.dev cannot be asked about.")
    if show:
        for name, found in look.items():
            print(f"  {name}: {', '.join(found)}")
        print(f"  not asked: {', '.join(unasked) or 'none'}")
    sys.exit(3 if look else 0)


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "write":
        write(sys.argv[2], sys.argv[3])
    elif len(sys.argv) in (3, 4) and sys.argv[1] == "check":
        check(sys.argv[2], "--names" in sys.argv)
    else:
        sys.exit(__doc__)
