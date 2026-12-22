#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Writes played.txt, the list of games the agent goes into, and TABLE.md from the results of the real-game check.

    table.py results/*/results.json

A game that passed goes on the list as "played"; one that failed comes off it. What the results do not mention stays as
it was. Then a release nobody played may lean on a neighbour, and only on one that is the same to the agent: the same
loader, the same network protocol number (Minecraft's own number, from each client's version file), and names that come
from that release's own published mappings. A Forge or NeoForge game never leans on a vanilla one.
"""

import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TABLES = os.path.join(HERE, "..", "src", "main", "resources", "portal-stats")
LOADERS = ["vanilla", "fabric", "quilt", "forge", "neoforge"]
# Releases Mojang made with the protocol of the one before (their server list says so): the only ones that may lean
SAME_PROTOCOL = [["1.16.4", "1.16.5"], ["1.18", "1.18.1"], ["1.19.1", "1.19.2"], ["1.20", "1.20.1"], ["1.20.3", "1.20.4"],
                 ["1.20.5", "1.20.6"], ["1.21", "1.21.1"], ["1.21.2", "1.21.3"], ["1.21.7", "1.21.8"], ["1.21.9", "1.21.10"], ["26.1", "26.1.1", "26.1.2"]]


def vkey(v):
    return tuple(int(x) for x in re.findall(r"\d+", v))


def main():
    path = os.path.join(TABLES, "played.txt")
    with open(path, encoding="utf-8") as f:
        text = f.read()
    head = [line for line in text.splitlines() if line.startswith("#")]
    before = {tuple(line.split()[:2]): line.split()[2:] for line in text.splitlines() if line and line[0] != "#"}
    now = {k: v for k, v in before.items() if v[0] == "played"}
    runs = {}
    table = os.path.join(HERE, "..", "results.json")
    if os.path.isfile(table):
        with open(table, encoding="utf-8") as f:
            runs = {(r["loader"], r["version"]): r for r in json.load(f)}
    for p in sys.argv[1:]:
        with open(p, encoding="utf-8") as f:
            for r in json.load(f):
                runs[(r["loader"], r["version"])] = r
    for key, r in runs.items():
        if r["ok"]:
            now[key] = ["played"]
        else:
            now.pop(key, None)
    for loader in LOADERS:
        for group in SAME_PROTOCOL:
            have = [v for v in group if now.get((loader, v)) == ["played"]]
            for v in group:
                if have and (loader, v) not in now and (loader, v) not in runs and exists(loader, v):
                    now[(loader, v)] = ["like", have[0]]
    # nothing that had statistics may lose them without somebody seeing it
    gone = [" ".join(k) for k in before if k not in now]
    if gone:
        print("COMES OFF THE LIST: " + ", ".join(gone))
    order = sorted(now, key=lambda k: (LOADERS.index(k[0]), vkey(k[1])))
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(head + [" ".join(list(k) + now[k]) for k in order]) + "\n")
    with open(table, "w", encoding="utf-8", newline="\n") as f:
        json.dump([runs[k] for k in sorted(runs, key=lambda k: (LOADERS.index(k[0]), vkey(k[1])))], f, indent=1)
        f.write("\n")

    versions = sorted({k[1] for k in list(now) + list(runs)}, key=vkey, reverse=True)
    out = ["# Where Portal has in-game statistics on servers", "",
           "Each was played: a real game on a real server, with known actions, and every number the same as the server's own.",
           "\"as 1.20.1\" means not played itself, but the same to the server as that version. Worlds on your own computer count in",
           "every version from 1.7.10, whatever this table says.", "",
           "| Minecraft | " + " | ".join(["Vanilla", "Fabric", "Quilt", "Forge", "NeoForge"]) + " |", "|---|---|---|---|---|---|"]
    for v in versions:
        row = []
        for loader in LOADERS:
            got, r = now.get((loader, v)), runs.get((loader, v))
            row.append("yes" if got == ["played"] else "as " + got[1] if got else "no" if r else "")
        out.append("| " + " | ".join([v] + row) + " |")
    failed = [r for r in runs.values() if not r["ok"]]
    if failed:
        out += ["", "## Not yet, and why", ""] + ["- %s %s: %s" % (r["loader"], r["version"], r["why"].splitlines()[0][:200]) for r in failed]
    with open(os.path.join(HERE, "..", "TABLE.md"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    count = collections.Counter(k[0] for k in now)
    print(", ".join("%s %d" % (loader, count[loader]) for loader in LOADERS), "- failed:", len(failed))


def exists(loader, v):
    return not (loader == "fabric" and vkey(v) < (1, 14) or loader == "neoforge" and vkey(v) < (1, 20, 1))


if __name__ == "__main__":
    main()
