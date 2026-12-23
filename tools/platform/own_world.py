#!/usr/bin/env python3
"""A new single player world in the real game, with Portal's helpers in it.

    own_world.py --version 1.12.2 --loader vanilla --with none|friends|all|stats|both --jars DIR --javas 8=...,21=... --work DIR

The game is started as Portal starts it, a world is made with the mouse as a player makes one, and the check passes when
the player is in it, it is still so half a minute later, and, with the friends' helper, the world opens for a friend when
Portal asks for it: "open" is answered with the port.
"""
import argparse
import os
import re
import socket
import subprocess
import sys
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "libraries", "portal-stats-agent", "tools"))
import e2e  # noqa: E402

IN_WORLD = re.escape(e2e.NAME) + r"(\[.*\])? (joined the game|logged in with entity id)"


class Launcher:
    """Portal's side of a world that friends may come into: it only listens to what the game says."""

    def __init__(self):
        self.said = []
        self.listen = socket.create_server(("127.0.0.1", 0))
        self.port = self.listen.getsockname()[1]
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            peer, _ = self.listen.accept()
            self.peer = peer
            for line in peer.makefile():
                self.said.append(line.strip())

    def ask(self, line, answer, limit):
        """Says something to the game and waits for an answer that begins so."""
        before = len(self.said)
        self.peer.sendall((line + "\n").encode())
        end = time.time() + limit
        while time.time() < end:
            for heard in self.said[before:]:
                if heard.startswith((answer, "failed")):
                    return heard
            time.sleep(0.5)
        return "no answer"


def click(x, y):
    """A place on a window of 854 by 480, whose menus are drawn at twice their size."""
    windows = e2e.xdo("search", "--onlyvisible", "--name", "Minecraft").stdout.split()
    if windows:
        e2e.xdo("windowactivate", windows[-1])
        e2e.xdo("mousemove", "--window", windows[-1], x, y)
        time.sleep(0.7)
        # held for a moment: SDL's window (26.3 on) misses a press and a release that come together
        e2e.xdo("mousedown", 1)
        time.sleep(0.15)
        e2e.xdo("mouseup", 1)
        time.sleep(2.5)


def press_key(name):
    e2e.xdo("keydown", name)
    time.sleep(0.15)
    e2e.xdo("keyup", name)
    time.sleep(2.5)


def picture(path):
    subprocess.run(["import", "-window", "root", path], capture_output=True)


def read(path):
    try:
        with open(path, errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def main():
    ap = argparse.ArgumentParser()
    for name in ("version", "loader", "with", "jars", "javas", "work"):
        ap.add_argument("--" + name, required=True)
    args = ap.parse_args()
    args.shared, args.mods, args.build = os.path.join(args.work, "shared"), "", None
    args.java = dict(j.split("=", 1) for j in args.javas.split(","))[str(e2e.java_for(args.version, args.loader))]
    info, main_class, cp, natives, _, extra = e2e.prepare(args)
    listed = e2e.vkey(args.version) < (1, 16)  # Singleplayer shows the list of worlds, also when there is none
    sdl = e2e.vkey(args.version) >= (26, 3)
    game = os.path.join(args.work, "game")
    os.makedirs(game, exist_ok=True)
    with open(os.path.join(game, "options.txt"), "w") as f:
        f.write("\n".join(["onboardAccessibility:false", "tutorialStep:none", "renderDistance:4", "simulationDistance:5",
                           "maxFps:30", "narrator:0", "pauseOnLostFocus:false", "graphicsMode:0", "fancyGraphics:false", "guiScale:2", ""]))
    launcher = Launcher()
    use = getattr(args, "with")
    options = {"none": None, "stats": None, "friends": ["timeline=off"], "all": ["timeline=on"], "both": ["timeline=on"]}[use]
    agents = []
    if options is not None:
        if use != "friends":
            options += ["frames=" + os.path.join(args.work, "frames"), "players=on", "covers=on"]
        options += ["world=" + "a" * 64, "worldPort=%d" % launcher.port]
        agents.append("-javaagent:%s=%s" % (os.path.join(args.jars, "portal-agent.jar"), ",".join(options)))
    if use in ("stats", "both"):
        agents.append("-javaagent:%s=mc=%s,loader=%s" % (os.path.join(args.jars, "portal-stats-agent.jar"), args.version, args.loader))
    assets, index = os.path.join(args.shared, "assets"), info["assetIndex"]["id"]
    ident = e2e.offline_uuid(e2e.NAME).replace("-", "")
    template = extra.get("template") or info.get("minecraftArguments")
    if template:
        blanks = {"auth_player_name": e2e.NAME, "version_name": extra["name"], "game_directory": game, "assets_root": assets,
                  "assets_index_name": index, "auth_uuid": ident, "auth_access_token": "0", "user_type": "legacy",
                  "user_properties": "{}", "version_type": "release", "game_assets": assets}
        arguments = [re.sub(r"\$\{(\w+)\}", lambda m: blanks.get(m.group(1), ""), w) for w in template.split(" ")]
    else:
        arguments = ["--username", e2e.NAME, "--uuid", ident, "--accessToken", "0", "--userType", "msa", "--version", extra["name"],
                     "--versionType", "release", "--gameDir", game, "--assetsDir", assets, "--assetIndex", index]
    cmd = [args.java, "-Xmx2G"] + agents + ["-Djava.library.path=" + natives] + extra["jvm"] + [
        "-cp", os.pathsep.join(cp), main_class] + arguments + ["--width", "854", "--height", "480"] + extra["game"]
    env = dict(os.environ, LIBGL_ALWAYS_SOFTWARE="1", SDL_VIDEO_FORCE_EGL="1", SDL_VIDEO_X11_FORCE_EGL="1")
    log = os.path.join(args.work, "client.log")
    client = subprocess.Popen(cmd, cwd=game, stdout=open(log, "w"), stderr=subprocess.STDOUT, env=env)
    shot = lambda n: picture(os.path.join(args.work, n + ".png"))  # noqa: E731
    bad = None
    try:
        end = time.time() + 180
        while time.time() < end and client.poll() is None:
            # loaded: the last atlas is there, and the log has been quiet
            if re.search(r"textures-atlas|\.png-atlas|Created: \d+x\d+", read(log)) and time.time() - os.path.getmtime(log) > 6:
                break
            time.sleep(1)
        time.sleep(3)
        shot("1-title")
        # the first press only gives an SDL window (26.3 on) the keyboard and the game never hears of it: one on nothing
        click(60, 200)
        # Singleplayer; with no world yet the newer versions go straight to making one
        click(427, 204 if args.loader == "neoforge" else 234)  # NeoForge has one button more there
        shot("2-worlds")
        if listed:
            click(586, 396)
            shot("3-create")
        click(276, 446)
        if sdl:
            # the window takes no presses of a made-up mouse here, with or without Portal: the keys do the same
            shot("3-mouse")
            press_key("Tab")
            press_key("Return")
            shot("3-create")
            press_key("Return")
        shot("4-made")
        end = time.time() + 90
        while time.time() < end and client.poll() is None and not re.search(IN_WORLD, read(log)):
            time.sleep(1)
        if not re.search(IN_WORLD, read(log)):
            bad = "the player never got into the new world"
        else:
            time.sleep(30)
            shot("5-world")
            if client.poll() is not None:
                bad = "the game ended in the world"
            elif re.search(r"Stopping (singleplayer )?server|lost connection|Encountered an unexpected exception", read(log)):
                bad = "the world stopped"
            elif options is not None:
                if "world open" not in launcher.said:
                    bad = "Portal was not told that the world is open"
                else:
                    heard = launcher.ask("open", "port", 30)
                    print("asked to open the world for a friend:", heard)
                    if not heard.startswith("port"):
                        bad = "the world did not open for a friend: " + heard
    finally:
        shot("6-end")
        jstack = e2e.jdk_tool(args.java, "jstack")
        if client.poll() is None and jstack:
            with open(os.path.join(args.work, "threads.txt"), "w") as f:
                subprocess.run([jstack, str(client.pid)], stdout=f)
        if client.poll() is None:
            client.kill()
    print("heard from the game:", launcher.said)
    print(re.sub(r"(?m)^PORTAL_PLAYER.*\n", "", read(log))[-9000:])
    print("::error::%s %s with %s: %s" % (args.loader, args.version, use, bad) if bad else "OK %s %s with %s" % (args.loader, args.version, use))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
