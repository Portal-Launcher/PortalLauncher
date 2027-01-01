#!/usr/bin/env python3
"""The stats agent in real games on real servers.

For each game (a Minecraft version with a loader) it downloads the client and server, puts the loader in as the loader's
own installer or service says, starts the server in offline mode on this machine and the client with the agent under Xvfb,
and joins at this machine's own network address (the agent keeps nothing for 127.0.0.1).

Then it plays. Through the keyboard and mouse the player walks, jumps three times, sneaks, digs straight down through
grass and two dirt, hits a cow in the hole; the server's console hands out an advancement (an achievement before 1.12)
and drops the player to death. So what happened is known. The agent asks the server as it always does, and its file is
compared twice: with what was done, and key by key with the file the server itself keeps for the player.

    e2e.py --games vanilla:1.21.4,forge:1.12.2 --javas 8=/path/java,21=/path/java --agent portal-stats-agent.jar --work DIR

writes DIR/results.json (tools/table.py makes the list of played games from those). One game with --fail, --mods or
--schedule checks one more thing each: that a failure of the agent leaves the game alone, that it lives with a modpack's
mods, and that the agent's real times hold (in the other runs it asks 45 seconds after joining, so all is done by then).

The client joins through a door of this script's own, which holds the connection until the game has finished loading. A
game before 1.20 told to join on starting (--server) does so while it still loads its models, and a server this near
answers so soon that the game draws a block it has no model for and stops, with or without the agent.

Python's standard library only. Exits 1 when a game did not pass.
"""

import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shutil
import signal
import socket
import subprocess
import sys
import threading
import time
import traceback
import urllib.request
import uuid
import zipfile

MANIFEST = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"
FABRIC = "https://meta.fabricmc.net/v2/versions/loader/{v}"
QUILT = "https://meta.quiltmc.org/v3/versions/loader/{v}"
FORGE_VERSIONS = "https://maven.minecraftforge.net/net/minecraftforge/forge/maven-metadata.xml"
FORGE_PROMOS = "https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json"
FORGE_INSTALLER = "https://maven.minecraftforge.net/net/minecraftforge/forge/{v}/forge-{v}-installer.jar"
NEOFORGE_VERSIONS = "https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/neoforge"
# NeoForge for 1.20.1 was still a Forge, under its old name
NEOFORGE_1201 = "https://maven.neoforged.net/releases/net/neoforged/forge/maven-metadata.xml"
NEOFORGE_1201_INSTALLER = "https://maven.neoforged.net/releases/net/neoforged/forge/{v}/forge-{v}-installer.jar"
NEOFORGE_INSTALLER = "https://maven.neoforged.net/releases/net/neoforged/neoforge/{v}/neoforge-{v}-installer.jar"
MODRINTH = "https://api.modrinth.com/v2/project/{slug}/version?loaders=%5B%22{loader}%22%5D&game_versions=%5B%22{version}%22%5D"
NAME = "PortalTest"


def say(*a):
    print(*a, flush=True)


class Failed(Exception):
    pass


def fail(why):
    raise Failed(why)


def there(url):
    try:
        urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "portal-stats-agent-e2e"}), timeout=60).close()
        return True
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return False
        raise


def fetch(url, path=None, sha1=None):
    if path and os.path.isfile(path) and (sha1 is None or hashlib.sha1(open(path, "rb").read()).hexdigest() == sha1):
        return open(path, "rb").read()
    for attempt in range(4):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "portal-stats-agent-e2e"})
            with urllib.request.urlopen(req, timeout=120) as r:
                data = r.read()
            if sha1 and hashlib.sha1(data).hexdigest() != sha1:
                raise IOError("sha1 of " + url)
            if path:
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path + ".part", "wb") as f:
                    f.write(data)
                os.replace(path + ".part", path)
            return data
        except Exception as e:  # noqa: BLE001
            if attempt == 3 or getattr(e, "code", 0) in (403, 404):
                raise
            say("  again:", url, e)
            time.sleep(3 * (attempt + 1))


def allowed(lib):
    """The launcher's rule: with rules, a library is out unless the last rule that fits Linux lets it in."""
    rules = lib.get("rules")
    if not rules:
        return True
    ok = False
    for rule in rules:
        if rule.get("os", {}).get("name") in (None, "linux"):
            ok = rule["action"] == "allow"
    return ok


def maven_path(name):
    group, artifact, version = name.split(":")[:3]
    classifier = name.split(":")[3] if len(name.split(":")) > 3 else None
    file = artifact + "-" + version + ("-" + classifier if classifier else "") + ".jar"
    return "/".join(group.split(".") + [artifact, version, file])


def own_address():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("192.0.2.1", 9))  # nothing is sent: it only picks the interface a packet out would leave by
        return s.getsockname()[0]
    finally:
        s.close()


def prepare(args):
    work = args.work
    lib_dir = os.path.join(args.shared, "libraries")
    natives = os.path.join(work, "natives")
    os.makedirs(natives, exist_ok=True)
    manifest = json.loads(fetch(MANIFEST))
    meta = next(v for v in manifest["versions"] if v["id"] == args.version)
    info = json.loads(fetch(meta["url"], os.path.join(work, "versions", args.version + ".json")))
    client = os.path.join(work, "versions", args.version + ".jar")
    server = os.path.join(work, "server", "server.jar")
    jobs = [(info["downloads"]["client"]["url"], client, info["downloads"]["client"]["sha1"]),
            (info["downloads"]["server"]["url"], server, info["downloads"]["server"]["sha1"])]
    cp = []
    named = []  # (group:artifact, path) of the game's own libraries
    native_jars = []
    for lib in info["libraries"]:
        if not allowed(lib):
            continue
        d = lib.get("downloads", {})
        if "artifact" in d:
            a = d["artifact"]
            p = os.path.join(lib_dir, a["path"])
            jobs.append((a["url"], p, a["sha1"]))
            cp.append(p)
            named.append((":".join(lib["name"].split(":")[:2]), p))
        nat = lib.get("natives", {}).get("linux")
        if nat and nat in d.get("classifiers", {}):
            c = d["classifiers"][nat]
            p = os.path.join(lib_dir, c["path"])
            jobs.append((c["url"], p, c["sha1"]))
            native_jars.append(p)
    main = info["mainClass"]
    if args.loader in ("fabric", "quilt"):
        meta_url = (FABRIC if args.loader == "fabric" else QUILT).format(v=args.version)
        loaders = json.loads(fetch(meta_url))
        if args.loader == "fabric":
            loader = next(x for x in loaders if x["loader"]["stable"])["loader"]["version"]
        else:
            released = [x["loader"]["version"] for x in loaders if "-" not in x["loader"]["version"]]
            loader = max(released, key=vkey)
            if (1, 17) <= vkey(args.version) < (1, 18, 2):  # the newest cannot join any server: "BlockListSupplier ... not a subtype"
                loader = QUILT_OLDER[int(os.environ.get("E2E_TRY", "1")) - 1]
            elif not there(meta_url + "/" + loader + "/profile/json"):
                # Quilt's list can name a loader whose file its service does not have (0.30.2 on 26.4): the one before it then
                loader = next((v for v in sorted(released, key=vkey, reverse=True)[1:4] if there(meta_url + "/" + v + "/profile/json")), loader)
        profile = json.loads(fetch(meta_url + "/" + loader + "/profile/json"))
        args.build = loader
        say(args.loader, "loader", loader)
        main = profile["mainClass"]
        loader_cp = []
        for lib in profile["libraries"]:
            p = os.path.join(lib_dir, maven_path(lib["name"]))
            jobs.append((lib["url"].rstrip("/") + "/" + maven_path(lib["name"]), p, lib.get("sha1")))
            loader_cp.append(p)
        # the loader's own ASM wins over any the game lists
        names = {":".join(lib["name"].split(":")[:2]) for lib in profile["libraries"]}
        cp = loader_cp + [p for ga, p in named if ga not in names]
    index = info.get("assetIndex")
    if index:
        # every asset but the sounds, which are most of the download and which a game with no sound card never opens
        listed = json.loads(fetch(index["url"], os.path.join(args.shared, "assets", "indexes", index["id"] + ".json"), index["sha1"]))
        for name, obj in listed["objects"].items():
            if name.endswith(".ogg"):
                continue
            h = obj["hash"]
            jobs.append(("https://resources.download.minecraft.net/%s/%s" % (h[:2], h),
                         os.path.join(args.shared, "assets", "objects", h[:2], h), h))
    with concurrent.futures.ThreadPoolExecutor(16) as pool:
        list(pool.map(lambda j: fetch(j[0], j[1], j[2]), jobs))
    for jar in native_jars:
        with zipfile.ZipFile(jar) as z:
            for n in z.namelist():
                if n.endswith(".so") and "/" not in n.strip("/"):
                    z.extract(n, natives)
    extra = {"jvm": [], "game": [], "name": args.version}
    if args.loader == "forge" and vkey(args.version) < (1, 13):
        main, cp = launchwrapper(args, named, client, extra)
    elif args.loader in ("forge", "neoforge"):
        main, cp = modlauncher(args, info, named, client, extra)
    else:
        cp.append(client)
    return info, main, cp, natives, server, extra


def newest(versions, prefix):
    """The newest build whose name starts so: a released one, or a beta where there is nothing else yet."""
    fit = [x for x in versions if x.startswith(prefix) and "alpha" not in x and "snapshot" not in x and "+" not in x]
    if not fit:
        fail("no build %s* of the loader" % prefix)
    return max(fit, key=lambda x: ("beta" not in x, vkey(x, 9)))


def loader_build(args):
    """The build of Forge or NeoForge to play, and where its installer is: the recommended one, else the newest."""
    if args.loader == "forge":
        promos = json.loads(fetch(FORGE_PROMOS))["promos"]
        v = promos.get(args.version + "-recommended") or promos.get(args.version + "-latest")
        listed = re.findall(r"<version>([^<]+)</version>", fetch(FORGE_VERSIONS).decode())
        full = newest([x for x in listed if v is None or x.startswith(args.version + "-" + v)], args.version + "-")
        return full, FORGE_INSTALLER.format(v=full)
    if args.version == "1.20.1":
        full = newest(re.findall(r"<version>([^<]+)</version>", fetch(NEOFORGE_1201).decode()), "1.20.1-")
        return full, NEOFORGE_1201_INSTALLER.format(v=full)
    # NeoForge numbers its releases after the game's: 21.1.x is for 1.21.1, 26.1.0.x for 26.1
    parts = args.version.split(".")
    prefix = ".".join(parts[1:] + ["0"] * (3 - len(parts))) if parts[0] == "1" else ".".join(parts + ["0"] * (3 - len(parts)))
    full = newest(json.loads(fetch(NEOFORGE_VERSIONS))["versions"], prefix + ".")
    return full, NEOFORGE_INSTALLER.format(v=full)


def launchwrapper(args, named, client, extra):
    """Forge before 1.13, whose installer only installs from a window: its version json and its jar are read out of the
    installer, and its libraries fetched from where that json says, as every launcher does it."""
    full, url = loader_build(args)
    args.build = full
    say("forge", full)
    path = os.path.join(args.work, "installer", os.path.basename(url))
    fetch(url, path)
    lib_dir = os.path.join(args.shared, "libraries")
    own_cp, owned = [], set()
    with zipfile.ZipFile(path) as z:
        profile = json.loads(z.read("install_profile.json"))
        own = profile.get("versionInfo") or json.loads(z.read(profile["json"].lstrip("/")))
        for lib in own["libraries"]:
            if lib.get("clientreq") is False or not allowed(lib):
                continue
            p = os.path.join(lib_dir, maven_path(lib["name"]))
            owned.add(":".join(lib["name"].split(":")[:2]))
            own_cp.append(p)
            if lib["name"].startswith("net.minecraftforge:forge:"):
                inside = profile.get("install", {}).get("filePath") or next(
                    n for n in z.namelist() if n.startswith("maven/net/minecraftforge/forge/") and n.endswith(".jar"))
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, "wb") as f:
                    f.write(z.read(inside))
                continue
            said = lib.get("downloads", {}).get("artifact", {}).get("url")
            places = ([said] if said else []) + [base + maven_path(lib["name"]) for base in (
                "https://libraries.minecraft.net/", "https://maven.minecraftforge.net/", "https://repo1.maven.org/maven2/")]
            for i, place in enumerate(places):
                try:
                    fetch(place, p)
                    break
                except Exception:  # noqa: BLE001
                    if i == len(places) - 1:
                        fail("no " + lib["name"] + " anywhere")
    extra["name"] = own["id"]
    extra["template"] = own.get("minecraftArguments")
    return own["mainClass"], own_cp + [p for ga, p in named if ga not in owned] + [client]


def modlauncher(args, info, named, client, extra):
    """Forge or NeoForge as their own installer puts them in a launcher's folder, started as a launcher starts them:
    the installer's version json on top of the game's, its module path and arguments as written there."""
    root = os.path.join(args.work, "install")
    os.makedirs(root, exist_ok=True)
    with open(os.path.join(root, "launcher_profiles.json"), "w") as f:
        f.write('{"profiles": {}}')
    full, url = loader_build(args)
    args.build = full
    say(args.loader, full)
    installer = os.path.join(args.work, "installer", os.path.basename(url))
    fetch(url, installer)
    if vkey(args.version) < (1, 15):  # these installers want the game's own files there, as its launcher leaves them
        own = os.path.join(root, "versions", args.version, args.version)
        os.makedirs(os.path.dirname(own), exist_ok=True)
        with open(own + ".json", "w", encoding="utf-8") as f:
            json.dump(info, f)
        shutil.copyfile(client, own + ".jar")
        for ga, p in named:
            if ga == "com.mojang:realms":
                there = os.path.join(root, "libraries", os.path.relpath(p, os.path.join(args.shared, "libraries")))
                os.makedirs(os.path.dirname(there), exist_ok=True)
                shutil.copyfile(p, there)
    with open(os.path.join(args.work, "installer.log"), "w") as log:
        done = subprocess.run([args.java, "-jar", installer, "--installClient", root], cwd=os.path.dirname(installer),
                              stdout=log, stderr=subprocess.STDOUT, timeout=900)
    if done.returncode != 0:
        fail("the %s installer failed (installer.log has why)" % args.loader)
    found = []
    for d in os.listdir(os.path.join(root, "versions")):
        p = os.path.join(root, "versions", d, d + ".json")
        if os.path.isfile(p):
            j = json.load(open(p, encoding="utf-8"))
            if j.get("inheritsFrom") == args.version:
                found.append((d, j))
    if len(found) != 1:
        fail("the installer's version json: %s" % [d for d, _ in found])
    name, own = found[0]
    extra["name"] = name
    lib_dir = os.path.join(root, "libraries")
    # the game's jar under the loader's version name, as a launcher keeps it (the loader's ignoreList names it so)
    jar = os.path.join(root, "versions", name, name + ".jar")
    shutil.copyfile(client, jar)
    subst = {"${library_directory}": lib_dir, "${classpath_separator}": os.pathsep, "${version_name}": name}

    def expand(s):
        for k, val in subst.items():
            s = s.replace(k, val)
        return s

    def strings(items):
        out = []
        for a in items:
            if isinstance(a, str):
                out.append(expand(a))
            elif allowed(a):
                val = a.get("value")
                out.extend(expand(x) for x in (val if isinstance(val, list) else [val]))
        return out

    extra["jvm"] = strings(own.get("arguments", {}).get("jvm", []))
    extra["game"] = strings(own.get("arguments", {}).get("game", []))
    own_cp, owned = [], set()
    for lib in own.get("libraries", []):
        if not allowed(lib):
            continue
        a = lib.get("downloads", {}).get("artifact")
        p = os.path.join(lib_dir, a["path"] if a and a.get("path") else maven_path(lib["name"]))
        if not os.path.isfile(p):
            fail("the installer left out " + lib["name"])
        own_cp.append(p)
        owned.add(":".join(lib["name"].split(":")[:2]))
    cp = own_cp + [p for ga, p in named if ga not in owned] + [jar]
    say("%s main %s, %d jvm arguments, game arguments %s" % (name, own["mainClass"], len(extra["jvm"]), " ".join(extra["game"])))
    return own["mainClass"], cp


def put_mods(args, folder):
    """The newest release of each project for this game and loader, from Modrinth, checked against its SHA-1, with
    the projects each one requires."""
    os.makedirs(folder, exist_ok=True)
    wanted = [m.strip() for m in args.mods.split(",") if m.strip()]
    seen = set()
    while wanted:
        slug = wanted.pop(0)
        if slug in seen:
            continue
        seen.add(slug)
        listed = json.loads(fetch(MODRINTH.format(slug=slug, loader=args.loader, version=args.version)))
        ready = [v for v in listed if v.get("version_type") == "release"] or listed
        if not ready:
            fail("no %s for %s %s on Modrinth" % (slug, args.loader, args.version))
        f = next((x for x in ready[0]["files"] if x.get("primary")), ready[0]["files"][0])
        fetch(f["url"], os.path.join(folder, f["filename"]), f["hashes"]["sha1"])
        say("mod", slug, ready[0]["version_number"], f["filename"])
        seen.add(ready[0]["project_id"])
        wanted += [d["project_id"] for d in ready[0].get("dependencies", [])
                   if d.get("dependency_type") == "required" and d.get("project_id") and d["project_id"] not in seen]


def vkey(v, parts=3):
    return tuple(int(x) for x in re.findall(r"\d+", v)[:parts])


def java_for(version, loader):
    """The Java a launcher gives this game: what the game itself asks for."""
    v = vkey(version)
    return 25 if v >= (26,) else 21 if v >= (1, 20, 5) else 17 if v >= (1, 17) else 8


# Told to join on starting, 1.17 crashes (it draws the screen for that before it has its shaders), and Forge for 1.15 and
# 1.15.1 joins again with every step of loading, hundreds of times. These join from the menu, as a player does.
BY_MENU = {("vanilla", "1.17"), ("fabric", "1.17"), ("quilt", "1.17"), ("forge", "1.15"), ("forge", "1.15.1")}
QUILT_OLDER = ["0.26.4", "0.19.2"]


def by_menu():
    """Multiplayer, Direct Connection (the address is there already: lastServer in options.txt), Join Server; the places are
    those of a window of 854 by 480, whose menus are drawn at twice their size."""
    windows = xdo("search", "--onlyvisible", "--name", "Minecraft").stdout.split()
    if not windows:
        return
    xdo("windowactivate", windows[-1])
    for x, y in ((427, 284), (427, 396), (427, 356)):
        xdo("mousemove", "--window", windows[-1], x, y)
        time.sleep(0.7)
        xdo("click", 1)
        time.sleep(1.5)


class Door:
    """Where the client joins: it lets the connection through to the server once the game has finished loading, which is
    when its log has the last of what it loads, or, where nothing says so, has been silent for a few seconds."""

    HOLD = 27  # seconds; the client gives a server 30 to say something

    def __init__(self, address, port, to, log, last):
        self.to, self.log, self.last = to, log, last
        self.listen = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.listen.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.listen.bind((address, port))
        self.listen.listen(8)
        self.opened = False
        threading.Thread(target=self.run, daemon=True).start()

    def loaded(self):
        began = time.time()
        while time.time() - began < self.HOLD:
            silent = time.time() - os.path.getmtime(self.log)
            if self.last:
                with open(self.log, errors="replace") as f:
                    if silent > 1.5 and self.last in f.read():
                        break
            elif silent >= 4:
                break
            time.sleep(0.25)
        else:
            say("the game was still loading after %d s: let in as it is" % self.HOLD)

    def run(self):
        while True:
            try:
                client, _ = self.listen.accept()
            except OSError:
                return
            threading.Thread(target=self.through, args=(client,), daemon=True).start()

    def through(self, client):
        if not self.opened:
            self.loaded()
            self.opened = True
        server = socket.create_connection(self.to)
        for a, b in ((client, server), (server, client)):
            a.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            threading.Thread(target=self.pump, args=(a, b), daemon=True).start()

    @staticmethod
    def pump(a, b):
        try:
            while True:
                data = a.recv(65536)
                if not data:
                    break
                b.sendall(data)
        except OSError:
            pass
        for s in (a, b):
            try:
                s.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def close(self):
        self.listen.close()


def xdo(*words):
    return subprocess.run(["xdotool"] + [str(w) for w in words], capture_output=True, text=True, timeout=20)


def held(kind, what, seconds):
    xdo(kind + "down", what)
    time.sleep(seconds)
    xdo(kind + "up", what)


# Counts that go on by themselves while the player does nothing: not the same from one second to the next
MOVING = re.compile(r"(play_time|play_one_minute|total_world_time|time_since_|playOneMinute|timeSinceDeath|sneak_time|sneakTime)")
JUMPS, DUG = 3, {"grass": 1, "dirt": 2}
DUG_BEFORE_1_13 = {"dirt": 3}  # there the game itself counts grass as dirt


def take_hands(args):
    """Gives the game the keyboard and the mouse, and looks whether it has them. The pointer goes into the window first: a game
    that was closed before can leave it outside, and then the first click is one on the desktop, which takes the keyboard
    away again."""
    said = None
    for _ in range(5):
        windows = xdo("search", "--onlyvisible", "--name", "Minecraft").stdout.split()
        if not windows:  # SDL's, from 26.3 on, has its name where this search does not look; it is the one in front
            windows = xdo("getactivewindow").stdout.split()
        for window in reversed(windows):
            place = dict(re.findall(r"(\w+)=(\d+)", xdo("getwindowgeometry", "--shell", window).stdout))
            if int(place.get("WIDTH", 0)) < 400:
                continue  # not the game's own
            xdo("mousemove", "--window", window, int(place["WIDTH"]) // 2, int(place["HEIGHT"]) // 2)
            xdo("windowactivate", window)
            time.sleep(0.5)
            xdo("windowfocus", window)
            time.sleep(0.5)
            has = xdo("getwindowfocus").stdout.strip()
            if has in windows:
                return
            said = "window %s %s, the keyboard is with %s" % (window, place, has or "none")
        time.sleep(1)
    if not said:
        fail("the game has no window to play in")
    say("the keyboard may not be the game's: " + said)  # what play() does is counted in any case


def play(args, server):
    """What the player does, in about 35 seconds. Everything after this is compared with it."""
    v = vkey(args.version)
    ground = -60 if v >= (1, 18) else 4

    def to(x, y):
        command(server, "tp %s %s %s %s" % (NAME, x, y, x))
    time.sleep(3)
    take_hands(args)
    to(100.5, ground)
    time.sleep(2)
    xdo("click", 1)  # the first click only gives the mouse to the game, where it does not have it yet
    held("key", "w", 2)
    time.sleep(0.5)
    for _ in range(JUMPS):
        held("key", "space", 0.12)
        time.sleep(1)
    held("key", "shift", 1)
    to(120.5, ground)
    time.sleep(1.5)
    for _ in range(10):  # to straight down, where looking stops
        xdo("mousemove_relative", "--", 0, 200)
        time.sleep(0.05)
    held("mouse", 1, 8)  # grass, dirt, dirt; below them is bedrock
    time.sleep(0.5)
    cow = "Cow" if v < (1, 11) else "cow"
    command(server, "summon %s 120.5 %d 120.5 {HealF:1.0f,Health:1.0f}" % (cow, ground - 3))
    time.sleep(1.2)
    for _ in range(3):
        xdo("click", 1)
        time.sleep(0.8)
    if v >= (1, 12):
        command(server, "advancement grant %s only minecraft:story/root" % NAME)
        command(server, "advancement grant %s only minecraft:recipes/misc/charcoal" % NAME)
    else:
        command(server, "achievement give achievement.openInventory %s" % NAME)
    to(140.5, ground + 60)
    time.sleep(5)


def plain(stats):
    """A stats file, the server's or the agent's, as {name: count}: "minecraft:mined minecraft:dirt" or "stat.jump"."""
    out = {}
    if "stats" in stats and not stats.get("flat"):
        for kind, of in stats["stats"].items():
            for what, n in of.items():
                out[kind + " " + what] = n
        return out
    for k, n in (stats.get("flat") or stats).items():
        # 1.7.10's own file has numbers for blocks and items; the few that come up here
        m = re.fullmatch(r"(stat\.(?:mineBlock|useItem|craftItem|breakItem)\.)(\d+)", k)
        if m:
            k = m.group(1) + {"1": "minecraft.stone", "2": "minecraft.grass", "3": "minecraft.dirt"}.get(m.group(2), "?" + m.group(2))
        out[k] = n["value"] if isinstance(n, dict) else n
    return out


def compare(args, record, server_dir, player):
    """The agent's numbers beside the server's own, and beside what was done. Gives {figure: count}."""
    found = []
    for folder, _, files in os.walk(server_dir):
        if os.path.basename(folder) == "stats" and player + ".json" in files:
            found.append(os.path.join(folder, player + ".json"))
    if len(found) != 1:
        fail("the server's own statistics file: %s" % found)
    with open(found[0], encoding="utf-8") as f:
        raw = f.read()
    shutil.copyfile(found[0], os.path.join(args.work, "server-stats.json"))
    theirs, ours = plain(json.loads(raw)), plain(record)
    wrong = {k: (ours.get(k), theirs.get(k)) for k in set(ours) | set(theirs)
             if not MOVING.search(k) and ours.get(k, 0) != theirs.get(k, 0)}
    if wrong:
        fail("not what the server has (agent, server): %s" % wrong)
    late = {k: (ours.get(k), theirs.get(k)) for k in set(ours) | set(theirs)
            if MOVING.search(k) and "since" not in k and not (0 <= theirs.get(k, 0) - ours.get(k, 0) <= 20 * 60)}
    if late:
        fail("times that are not the server's of a moment ago (agent, server): %s" % late)

    old = vkey(args.version) < (1, 13)

    def custom(new, was):
        return ours.get("stat." + was, 0) if old else ours.get("minecraft:custom minecraft:" + new, 0)
    mined = {k.replace("grass_block", "grass").split(":")[-1].split(".")[-1]: n for k, n in ours.items()
             if k.startswith(("minecraft:mined ", "stat.mineBlock."))}
    killed = sum(n for k, n in ours.items() if k.startswith(("minecraft:killed ", "stat.killEntity.")))
    figures = {"jumps": custom("jump", "jump"), "walked_cm": custom("walk_one_cm", "walkOneCm"), "blocks": sum(mined.values()),
               "mobs": custom("mob_kills", "mobKills"), "deaths": custom("deaths", "deaths")}
    want = {"jumps": JUMPS, "blocks": sum(DUG.values()), "mobs": 1, "deaths": 1}
    off = {k: (figures[k], n) for k, n in want.items() if figures[k] != n}
    if off or mined != (DUG_BEFORE_1_13 if old else DUG) or killed != 1 or not 200 <= figures["walked_cm"] <= 3000:
        fail("not what was done: %s, dug %s, killed %s" % (figures, mined, killed))
    figures["compared"] = len(set(ours) | set(theirs))
    return figures


def start_server(args, server_jar, java):
    sdir = os.path.dirname(server_jar)
    with open(os.path.join(sdir, "eula.txt"), "w") as f:
        f.write("eula=true\n")
    flat = "minecraft\\:flat" if vkey(args.version) >= (1, 19) else "flat"
    with open(os.path.join(sdir, "server.properties"), "w") as f:
        f.write("\n".join(["online-mode=false", "white-list=false", "enforce-secure-profile=false", "level-type=" + flat,
                           "generate-structures=false", "spawn-monsters=false", "spawn-animals=true", "view-distance=3",
                           "simulation-distance=3", "server-port=25566", "server-ip=127.0.0.1", "motd=Portal stats agent e2e", "allow-flight=true",
                           "spawn-protection=0", "op-permission-level=4", ""]))
    log = open(os.path.join(args.work, "server.log"), "w")
    p = subprocess.Popen([java, "-Xmx1G", "-jar", "server.jar", "nogui"], cwd=sdir, stdin=subprocess.PIPE,
                         stdout=log, stderr=subprocess.STDOUT, text=True)
    return p


def server_said(args, pattern, timeout):
    end = time.time() + timeout
    path = os.path.join(args.work, "server.log")
    while time.time() < end:
        with open(path, errors="replace") as f:
            text = f.read()
        if re.search(pattern, text):
            return True
        time.sleep(1)
    return False


def command(server, line):
    server.stdin.write(line + "\n")
    server.stdin.flush()


def offline_uuid(name):
    md5 = bytearray(hashlib.md5(("OfflinePlayer:" + name).encode()).digest())
    md5[6] = (md5[6] & 0x0F) | 0x30
    md5[8] = (md5[8] & 0x3F) | 0x80
    return str(uuid.UUID(bytes=bytes(md5)))


def jdk_tool(java, tool):
    p = os.path.join(os.path.dirname(java), tool)
    return p if os.path.isfile(p) else None


def render_cpu(java, pid):
    jstack = jdk_tool(java, "jstack")
    if not jstack:
        return None, ""
    dump = subprocess.run([jstack, str(pid)], capture_output=True, text=True).stdout
    r = re.search(r'"(?:Render|Client) thread"[^\n]*cpu=([0-9.]+)ms', dump)
    if not r:  # Java 8 does not say it: the system does, by the thread's number
        n = re.search(r'"(?:Render|Client) thread"[^\n]*nid=0x([0-9a-f]+)', dump)
        if n:
            with open("/proc/%d/task/%d/stat" % (pid, int(n.group(1), 16))) as f:
                used = f.read().rsplit(")", 1)[1].split()
            return (int(used[11]) + int(used[12])) * 1000.0 / os.sysconf("SC_CLK_TCK"), dump
    return (float(r.group(1)) if r else None), dump


def failed(args, java, client, server, stats_dir, joined):
    """The agent fails on purpose: it must switch itself off, say so in one line of its own log, and leave the game
    playing on the server as if it were not there."""
    log = os.path.join(stats_dir, "agent.log")
    end = joined + args.wait
    while time.time() < end and client.poll() is None and not os.path.isfile(log):
        time.sleep(1)
    if not os.path.isfile(log):
        fail("no agent.log %d s after joining, with fail=%s" % (args.wait, args.fail))
    say("the agent switched itself off %.0f s after joining: %s" % (time.time() - joined, open(log).read().strip()))
    before, _ = render_cpu(java, client.pid)
    time.sleep(30)
    after, dump = render_cpu(java, client.pid)
    if client.poll() is not None:
        fail("the game stopped after the agent failed (exit %s)" % client.returncode)
    if before is None or after is None or after <= before:
        fail("the game's render thread did not go on (%s ms, then %s ms)" % (before, after))
    say("the game went on: its render thread used %.0f ms more in 30 s" % (after - before))
    if '"Portal stats"' in dump:
        fail("the agent's thread is still there after it switched itself off")
    command(server, "advancement grant %s only minecraft:story/root" % NAME)
    time.sleep(3)
    server_log = open(os.path.join(args.work, "server.log"), errors="replace").read()
    if "%s left the game" % NAME in server_log or "lost connection" in server_log:
        fail("the player left the server after the agent failed")
    say("the player is still on the server")
    command(server, "kick %s" % NAME)
    time.sleep(4)
    client.send_signal(signal.SIGTERM)
    try:
        client.wait(60)
    except subprocess.TimeoutExpired:
        client.kill()
    lines = [l for l in open(log).read().splitlines() if l.strip()]
    if len(lines) != 1 or "made on purpose" not in lines[0]:
        fail("the agent's log, want one line about the failure: %s" % lines)
    left = [f for f in os.listdir(stats_dir) if f.endswith(".json")]
    if left:
        fail("a statistics file after the agent switched itself off: %s" % left)
    out = open(os.path.join(args.work, "client.log"), errors="replace").read()
    if "portal_launcher" in out or "Portal stats" in out or "made on purpose" in out:
        fail("the game's output has the agent in it")
    say("the agent switched itself off and the game played on (fail=%s)" % args.fail)


def one(args):
    """One game, from its files to what the agent left. Gives what the table keeps of it."""
    java = args.java
    args.build = None
    result = {"loader": args.loader, "version": args.version, "java": java_for(args.version, args.loader)}

    info, main_class, cp, natives, server_jar, extra = prepare(args)
    say("Minecraft", args.version, args.loader, "main", main_class, "classpath", len(cp), "jars")
    result["build"] = args.build
    server = start_server(args, server_jar, java)
    if not server_said(args, r"Done \(", 300):
        server.kill()
        fail("the server did not start")
    say("server up")
    # Nothing comes by itself. Not with spawn-animals=false: with that a server takes away the cow play() brings as well.
    for rule in ("doMobSpawning", "spawn_mobs"):  # one name each time is unknown to the version, and only says so
        command(server, "gamerule %s false" % rule)
    command(server, "whitelist off")  # from 26.3 on a new server starts with it

    game = os.path.join(args.work, "game")
    os.makedirs(game, exist_ok=True)
    if args.mods:
        put_mods(args, os.path.join(game, "mods"))
    with open(os.path.join(game, "options.txt"), "w") as f:
        f.write("\n".join(["onboardAccessibility:false", "skipMultiplayerWarning:true", "joinedFirstServer:true",
                           "tutorialStep:none", "renderDistance:2", "simulationDistance:5", "maxFps:30", "soundDevice:\"\"",
                           "narrator:0", "pauseOnLostFocus:false", "graphicsMode:0", "fancyGraphics:false",
                           "lastServer:%s:25565" % own_address(), ""]))
    address = own_address()
    say("joining", address + ":25565")
    player = offline_uuid(NAME)
    log_path = os.path.join(args.work, "client.log")
    client_log = open(log_path, "w")
    newer = "quickPlay" in json.dumps(info.get("arguments", {}))
    # From 1.14 on the game says which textures it has put together, these last; with --server it joins long before that
    last = "textures/atlas/mob_effects.png-atlas" if not newer and vkey(args.version) >= (1, 14) else None
    door = Door(address, 25565, ("127.0.0.1", 25566), log_path, last)
    join = ["--quickPlayMultiplayer", address + ":25565"] if newer else ["--server", address, "--port", "25565"]
    menu = (args.loader, args.version) in BY_MENU
    if menu:
        join = []
    # Before 1.20 a token the services refuse (401) turns multiplayer off, and the game then passes over --server;
    # services it cannot reach at all leave it on, as for any player whose connection to Mojang is down.
    offline = [] if newer else ["-Dminecraft.api.%s.host=https://unreachable.invalid" % k for k in ("auth", "account", "session", "services")]
    # as the launcher adds it, with the version and loader; "any" lets it into games that are not on its list yet
    options = ["mc=" + args.version, "loader=" + args.loader, "any", "time"]
    if args.fail:
        options.append("fail=" + args.fail)
    elif not args.schedule:
        options.append("first=%d" % FIRST_ASK)
    agent = [] if args.no_agent else ["-javaagent:" + os.path.abspath(args.agent) + "=" + ",".join(options)]
    assets = os.path.join(args.shared, "assets")
    index = info.get("assetIndex", {}).get("id", "1")
    template = extra.get("template") or info.get("minecraftArguments")
    if template:
        # before 1.13 the arguments are one line with blanks to fill in
        blanks = {"auth_player_name": NAME, "version_name": extra["name"], "game_directory": game, "assets_root": assets,
                  "assets_index_name": index, "auth_uuid": player.replace("-", ""), "auth_access_token": "0", "user_type": "legacy",
                  "user_properties": "{}", "version_type": "release", "game_assets": assets}
        arguments = [re.sub(r"\$\{(\w+)\}", lambda m: blanks.get(m.group(1), ""), w) for w in template.split(" ")]
    else:
        arguments = ["--username", NAME, "--uuid", player.replace("-", ""), "--accessToken", "0",
                     "--userType", "msa" if vkey(args.version) >= (1, 20) else "legacy", "--version", extra["name"],
                     "--versionType", "release", "--gameDir", game, "--assetsDir", assets, "--assetIndex", index]
    cmd = [java, "-Xmx2G"] + agent + ["-Djava.library.path=" + natives] + offline + extra["jvm"] + [
        "-cp", os.pathsep.join(cp), main_class] + arguments + ["--width", "854", "--height", "480"] + extra["game"] + join
    # From 26.3 on the window is SDL's, which finds nothing it wants through GLX on Xvfb; 26.4 passes over a Vulkan with no
    # graphics card behind it, so OpenGL through EGL is what there is
    env = dict(os.environ, LIBGL_ALWAYS_SOFTWARE="1", SDL_VIDEO_FORCE_EGL="1", SDL_VIDEO_X11_FORCE_EGL="1")
    started = time.time()
    client = subprocess.Popen(cmd, cwd=game, stdout=client_log, stderr=subprocess.STDOUT, env=env)
    stats_dir = os.path.join(game, ".portal", "stats")
    try:
        end = time.time() + 300
        clicked = 0
        while not server_said(args, NAME + " joined the game", 2):
            if client.poll() is not None:
                fail("the game stopped before it was on the server (exit %s, client.log has why)" % client.returncode)
            with open(log_path, errors="replace") as f:
                said = f.read()
            if all("Failed to create backend " + b in said for b in ("Vulkan", "OpenGL")):  # it stays up with nothing to see
                for look in (["glxinfo", "-B"], ["eglinfo", "-B"], ["glxinfo", "-t"]):
                    if shutil.which(look[0]):
                        say(subprocess.run(look, capture_output=True, text=True, timeout=60).stdout[:6000])
                fail("the game has nothing to draw with here: " + "; ".join(re.findall(r"BackendCreationException: ([^\n]*)", said)))
            if menu and last in said and time.time() - os.path.getmtime(log_path) > 4 and time.time() - clicked > 25:
                by_menu()
                clicked = time.time()
            if time.time() > end:
                jstack = jdk_tool(java, "jstack")
                if jstack:
                    dump = subprocess.run([jstack, str(client.pid)], capture_output=True, text=True).stdout
                    for block in dump.split("\n\n"):
                        if "Render thread" in block or "Client thread" in block or "Portal" in block:
                            say(block)
                fail("the player never joined (client.log has why)")
        joined = time.time()
        say("in the world after %.0f s" % (joined - started))
        if args.fail:
            failed(args, java, client, server, stats_dir, joined)
            return result
        play(args, server)
        if client.poll() is not None:
            fail("the game stopped while playing (exit %s, client.log has why)" % client.returncode)
        if args.no_agent:
            time.sleep(20)
            if client.poll() is not None:
                fail("with no agent, the game stopped %.0f s after joining (exit %s)" % (time.time() - joined, client.returncode))
            say("no agent: the game played on the server")
            return result
        want = "server-" + hashlib.sha256(("server " + address + ":25565").encode()).hexdigest()[:24] + ".json"
        path = os.path.join(stats_dir, want)
        end = joined + args.wait
        while time.time() < end and client.poll() is None and not os.path.isfile(path):
            time.sleep(0.5)
        if not os.path.isfile(path):
            log = os.path.join(stats_dir, "agent.log")
            fail("no %s after %d s in the world; the agent's log: %s" % (want, time.time() - joined,
                 open(log).read().strip() if os.path.isfile(log) else "none"))
        say("file written %.0f s after joining" % (os.path.getmtime(path) - joined))
        time.sleep(1)
        record = json.loads(open(path, encoding="utf-8").read())
        command(server, "save-all")
        time.sleep(2)
        result["figures"] = compare(args, record, os.path.dirname(server_jar), player)
        say("the same as the server's own file, and as what was done:", json.dumps(result["figures"]))

        jstack = jdk_tool(java, "jstack")
        jcmd = jdk_tool(java, "jcmd")
        if jstack:
            dump = subprocess.run([jstack, str(client.pid)], capture_output=True, text=True).stdout
            m = re.search(r'"Portal stats"[^\n]*cpu=([0-9.]+)ms', dump)
            r = re.search(r'"(?:Render|Client) thread"[^\n]*cpu=([0-9.]+)ms', dump)
            if m:
                result["agent_cpu_ms"] = float(m.group(1))
                say("CPU: the agent's thread %s ms, the game's thread %s ms, over %.0f s"
                    % (m.group(1), r.group(1) if r else "?", time.time() - started))
        if jcmd:
            hist = subprocess.run([jcmd, str(client.pid), "GC.class_histogram"], capture_output=True, text=True).stdout
            ours = [line for line in hist.splitlines() if "portal_launcher.stats" in line]
            total = sum(int(line.split()[2]) for line in ours if len(line.split()) >= 4 and line.split()[2].isdigit())
            say("heap: the agent's own objects %d bytes in %d classes" % (total, len(ours)))

        command(server, "kick %s" % NAME)
        time.sleep(3)
        client.send_signal(signal.SIGTERM)
        try:
            client.wait(60)
        except subprocess.TimeoutExpired:
            client.kill()
    finally:
        # what the game showed, for the artifact
        if client.poll() is None and shutil.which("import"):
            subprocess.run(["import", "-window", "root", os.path.join(args.work, "screen.png")], capture_output=True)
        if client.poll() is None:
            client.kill()
        door.close()
        try:
            command(server, "stop")
            server.wait(40)
        except (OSError, subprocess.TimeoutExpired):
            server.kill()
        client_log.close()

    # What the agent left
    record = json.loads(open(path, encoding="utf-8").read())
    say("file:", json.dumps(record)[:600])
    if record.get("v") != 1 or record.get("kind") != "server":
        fail("v and kind")
    if record.get("uuid") != player:
        fail("uuid %s, want %s" % (record.get("uuid"), player))
    if "host" in record:
        fail("a host for a server reached by a private address")
    adv = record.get("advancements", {})
    if vkey(args.version) >= (1, 12):
        if "minecraft:story/root" not in adv or adv["minecraft:story/root"] < started * 1000 - 60000:
            fail("the advancement handed out: %s" % adv)
        if any("recipes/" in a for a in adv):
            fail("a recipe among the advancements")
        result["figures"]["advancements"] = len(adv)
    else:
        if record["flat"].get("achievement.openInventory") != 1:
            fail("the achievement handed out: %s" % {k: n for k, n in record["flat"].items() if "achievement" in k})
        result["figures"]["advancements"] = sum(1 for k in record["flat"] if k.startswith("achievement."))
    state = [w for line in open(os.path.join(stats_dir, "agent-state.txt")) if not line.startswith("#") for w in line.split()]
    if len(state) != 2 or state[0] != want[len("server-"):-len(".json")]:
        fail("the agent's state: %s" % state)
    if os.path.isfile(os.path.join(stats_dir, "agent.log")):
        fail("the agent's log: " + open(os.path.join(stats_dir, "agent.log")).read())
    out = open(log_path, errors="replace").read()
    named = [line for line in out.splitlines() if "portal_launcher" in line or "Portal stats" in line]
    if named:
        fail("the game's output has the agent in it:\n" + "\n".join(named[:10]))
    times = os.path.join(stats_dir, "agent-times.txt")
    if os.path.isfile(times):
        us = sorted(int(x) for x in open(times).read().split())
        result["game_thread_us"] = {"tasks": len(us), "median": us[len(us) // 2], "most": us[-1]}
        say("on the game's thread:", json.dumps(result["game_thread_us"]))
    return result


FIRST_ASK = 45  # seconds after joining: when everything play() does is over


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--games", required=True, help="loader:version, separated by commas")
    ap.add_argument("--javas", required=True, help="8=/path/to/java,17=...: the game is given the one it asks for")
    ap.add_argument("--agent", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--wait", type=int, default=150, help="seconds in the world to wait for the file")
    ap.add_argument("--schedule", action="store_true", help="with the agent's real times: it asks 45 to 90 seconds after joining")
    ap.add_argument("--fail", choices=["game", "watch"], help="make the agent fail on purpose, on the game's thread or its own, "
                    "and check the game plays on as if it were not there")
    ap.add_argument("--mods", default="", help="Modrinth projects to put in the mods folder, separated by commas")
    ap.add_argument("--no-agent", action="store_true", help="the same game with no agent: how it plays without it")
    ap.add_argument("--result", help=argparse.SUPPRESS)  # one game in a process of its own
    args = ap.parse_args()
    args.work = os.path.abspath(args.work)
    javas = dict(x.split("=", 1) for x in args.javas.split(","))
    games = [g.split(":") for g in args.games.split(",") if g]

    if args.result:
        args.loader, args.version = games[0]
        args.shared = os.path.dirname(args.work)
        args.java = javas[str(java_for(args.version, args.loader))]
        os.makedirs(args.work, exist_ok=True)
        try:
            result = dict(one(args), ok=True)
        except Failed as e:
            result = {"loader": args.loader, "version": args.version, "build": args.build, "ok": False, "why": str(e)}
        except Exception as e:  # noqa: BLE001
            traceback.print_exc()
            result = {"loader": args.loader, "version": args.version, "build": args.build, "ok": False, "why": "the check itself: %r" % e}
        with open(args.result, "w") as f:
            json.dump(result, f)
        say(("E2E OK " if result["ok"] else "E2E FAILED ") + args.loader + " " + args.version + (": " + result["why"] if not result["ok"] else ""))
        return 0 if result["ok"] else 1

    os.makedirs(args.work, exist_ok=True)
    results = []
    for loader, version in games:
        work = os.path.join(args.work, loader + "-" + version)
        out = os.path.join(args.work, "one.json")
        say("::group::%s %s" % (loader, version))
        cmd = [sys.executable, os.path.abspath(__file__)] + sys.argv[1:]
        cmd += ["--games", loader + ":" + version, "--work", work, "--result", out]
        for attempt in (1, 2):  # a mirror that is down for a moment, a window that came up late: once more, and said so
            if os.path.isfile(out):
                os.remove(out)
            shutil.rmtree(work, ignore_errors=True)
            try:
                subprocess.run(cmd, timeout=600, env=dict(os.environ, E2E_TRY=str(attempt)))
            except subprocess.TimeoutExpired:
                say("more than ten minutes")
            result = json.load(open(out)) if os.path.isfile(out) else {"loader": loader, "version": version, "ok": False, "why": "no result"}
            if result["ok"]:
                break
        if attempt > 1:
            result["tries"] = attempt
        results.append(result)
        say("::endgroup::")
        say(("OK      " if result["ok"] else "FAILED  ") + loader + " " + version + ("" if result["ok"] else ": " + result["why"][:300]))
        # the logs and what was kept stay for the artifact; the game's own files make room for the next one
        for big in ("versions", "install", "natives", "installer", "game/saves", "game/mods", "server"):
            shutil.rmtree(os.path.join(work, big), ignore_errors=True)
    with open(os.path.join(args.work, "results.json"), "w") as f:
        json.dump(results, f, indent=1)
    return 0 if all(r["ok"] for r in results) else 1


if __name__ == "__main__":
    sys.exit(main())
