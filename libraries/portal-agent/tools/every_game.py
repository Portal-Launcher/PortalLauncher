#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Gives what the agent changes in every Minecraft release from 1.7.10 on to the JVM's verifier; no game is started.

    every_game.py --classes DIR --java JAVA --work DIR [--from 1.7.10]

DIR is what tools/check.sh made. The classes are the world, the one that listens and the LAN announcer, and from 1.13 on
the dedicated server too. A new release that has another number of them, or one the JVM refuses, fails.
"""
import argparse
import concurrent.futures
import os
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, "..", "..", "portal-stats-agent", "tools"))
import e2e  # noqa: E402
import json  # noqa: E402


def one(args, entry):
    info = json.loads(e2e.fetch(entry["url"]))
    game = os.path.join(args.work, "games", entry["id"] + ".jar")
    client = info["downloads"]["client"]
    e2e.fetch(client["url"], game, client["sha1"])
    jars = []
    for lib in info["libraries"]:
        file = lib.get("downloads", {}).get("artifact")
        if e2e.allowed(lib) and file:
            jars.append(os.path.join(args.work, "libraries", file["path"]))
            e2e.fetch(file["url"], jars[-1] + "." + entry["id"], file["sha1"])
            os.replace(jars[-1] + "." + entry["id"], jars[-1])
    asm = os.path.join(here, "..", "lib", "asm-9.10.1.jar")
    done = subprocess.run([args.java, "-cp", os.pathsep.join([args.classes + "/unit", args.classes + "/portal-agent.jar" if not args.agent else args.agent, asm]),
                           "everygame.EveryGame", entry["id"], game] + jars, capture_output=True, text=True, timeout=300)
    os.remove(game)
    return done.returncode, (done.stdout + done.stderr[-1500:]).strip()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--classes", required=True)
    ap.add_argument("--java", default="java")
    ap.add_argument("--work", required=True)
    ap.add_argument("--from", dest="first", default="1.7.10")
    ap.add_argument("--agent", help="another portal-agent.jar than the one tools/check.sh made")
    args = ap.parse_args()
    os.makedirs(os.path.join(args.work, "games"), exist_ok=True)
    listed = [v for v in json.loads(e2e.fetch(e2e.MANIFEST))["versions"] if v["type"] == "release" and e2e.vkey(v["id"]) >= e2e.vkey(args.first)]
    bad = 0
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        for code, said in pool.map(lambda v: one(args, v), listed):
            print(said, flush=True)
            bad += code != 0
    print("%d releases, %d not right" % (len(listed), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
