#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Which games the real-game check plays, as the matrix of .github/workflows/stats-agent.yml.

    plan.py changed          the few a change to the agent is checked with (one of each kind of game there is)
    plan.py packs            the versions modpacks use most, on every loader each has
    plan.py newest           the newest release on every loader, and the one before it
    plan.py wide             one game of every kind that is not on the list yet: each loader with each network protocol
    plan.py extra            only what "changed" has besides: big mods, the real times, the agent failing on purpose
    plan.py missing          every game there is that is not "played" in played.txt
    plan.py all              every game there is
    plan.py forge:1.12.2,... just these
    plan.py release          plays nothing: fails when a game people play most was never tried (release.yml)

"Every game there is" is every release in names.txt with every loader that has a build for it, asked of the loaders' own
services, so a new release or a loader that catches up is in the plan by itself.
"""

import json
import os
import re
import sys
import urllib.request

from table import SAME_PROTOCOL

HERE = os.path.dirname(os.path.abspath(__file__))
TABLES = os.path.join(HERE, "..", "src", "main", "resources", "portal-stats")
PACKS = ["1.21.1", "1.20.1", "1.19.2", "1.18.2", "1.16.5", "1.12.2", "1.7.10"]
CHANGED = ["vanilla:26.1", "neoforge:1.21.1", "forge:1.20.1", "fabric:1.20.1", "quilt:1.19.2", "forge:1.16.5", "vanilla:1.13.2",
           "forge:1.12.2", "vanilla:1.8.9", "forge:1.7.10", "vanilla:1.7.10"]
PER_JOB = 7
# One thing more each, with the changed and the whole plan
EXTRA = [
    # with the client mods a modpack has, the heavy ones that change how the game draws and loads (mixins, coremods)
    ("with a modpack's mods", "forge:1.20.1", "--mods embeddium,modernfix,ferrite-core,jei,jade,appleskin,xaeros-minimap"),
    ("with a modpack's mods", "neoforge:1.21.1", "--mods sodium,modernfix,ferrite-core,jei,jade,appleskin,xaeros-minimap"),
    ("with the real times", "vanilla:1.21.4", "--schedule"),
    # the agent fails on purpose: the game must play on
    ("failing in the game", "fabric:1.20.1,forge:1.20.1,forge:1.12.2", "--fail game"),
    ("failing on its own", "vanilla:1.21.4,neoforge:1.21.1,vanilla:1.8.9", "--fail watch"),
]


def get(url):
    req = urllib.request.Request(url, headers={"User-Agent": "portal-stats-agent-e2e"})
    with urllib.request.urlopen(req, timeout=60) as r:
        return r.read().decode()


def vkey(v):
    return tuple(int(x) for x in re.findall(r"\d+", v))


def releases():
    with open(os.path.join(TABLES, "names.txt"), encoding="utf-8") as f:
        return [line.split()[1] for line in f if line.startswith("v ")]


def played():
    out = {}
    with open(os.path.join(TABLES, "played.txt"), encoding="utf-8") as f:
        for line in f:
            w = line.split()
            if w and w[0] != "#" and len(w) >= 3:
                out[w[0] + ":" + w[1]] = w[2]
    return out


def everything():
    """{loader: [versions]}, oldest first."""
    known = releases()
    fabric = {g["version"] for g in json.loads(get("https://meta.fabricmc.net/v2/versions/game"))}
    quilt = {g["version"] for g in json.loads(get("https://meta.quiltmc.org/v3/versions/game"))}
    # Quilt's list has versions its service has no intermediary names for: those cannot be started by anybody
    quilt &= {g["version"] for g in json.loads(get("https://meta.quiltmc.org/v3/versions/intermediary"))} | {v for v in quilt if vkey(v) >= (26,)}
    forge = {v.split("-")[0] for v in re.findall(r"<version>([^<]+)</version>",
             get("https://maven.minecraftforge.net/net/minecraftforge/forge/maven-metadata.xml"))}
    neo = {"1.20.1"}
    for v in json.loads(get("https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/neoforge"))["versions"]:
        m = re.match(r"(\d+)\.(\d+)\.(\d+)(?:\.(\d+))?(-beta)?$", v)
        if not m:
            continue
        a, b, c = int(m.group(1)), int(m.group(2)), int(m.group(3))
        neo.add("1.%d%s" % (a, ".%d" % b if b else "") if a < 26 else "%d.%d%s" % (a, b, ".%d" % c if c else ""))
    return {"vanilla": known, "neoforge": [v for v in known if v in neo], "forge": [v for v in known if v in forge],
            "fabric": [v for v in known if v in fabric], "quilt": [v for v in known if v in quilt]}


def release():
    """The agent goes only into games on the list, so a release with a short one takes server statistics from everybody else.
    Each version of PACKS and the newest two of each loader must have been played, or tried and written down as not working."""
    every = everything()
    want = [(loader, v) for loader in every for v in every[loader] if v in PACKS or v in every[loader][-2:]]
    tried = set(played())
    results = os.path.join(HERE, "..", "results.json")
    if os.path.isfile(results):
        with open(results, encoding="utf-8") as f:
            tried |= {r["loader"] + ":" + r["version"] for r in json.load(f)}
    never = [loader + " " + v for loader, v in want if loader + ":" + v not in tried]
    if never:
        sys.exit("::error::No statistics on servers for games nobody tried the agent with: %s. Run the Stats agent workflow "
                 "with play=missing and commit the list it makes." % ", ".join(never))
    print("All %d of the games people play most were tried with the agent" % len(want))


def main():
    what = sys.argv[1] if len(sys.argv) > 1 else "changed"
    if what == "release":
        return release()
    if ":" in what:
        games = [g for g in re.split(r"[,\s]+", what) if g]
    elif what == "changed":
        games = CHANGED
    else:
        every = everything()
        if what == "packs":
            games = [loader + ":" + v for v in PACKS for loader in every if v in every[loader]]
        elif what == "newest":
            games = [loader + ":" + v for loader in every for v in every[loader][-2:]]
        elif what == "wide":
            have, kinds = played(), {v: group[-1] for group in SAME_PROTOCOL for v in group}
            games, seen = [], {(g.split(":")[0], kinds.get(g.split(":")[1], g.split(":")[1])) for g in have}
            for loader in every:
                for v in reversed(every[loader]):
                    if (loader, kinds.get(v, v)) not in seen:
                        seen.add((loader, kinds.get(v, v)))
                        games.append(loader + ":" + v)
        elif what == "extra":
            games = []
        elif what in ("all", "missing"):
            have = played() if what == "missing" else {}
            games = [loader + ":" + v for loader in every for v in reversed(every[loader]) if have.get(loader + ":" + v) != "played"]
        else:
            sys.exit("what is " + what + "?")
    bad = [g for g in games if not re.fullmatch(r"(vanilla|fabric|quilt|forge|neoforge):\d+(\.\d+){1,2}", g)]
    if bad:
        sys.exit("not games: %s" % bad)
    # a loader's versions stay together, neighbours in one job: they share most of their files
    at_most = 1 if ":" in what and len(games) <= 10 else PER_JOB  # a few to look at: side by side
    jobs, now = [], []
    for g in games:
        if now and (len(now) == at_most or what in ("all", "missing", "newest", "wide") and now[-1].split(":")[0] != g.split(":")[0]):
            jobs.append(now)
            now = []
        now.append(g)
    if now:
        jobs.append(now)
    out = [{"name": j[0].replace(":", " ") + (" to " + j[-1].replace(":", " ") if len(j) > 1 else ""), "games": ",".join(j), "args": ""}
           for j in jobs]
    if what in ("changed", "extra", "all"):
        out += [{"name": g.replace(":", " ").replace(",", ", ") + " " + name, "games": g, "args": args} for name, g, args in EXTRA]
    print(json.dumps([dict(x, n=i + 1) for i, x in enumerate(out)]))
    print("%d games in %d jobs" % (len(games), len(jobs)), file=sys.stderr)


if __name__ == "__main__":
    main()
