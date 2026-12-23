#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The packaged Portal and real games, on Linux and macOS, as a player has them (see README.md beside this file).

    portal_check.py play  --portal <program> --out DIR [--qml launcher/qml] [--cases 26.4.1,1.21.1+fabric,...] [--titles-only]
    portal_check.py pages --portal <program> --out DIR --qml launcher/qml [--languages de,ru] [--pages home,library]
    portal_check.py first --portal <program> --out DIR [--languages de,ja]
    portal_check.py links --portal <program> --out DIR

`play` opens Portal on a throwaway data folder, asks it to start each game the way a shortcut does, and follows the
game: its title screen, then a world. Portal fetches the Java, the game and the loader itself. `pages` opens the
packaged Portal with the interface read from a copy of --qml that walks through the pages, takes a picture of each and
lists every text that does not fit. `first` opens it with an empty data folder on a computer set to each language, and
`links` asks the system to open the links a website has for Portal.

Nothing here knows a real account or reaches Portal's service: the data folder holds the made-up player the repository's
other checks use, accounts are switched off, and the service's address points at a closed port on this computer. Games
start offline and join only a server on this computer.

Python's standard library only.
"""

import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import urllib.parse
import urllib.request
import zipfile

MAC = sys.platform == "darwin"
WINDOWS = sys.platform == "win32"  # the page walk only; games and links there are checked elsewhere
META = "https://meta.prismlauncher.org/v1/"
MANIFEST = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"
PLAYER = "PortalTest"
WORLD = "Tëst world 測試"  # a space, an accent and another script, as players name theirs
LOADERS = {"fabric": "net.fabricmc.fabric-loader", "forge": "net.minecraftforge", "neoforge": "net.neoforged",
           "quilt": "org.quiltmc.quilt-loader"}
CASES = "26.4.1,1.21.1+fabric,1.20.1+forge,1.16.5,1.12.2+forge,1.7.10"
# The game is past its loading screen once it says one of these
TITLE = re.compile(r"Sound engine started|Error starting SoundSystem|Starting up SoundSystem|SoundSystem shutting down|"
                   r"Failed to open OpenAL|Created: \d+x\d+.*(blocks|textures).*atlas")
BROKEN_QML = re.compile(r"is not installed|is not a type|ReferenceError|TypeError|Unable to assign|"
                        r"Cannot assign to non-existent|using the classic window")


def say(*a):
    print(*a, flush=True)


def fetch(url):
    for attempt in range(4):
        try:
            headers = {"User-Agent": "portal-platform-check"}
            # Without it GitHub answers 60 times an hour for everybody on this computer's address
            if url.startswith("https://api.github.com/") and os.environ.get("GH_TOKEN"):
                headers["Authorization"] = "Bearer " + os.environ["GH_TOKEN"]
            req = urllib.request.Request(url, headers=headers)
            with urllib.request.urlopen(req, timeout=120) as r:
                return r.read()
        except Exception as e:  # noqa: BLE001
            if attempt == 3:
                raise
            say("  again:", url, e)
            time.sleep(3 * (attempt + 1))


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)


def read(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def vkey(v):
    return tuple(int(x) for x in re.findall(r"\d+", v)[:3])


# ---------------------------------------------------------------- the data folder

def make_data(data, language=None, seen=True, theme="dark"):
    """A data folder as a player's, past the first start (or, with seen=False, before it)."""
    os.makedirs(os.path.join(data, "instances"), exist_ok=True)
    # keeps portal:// and the menu entry away from this folder's copy
    write(os.path.join(data, ".portal-fixture"), "")
    cfg = ["[General]", "ApplicationTheme=" + theme, "PortalTheme=" + theme, "IgnoreJavaWizard=true",
           "AutomaticJavaDownload=true", "AutomaticJavaSwitch=true", "UserAskedAboutAutomaticJavaDownload=true",
           "PortalAccountEnabled=false", "MinMemAlloc=512", "MaxMemAlloc=2048"]
    if language:
        cfg.append("Language=" + language)
    if seen:
        cfg.append("ShellOnboarding=returning")
    write(os.path.join(data, "portallauncher.cfg"), "\n".join(cfg) + "\n")
    write(os.path.join(data, "portallauncher_update.cfg"), "[General]\nauto_check=false\nupdate_interval=86400\n")
    if seen:
        write(os.path.join(data, "accounts.json"), json.dumps({"formatVersion": 3, "accounts": [{
            "type": "MSA", "msa-client-id": "lab-player", "active": True,
            "entitlement": {"ownsMinecraft": True, "canPlayMinecraft": True},
            "profile": {"id": "00000000000040008000000000000001", "name": "WrenHollow", "capes": [],
                        "skin": {"id": "fixture", "url": "", "variant": "CLASSIC", "data": ""}}}]}))


def loader_version(uid, game):
    versions = json.loads(fetch(META + uid + "/index.json"))["versions"]
    fits = [v for v in versions if any(r.get("uid") == "net.minecraft" and r.get("equals") == game for r in v.get("requires", []))]
    if not fits:  # Fabric and Quilt fit every game that has an intermediary
        fits = versions
    return next((v for v in fits if v.get("recommended")), fits[0])["version"]


def make_instance(data, ident, name, game, loader=None):
    root = os.path.join(data, "instances", ident)
    write(os.path.join(root, "instance.cfg"), "\n".join(
        ["[General]", "ConfigVersion=1.3", "InstanceType=OneSix", 'name="%s"' % name, "iconKey=default"]) + "\n")
    components = [{"uid": "net.minecraft", "version": game, "important": True}]
    if loader:
        uid = LOADERS[loader]
        if loader in ("fabric", "quilt"):
            components.append({"uid": "net.fabricmc.intermediary", "version": game, "dependencyOnly": True})
        components.append({"uid": uid, "version": loader_version(uid, game)})
    write(os.path.join(root, "mmc-pack.json"), json.dumps({"components": components, "formatVersion": 1}))
    write(os.path.join(root, "minecraft", "options.txt"), options(game))
    return root


def make_pack(path, name, game, loader=None):
    """A pack with nothing in it but the game's version and a loader. Portal fetches both when it takes it in.

    An instance that is only put down in the folder has none of its files yet, and a start without an account
    fetches no game."""
    wants = {"minecraft": game}
    if loader:
        wants[{"fabric": "fabric-loader", "quilt": "quilt-loader"}.get(loader, loader)] = loader_version(LOADERS[loader], game)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("modrinth.index.json", json.dumps({"formatVersion": 1, "game": "minecraft", "versionId": "1", "name": name,
                                                      "files": [], "dependencies": wants}))
        z.writestr("overrides/options.txt", options(game))


def options(game):
    return "\n".join(
        ["onboardAccessibility:false", "skipMultiplayerWarning:true", "joinedFirstServer:true", "tutorialStep:none",
         "renderDistance:4", "simulationDistance:5", "maxFps:30", "narrator:0", "pauseOnLostFocus:false",
         "guiScale:2", "lang:" + ("en_US" if vkey(game) < (1, 11) else "en_us"), ""])


# ---------------------------------------------------------------- pictures

def picture(path):
    """The whole screen into a PNG. Says whether there is more than one flat colour on it."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    cmd = (["screencapture", "-x", path] if MAC else ["grim", path] if os.environ.get("WAYLAND_DISPLAY")
           else ["import", "-window", "root", path])
    try:
        done = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.TimeoutExpired) as e:
        return "no picture: %s" % e
    if not os.path.isfile(path):
        return "no picture: " + (done.stderr or "").strip()
    share = flat_share(path)
    return "flat" if share is not None and share > 0.97 else "drawn"


def game_picture(path, pid):
    """The whole screen into <path>, the game's window alone into <path>-window.png. The window is what is judged: around
    it is Portal, and a black window on a busy screen would pass for a drawn one."""
    whole = picture(path)
    if whole.startswith("no picture"):
        return whole
    alone = path[:-4] + "-window.png"
    try:
        if MAC:
            where = game_window_mac(pid)
            cmd = where and ["screencapture", "-x", "-R", "%d,%d,%d,%d" % where, alone]
        elif os.environ.get("WAYLAND_DISPLAY"):
            where = game_window_sway(pid)
            cmd = where and ["grim", "-g", "%d,%d %dx%d" % where, alone]
        else:
            ids = subprocess.run(["xdotool", "search", "--onlyvisible", "--name", "^Minecraft"], capture_output=True, text=True, timeout=20).stdout.split()
            cmd = ids and ["import", "-window", ids[-1], alone]
        if not cmd:
            return "without the game's window"
        subprocess.run(cmd, capture_output=True, timeout=60)
    except (OSError, ValueError, KeyError, subprocess.TimeoutExpired) as e:
        return "without the game's window: %s" % e
    share = flat_share(alone)
    return "of the game's window failed" if share is None else "flat" if share > 0.97 else "drawn"


def game_window_mac(pid):
    """Where the game's window is (x, y, width, height), as macOS lists it: the largest one of that process."""
    script = """ObjC.import('CoreGraphics'); ObjC.import('Foundation')
const all = ObjC.deepUnwrap(ObjC.castRefToObject($.CGWindowListCopyWindowInfo(17, 0)))
JSON.stringify(all.filter(w => w.kCGWindowOwnerPID === %d).map(w => w.kCGWindowBounds))""" % pid
    done = subprocess.run(["osascript", "-l", "JavaScript", "-e", script], capture_output=True, text=True, timeout=30)
    if done.returncode:
        raise ValueError(done.stderr.strip()[:200])
    found = [(b["X"], b["Y"], b["Width"], b["Height"]) for b in json.loads(done.stdout)]
    return max(found, key=lambda b: b[2] * b[3], default=None)


def game_window_sway(pid):
    def walk(node):
        if node.get("pid") == pid and node.get("type") in ("con", "floating_con"):
            r = node["rect"]
            yield r["x"], r["y"], r["width"], r["height"]
        for kid in node.get("nodes", []) + node.get("floating_nodes", []):
            yield from walk(kid)
    tree = subprocess.run(["swaymsg", "-t", "get_tree", "-r"], capture_output=True, text=True, timeout=20).stdout
    return max(walk(json.loads(tree)), key=lambda b: b[2] * b[3], default=None)


def flat_share(png):
    """How much of the middle of a picture has its most common colour, from a small BMP the system's own tool makes."""
    with tempfile.TemporaryDirectory() as tmp:
        bmp = os.path.join(tmp, "small.bmp")
        cmd = (["sips", "-Z", "160", "-s", "format", "bmp", png, "--out", bmp] if MAC
               else ["convert", png, "-resize", "160x160", "-type", "TrueColor", "BMP3:" + bmp])
        try:
            subprocess.run(cmd, capture_output=True, timeout=60)
            with open(bmp, "rb") as f:
                return bmp_flat_share(f.read())
        except (OSError, subprocess.TimeoutExpired, ValueError, struct.error):
            return None


def bmp_flat_share(raw):
    if raw[:2] != b"BM":
        raise ValueError("not a BMP")
    start = struct.unpack_from("<I", raw, 10)[0]
    width, height, _, bits = struct.unpack_from("<iiHH", raw, 18)
    height = abs(height)
    step = bits // 8
    if step not in (3, 4):
        raise ValueError("%d bits" % bits)
    line = (width * step + 3) & ~3
    seen = {}
    for y in range(height // 4, height * 3 // 4):
        for x in range(width // 4, width * 3 // 4):
            at = start + y * line + x * step
            key = (raw[at] >> 4, raw[at + 1] >> 4, raw[at + 2] >> 4)
            seen[key] = seen.get(key, 0) + 1
    return max(seen.values()) / sum(seen.values())


# ---------------------------------------------------------------- Portal

class Portal:
    """The packaged launcher on one data folder. What it says goes to <out>/portal-<name>.log."""

    def __init__(self, program, data, out, name, env=None, args=()):
        self.program, self.data, self.args = program, data, list(args)
        self.log = os.path.join(out, "portal-%s.log" % name)
        # Portal keeps to itself which of its tasks failed and why; here it says so
        self.env = dict(os.environ, PORTAL_API_URL="http://127.0.0.1:9", PORTAL_NO_DESKTOP_ENTRY="1",
                        QT_LOGGING_RULES="launcher.task.warning=true;launcher.task.critical=true")
        # A runner's own Qt must not lend the package a part it is missing
        for key in list(self.env):
            if key.startswith(("QT_ROOT", "QT_PLUGIN", "QML", "Qt6", "QTWEBENGINE", "DYLD_")) or key == "LD_LIBRARY_PATH":
                del self.env[key]
        for key in [k for k in self.env if k.startswith("JAVA_HOME")]:  # and its Javas are not a player's
            del self.env[key]
        self.env.update(env or {})  # Last: the check's own settings have names like the ones above
        self.process = None

    def open(self, limit=120):
        os.makedirs(os.path.dirname(self.log), exist_ok=True)
        self.process = subprocess.Popen([self.program, "-d", self.data, *self.args], env=self.env,
                                        stdout=open(self.log, "w"), stderr=subprocess.STDOUT)
        end = time.time() + limit
        while time.time() < end:
            text = self.said()
            if "<> Shell: first frame." in text:
                return None
            if "using the classic window" in text:
                return "Portal fell back to the classic window"
            if self.process.poll() is not None:
                return "Portal ended by itself with code %s" % self.process.returncode
            time.sleep(0.5)
        return "Portal drew nothing in %d s" % limit

    def said(self):
        """What Portal has said. On Windows it has no console, and only its own log has it."""
        return read(os.path.join(self.data, "logs", "PortalLauncher-0.log") if WINDOWS else self.log)

    def ask(self, *args, limit=60):
        """A second start with a request, which the open Portal answers. (exit code, what it printed)"""
        try:
            done = subprocess.run([self.program, "-d", self.data, *args, "--json"], env=self.env, capture_output=True,
                                  text=True, timeout=limit)
        except subprocess.TimeoutExpired:
            return -1, "no answer in %d s" % limit
        return done.returncode, (done.stdout or done.stderr).strip()

    def failures(self, since=0):
        """What Portal's own tasks failed with, after the first `since` characters of what it said."""
        return [m.group(0)[:400] for m in re.finditer(r"Task .*(?:failed|aborted).*", self.said()[since:])]

    def alive(self):
        return self.process is not None and self.process.poll() is None

    def close(self):
        if not self.alive():
            return
        self.process.send_signal(signal.SIGTERM)
        try:
            self.process.wait(15)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()


# ---------------------------------------------------------------- the game

def processes():
    out = subprocess.run(["ps", "-axww", "-o", "pid=,args="], capture_output=True, text=True, errors="replace").stdout
    for line in out.splitlines():
        pid, _, args = line.strip().partition(" ")
        if pid.isdigit():
            yield int(pid), args


def game_process(ident):
    for pid, args in processes():
        if "/%s/natives" % ident in args and "java" in args.split(" -")[0]:
            return pid, args
    return None, ""


def architecture(program):
    if not program:
        return "?"
    said = subprocess.run(["file", "-bL", program], capture_output=True, text=True).stdout
    return ("arm64" if "arm64" in said or "aarch64" in said else "x86_64" if "x86" in said else said.strip()[:60])


def java_of(data, args):
    """The Java a game runs on, from its command line. Portal keeps the ones it fetched in <data>/java."""
    m = re.match(r"(.*?/bin/java)(?= -)", args)
    return m.group(1) if m else ""


class Game:
    """One game that Portal starts, followed until it is where it should be or gone."""

    def __init__(self, portal, ident, root):
        self.portal, self.ident, self.root = portal, ident, root
        self.button = None
        self.pid, self.args = None, ""

    def logs(self):
        """What the game wrote since this start."""
        text = read(os.path.join(self.root, "minecraft", "logs", "latest.log"))
        return text if text else read(os.path.join(self.root, "minecraft", "output-client.log"))

    def start(self, *target, limit, look=None):
        """Has Portal start it. `look`: where a picture of Portal goes when nothing has come up after 20 s."""
        latest = os.path.join(self.root, "minecraft", "logs", "latest.log")
        if os.path.exists(latest):
            os.remove(latest)
        before = len(self.portal.said())
        if self.button:  # The last Stop is over, so the next one counts again
            write(self.button, "")
            time.sleep(3)
        code, answer = self.portal.ask("--launch", self.ident, "--offline", PLAYER, *target)
        if code != 0:
            return "Portal would not start it (exit %d): %s" % (code, answer[:300])
        asked = time.time()
        while time.time() < asked + limit:
            self.pid, self.args = game_process(self.ident)
            if self.pid:
                return None
            if not self.portal.alive():
                return "Portal went down while it got the game ready"
            stopped = [line for line in self.portal.failures(before) if "LaunchTask" in line]
            if stopped:
                time.sleep(2)
                picture(look or os.path.join(os.path.dirname(self.portal.log), "shots", self.ident + "-not-started.png"))
                return "Portal gave up starting it: " + stopped[0]
            if look and time.time() > asked + 20:
                picture(look)
                look = None
            time.sleep(1)
        return "no game after %d s of getting it ready" % limit

    def until(self, pattern, limit):
        end = time.time() + limit
        while time.time() < end:
            if re.search(pattern, self.logs()):
                return None
            if game_process(self.ident)[0] is None:
                time.sleep(2)
                return None if re.search(pattern, self.logs()) else "the game ended by itself"
            time.sleep(1)
        return "nothing after %d s" % limit

    def shot(self, path, tries=20):
        """Waits for the game to have drawn something, then takes the picture."""
        said = ""
        for _ in range(tries):
            time.sleep(2)
            said = game_picture(path, self.pid)
            if said == "drawn":
                time.sleep(4)
                return game_picture(path, self.pid)
        return said

    def stop(self, button=None):
        """Ends the game: with Portal's own Stop where the check can press it (see STOP), else as the system would."""
        pid = game_process(self.ident)[0]
        if not pid:
            return "it was gone already"
        if button:
            self.button = button
            write(button, self.ident)
        else:
            os.kill(pid, signal.SIGTERM)
        end = time.time() + 45
        while time.time() < end:
            if game_process(self.ident)[0] is None:
                return "closed by Portal's Stop" if button else "closed"
            time.sleep(1)
        os.kill(pid, signal.SIGKILL)
        return "Portal's Stop did not end it" if button else "had to be killed"


class Server:
    """Mojang's own server for a version, offline and on this computer only, on the Java that Portal fetched."""

    def __init__(self, work, game, java, port):
        self.dir, self.java, self.port = os.path.join(work, "server-" + game), java, port
        os.makedirs(self.dir, exist_ok=True)
        entry = next(v for v in json.loads(fetch(MANIFEST))["versions"] if v["id"] == game)
        info = json.loads(fetch(entry["url"]))
        with open(os.path.join(self.dir, "server.jar"), "wb") as f:
            f.write(fetch(info["downloads"]["server"]["url"]))
        write(os.path.join(self.dir, "eula.txt"), "eula=true\n")
        flat = "minecraft\\:flat" if vkey(game) >= (1, 19) else "flat" if vkey(game) >= (1, 13) else "FLAT"
        write(os.path.join(self.dir, "server.properties"), "\n".join(
            ["online-mode=false", "enforce-secure-profile=false", "level-type=" + flat, "generate-structures=true",
             "spawn-monsters=false", "view-distance=5", "simulation-distance=5", "server-ip=127.0.0.1",
             "server-port=%d" % port, "motd=Portal check", "allow-flight=true", "gamemode=1", "force-gamemode=true", ""]))
        self.log = os.path.join(self.dir, "said.log")
        self.process = None

    def start(self, limit=240):
        self.process = subprocess.Popen([self.java, "-Xmx1G", "-jar", "server.jar", "nogui"], cwd=self.dir,
                                        stdin=subprocess.PIPE, stdout=open(self.log, "w"), stderr=subprocess.STDOUT, text=True)
        end = time.time() + limit
        while time.time() < end and self.process.poll() is None:
            if "Done (" in read(self.log):
                return None
            time.sleep(1)
        return "the server did not come up: " + read(self.log)[-400:]

    def saw(self, text, limit):
        end = time.time() + limit
        while time.time() < end:
            if text in read(self.log):
                return True
            time.sleep(1)
        return False

    def stop(self):
        if self.process is None or self.process.poll() is not None:
            return
        try:
            self.process.stdin.write("stop\n")
            self.process.stdin.flush()
            self.process.wait(60)
        except (OSError, subprocess.TimeoutExpired):
            self.process.kill()


def facts(text):
    """What the game says about its graphics and its libraries, for the table."""
    out = {}
    for key, pattern in (("lwjgl", r"LWJGL (?:Version|version)[: ]+([^\s,\"]+)"),
                         ("graphics", r"(?:OpenGL:|GL info:|Using graphics backend|OpenGL Version)\s*([^\n]{3,140})"),
                         ("sound", r"(Sound engine started|Error starting SoundSystem|Failed to open OpenAL[^\n]*)")):
        m = re.search(pattern, text)
        if m:
            out[key] = m.group(1).strip()
    return out


def sounds_missing(data):
    """Of the files the lists of sounds and languages name, how many are not there: "3 of 4000"."""
    wanted = set()
    lists = os.path.join(data, "assets", "indexes")
    for name in os.listdir(lists) if os.path.isdir(lists) else []:
        for thing in json.loads(read(os.path.join(lists, name)))["objects"].values():
            wanted.add((thing["hash"], thing["size"]))
    away = [h for h, size in wanted if file_size(os.path.join(data, "assets", "objects", h[:2], h)) != size]
    return "%d of %d" % (len(away), len(wanted))


def file_size(path):
    return os.path.getsize(path) if os.path.isfile(path) else -1


def play_case(args, portal, case, port):
    game, _, loader = case.partition("+")
    ident = root = None
    row = {"case": case, "title": "not reached", "world": "not tried" if args.titles_only else "not reached"}
    began = time.time()
    play = Game(portal, "", "")
    shots = os.path.join(args.out, "shots")
    server = None
    try:
        pack = os.path.join(args.work, "packs", "Check %s.mrpack" % case)
        make_pack(pack, "Check " + case, game, loader or None)
        code, answer = portal.ask("--import-instance", pack, limit=args.fetch_limit)
        if code != 0:
            row["problem"] = "Portal did not take the pack in (exit %d): %s" % (code, answer[-400:])
            row["shot"] = picture(os.path.join(shots, "import-failed-%s.png" % case))
            return row
        made = json.loads(answer)["instance"]
        ident, root = made["id"], made["path"]
        if portal.failures():
            row["failed_tasks"] = portal.failures()[-6:]
        row["sounds_missing"] = sounds_missing(portal.data)
        play.ident, play.root = ident, root
        row["fetched_s"] = round(time.time() - began)
        if vkey(game)[:2] == (1, 16):
            # 1.16.4 and 1.16.5 turn multiplayer off for a sign-in Mojang refuses, and leave it on when it cannot be
            # asked. Portal takes no Java arguments over from a pack, so they are written down here, as a player's own.
            hosts = " ".join("-Dminecraft.api.%s.host=https://unreachable.invalid" % k for k in ("auth", "account", "session", "services"))
            cfg = os.path.join(root, "instance.cfg")
            write(cfg, read(cfg).replace("[General]\n", '[General]\nOverrideJavaArgs=true\nJvmArgs="%s"\n' % hosts, 1))
        why = play.start(limit=300, look=os.path.join(shots, ident + "-waiting.png"))
        if why:
            row["problem"] = why
            return row
        row["ready_s"] = round(time.time() - began)
        java = java_of(portal.data, play.args)
        row["java"] = java.replace(portal.data, "<data>")
        row["java_arch"] = architecture(java)
        why = play.until(TITLE, 300)
        if why:
            row["problem"] = "title screen: " + why
            row["shot"] = picture(os.path.join(shots, ident + "-title-failed.png"))
            return row
        row["title_shot"] = play.shot(os.path.join(shots, ident + "-title.png"))
        row.update(facts(play.logs() + read(os.path.join(portal.data, "logs", "PortalLauncher-0.log"))))
        if play.until(r"$^", 3) == "the game ended by itself":
            row["problem"] = "the game ended on its title screen"
            return row
        row["title"] = "seen" if row["title_shot"] == "drawn" else "running, picture " + row["title_shot"]
        row["closed"] = play.stop(args.stop_button)
        if not row["closed"].startswith("closed"):
            row["problem"] = row["closed"]
        if args.titles_only or "problem" in row:
            return row

        # The second start is a player's: everything is there, and it goes straight into a world.
        server = Server(args.work, game, java, port)
        why = server.start()
        if why:
            row["problem"] = why
            return row
        single = vkey(game) >= (1, 20)
        if single:
            server.stop()
            shutil.copytree(os.path.join(server.dir, "world"), os.path.join(root, "minecraft", "saves", WORLD))
            target, marker = ("--world", WORLD), re.escape(PLAYER) + r"(\[.*\])? (joined the game|logged in with entity id)"
        else:
            target, marker = ("--server", "127.0.0.1:%d" % port), None
        time.sleep(3)
        again = time.time()
        why = play.start(*target, limit=180)
        if not why and marker:
            why = play.until(marker, 300)
        elif not why and not server.saw(PLAYER + " joined the game", 300):
            why = "the player never reached the server"
        if why:
            row["problem"] = "world: " + why
            row["shot"] = picture(os.path.join(shots, ident + "-world-failed.png"))
            return row
        time.sleep(8)
        row["world_shot"] = play.shot(os.path.join(shots, ident + "-world.png"))
        row["world_s"] = round(time.time() - again)
        time.sleep(10)
        if game_process(ident)[0] is None:
            row["problem"] = "the game ended in the world"
            return row
        row["world"] = ("own world" if single else "on a server") + ("" if row["world_shot"] == "drawn" else ", picture " + row["world_shot"])
        row["closed"] = play.stop(args.stop_button)
        if not row["closed"].startswith("closed"):
            row["problem"] = row["closed"]
        time.sleep(4)
        row["natives_left"] = os.path.isdir(os.path.join(root, "natives"))
        return row
    except Exception as e:  # noqa: BLE001
        row["problem"] = "the check itself: %s: %s" % (type(e).__name__, e)
        return row
    finally:
        if ident:
            play.stop()
        if server:
            server.stop()
        row["took_s"] = round(time.time() - began)
        if not ident:
            return row
        keep = os.path.join(args.out, "games", ident)
        os.makedirs(keep, exist_ok=True)
        for part in (os.path.join("minecraft", "logs"), os.path.join("minecraft", "crash-reports")):
            if os.path.isdir(os.path.join(root, part)):
                shutil.copytree(os.path.join(root, part), os.path.join(keep, os.path.basename(part)), dirs_exist_ok=True)
        hs = [f for f in os.listdir(os.path.join(root, "minecraft")) if f.startswith("hs_err")] if os.path.isdir(os.path.join(root, "minecraft")) else []
        for f in hs:
            shutil.copy(os.path.join(root, "minecraft", f), keep)
        if server and os.path.isfile(server.log):
            shutil.copy(server.log, os.path.join(keep, "server.log"))


def play(args):
    data = os.path.join(args.work, args.data_name)
    make_data(data)
    extra, args.stop_button = {}, None
    if args.qml:
        args.stop_button = os.path.join(args.work, "stop.txt")
        write(args.stop_button, "")
        qml = os.path.join(args.work, "qml")
        shutil.copytree(args.qml, qml)
        add_to_window(qml, STOP % json.dumps("file://" + urllib.parse.quote(args.stop_button)))
        extra = {"PORTAL_QML_DIR": qml, "QML_XHR_ALLOW_FILE_READ": "1"}
    portal = Portal(args.portal, data, args.out, "play", extra)
    why = portal.open()
    time.sleep(5)
    say("Portal on the screen:", why or picture(os.path.join(args.out, "shots", "portal.png")))
    rows = []
    if why:
        say("::error::" + why)
        say(read(portal.log)[-6000:])
        return 1
    code, answer = portal.ask("--list")
    say("a second start asks the open Portal for its instances: exit", code, answer[:200].replace("\n", " "))
    try:
        for n, case in enumerate(args.cases.split(",")):
            say("::group::" + case)
            if not portal.alive():
                say("::error::Portal is gone; opening it again")
                portal.open()
            row = play_case(args, portal, case, args.port + n)
            rows.append(row)
            say(json.dumps(row, indent=1, ensure_ascii=False))
            say("::endgroup::")
            say("%s: title %s, world %s%s" % (case, row["title"], row["world"], ", " + row["problem"] if "problem" in row else ""))
            write(os.path.join(args.out, "games.json"), json.dumps(rows, indent=1, ensure_ascii=False))
    finally:
        time.sleep(2)
        picture(os.path.join(args.out, "shots", "portal-after.png"))
        portal.close()
        logs = os.path.join(data, "logs")
        if os.path.isdir(logs):
            shutil.copytree(logs, os.path.join(args.out, "portal-logs"), dirs_exist_ok=True)
    table(rows)
    bad = [r for r in rows if "problem" in r or r["title"] != "seen" or "picture" in r["world"]]
    for r in bad:
        say("::error::%s: %s" % (r["case"], r.get("problem", "title %s, world %s" % (r["title"], r["world"]))))
    return 1 if bad else 0


def table(rows):
    lines = ["| Minecraft | Title screen | World | Java | Graphics | Trouble |", "| --- | --- | --- | --- | --- | --- |"]
    for r in rows:
        java = "%s %s" % (r.get("java", "").replace("<data>/java/", ""), r.get("java_arch", ""))
        cells = [r["case"], r["title"], r["world"], java, r.get("graphics", ""), r.get("problem", "")]
        lines.append("| " + " | ".join(c.replace("|", "/").replace("\n", " ") for c in cells) + " |")
    text = "\n".join(lines) + "\n"
    say(text)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as f:
            f.write("### Games, %s\n\n%s\n" % ("macOS" if MAC else "Linux", text))


# ---------------------------------------------------------------- the pages

# Without "performance": Portal leaves that page out everywhere until its backend is there (launcher/ui/shell/SettingsRuntime.h)
SETTINGS = ["general", "appearance", "minecraft", "controller", "mods", "folders", "network", "portal", "sync",
            "storage", "privacy", "shortcuts", "about"]
TABS = ["overview", "content", "worlds", "servers", "screenshots", "logs", "settings"]
PAGES = ["home", "library", "discover", "wardrobe", "friends"] + ["settings/" + s for s in SETTINGS] + ["instance/" + t for t in TABS]

WALK = """
    // Added by tools/platform/portal_check.py: goes through the pages, says what does not fit and takes a picture.
    property var checkSteps: %s
    property int checkAt: -1
    // One page at a time: the next comes once this one's picture is drawn, or the picture would show the next.
    Timer { id: checkClock; interval: %d; running: true; onTriggered: window.checkStep() }
    // `button`: the button the item is in. A text that runs over its button's edge is cut there, and knows nothing of it.
    function checkTexts(item, out, button) {
        if (!item || item.visible === false || item.opacity === 0 || out.length > 80)
            return
        if (item.text !== undefined && item.contentWidth !== undefined && item.font !== undefined && String(item.text).length > 0) {
            const over = item.contentWidth - item.width
            if (item.truncated === true)
                out.push({ kind: "cut", text: String(item.text).slice(0, 120) })
            else if (item.width > 0 && over > 1.5 && item.wrapMode === Text.NoWrap && item.elide === Text.ElideNone && item.clip !== true)
                out.push({ kind: "over", by: Math.round(over), text: String(item.text).slice(0, 120) })
        }
        if (item.contentWidth !== undefined && button && String(item.text).length > 0) {
            const from = item.mapToItem(button, 0, 0).x
            const room = item.horizontalAlignment === Text.AlignHCenter ? (item.width - item.contentWidth) / 2 : 0
            const over = Math.max(-(from + room), from + room + item.contentWidth - button.width)
            if (over > 0.5)
                out.push({ kind: "edge", by: Math.round(over), text: String(item.text).slice(0, 120) })
        }
        if (item.down !== undefined && item.hovered !== undefined)
            button = item
        const kids = item.children
        for (let i = 0; kids && i < kids.length; i++)
            checkTexts(kids[i], out, button)
    }
    function checkStep() {
        if (checkAt >= 0) {
            const step = checkSteps[checkAt]
            const found = []
            checkTexts(main, found, null)
            // Where the window really is, by what the page itself says
            const it = main.currentPage()
            const part = main.page === "settings" && it && it.probe ? "/" + (it.probe().current || "") : main.page === "instance" && it ? "/" + it.tab : ""
            console.warn("PORTAL_CHECK texts " + JSON.stringify({ page: step.name, at: main.page + part, found: found }))
            const asked = main.grabToImage(result => {
                console.warn("PORTAL_CHECK shot " + step.name + " " + result.saveToFile(step.file))
                checkNext()
            })
            if (asked)
                return
            console.warn("PORTAL_CHECK shot " + step.name + " false")
        }
        checkNext()
    }
    function checkNext() {
        checkAt++
        if (checkAt >= checkSteps.length) {
            console.warn("PORTAL_CHECK finished")
            return
        }
        main.go(checkSteps[checkAt].page, checkSteps[checkAt].args)
        checkClock.restart()
    }
"""


STOP = """
    // Added by tools/platform/portal_check.py: does what the Stop button does for the instance a file names, once.
    Timer {
        property string done: ""
        interval: 1000; running: true; repeat: true
        onTriggered: {
            const ask = new XMLHttpRequest()
            ask.onreadystatechange = () => {
                if (ask.readyState !== XMLHttpRequest.DONE)
                    return
                const id = ask.responseText.trim()
                const item = id.length > 0 && id !== done ? Library.byId(id) : null
                if (id.length === 0)
                    done = ""
                if (!item || !item.running)
                    return
                done = id
                console.warn("PORTAL_CHECK stops " + id)
                Library.press ? Library.press(item) : Library.stop(item)  // 2.2.0 has only stop
                Library.answerLaunch("stop:" + id, "stop")  // it asks first
            }
            ask.open("GET", %s)
            ask.send()
        }
    }
"""


def write_qmldir(portal_dir):
    """The index `import Portal` needs from disk, by the rule launcher/CMakeLists.txt follows."""
    lines = ["module Portal"]
    for folder, _, files in sorted(os.walk(portal_dir)):
        for f in sorted(files):
            if f.endswith(".qml"):
                path = os.path.join(folder, f)
                with open(path, encoding="utf-8") as q:
                    head = "".join(q.readline() for _ in range(3))
                lines.append("%s%s 1.0 %s" % ("singleton " if "pragma Singleton" in head else "", f[:-4],
                                              os.path.relpath(path, portal_dir).replace(os.sep, "/")))
    write(os.path.join(portal_dir, "qmldir"), "\n".join(lines) + "\n")


def walking_copy(qml, to, steps, interval):
    shutil.copytree(qml, to)
    add_to_window(to, WALK % (json.dumps(steps, ensure_ascii=False), interval))


def add_to_window(to, what):
    window = os.path.join(to, "Portal", "shell", "AppWindow.qml")
    text = read(window).rstrip()
    if not text.endswith("}") or "id: main" not in text:
        raise SystemExit("AppWindow.qml is not as expected: the page walk needs its closing brace and `id: main`")
    write(window, text[:-1] + what + "}\n")
    write_qmldir(os.path.join(to, "Portal"))


def walk_language(args, language):
    name = language or "system"
    work = os.path.join(args.work, "pages-" + name)
    data = os.path.join(work, "data")
    make_data(data, language, theme=args.theme)
    for ident, title, game in (("one", "Aurora Valley", "1.21.1"), ("two", "Copper & Clouds", "1.20.1"), ("three", "Old days", "1.7.10")):
        make_instance(data, ident, title, game)
    write(os.path.join(data, "instances", "one", "minecraft", "logs", "latest.log"), "[12:00:00] [main/INFO]: A line of the log\n")
    steps = []
    for page in args.pages.split(",") if args.pages else PAGES:
        top, _, part = page.partition("/")
        steps.append({"name": page, "page": top, "file": os.path.join(args.out, "pages", name, page.replace("/", "-") + ".png"),
                      "args": {"section": part} if top == "settings" else {"id": "one", "tab": part or "overview"} if top == "instance" else {}})
    os.makedirs(os.path.join(args.out, "pages", name), exist_ok=True)
    walking_copy(args.qml, os.path.join(work, "qml"), steps, args.interval)
    portal = Portal(args.portal, data, args.out, "pages-" + name, {"PORTAL_QML_DIR": os.path.join(work, "qml")})
    why = portal.open()
    end = time.time() + 40 + len(steps) * args.interval / 1000 * 3
    while not why and "PORTAL_CHECK finished" not in portal.said():
        if not portal.alive():
            why = "Portal went down on the way through its pages"
        elif time.time() > end:
            why = "the walk did not finish"
        time.sleep(1)
    if not why and args.screen:
        picture(os.path.join(args.out, "shots", "window-%s.png" % name))
    portal.close()
    said = portal.said()
    if WINDOWS:
        write(portal.log, said)
    texts, elsewhere = {}, []
    for m in re.finditer(r"PORTAL_CHECK texts (\{.*\})", said):
        try:
            one = json.loads(m.group(1))
            texts[one["page"]] = one["found"]
            if one["at"] != one["page"]:
                elsewhere.append("%s showed %s" % (one["page"], one["at"]))
        except ValueError:
            pass
    broken = sorted({line.strip()[:240] for line in said.splitlines() if BROKEN_QML.search(line) and "PORTAL_CHECK" not in line})
    shots = len(re.findall(r"PORTAL_CHECK shot \S+ true", said))
    if elsewhere and not why:
        why = "; ".join(elsewhere)
    return {"language": name, "problem": why, "pages": len(texts), "shots": shots, "asked": len(steps), "texts": texts, "broken": broken}


def pages(args):
    languages = args.languages.split(",") if args.languages else [""]
    with concurrent.futures.ThreadPoolExecutor(args.together) as pool:
        rows = list(pool.map(lambda one: walk_language(args, one), languages))
    write(os.path.join(args.out, "pages.json"), json.dumps(rows, indent=1, ensure_ascii=False))
    bad = False
    for r in rows:
        cut = sum(len(v) for v in r["texts"].values())
        say("%s: %d of %d pages, %d pictures, %d texts that do not fit%s" % (
            r["language"], r["pages"], r["asked"], r["shots"], cut, ", " + r["problem"] if r["problem"] else ""))
        for page, found in r["texts"].items():
            for one in found:
                say("   %-24s %-5s %s" % (page, one["kind"], one["text"]))
        for line in r["broken"]:
            say("::error::%s: %s" % (r["language"], line))
        if r["problem"] or r["broken"] or r["shots"] < r["asked"]:
            say("::error::%s: %s" % (r["language"], r["problem"] or "%d of %d pictures" % (r["shots"], r["asked"])))
            bad = True
    return 1 if bad else 0


# ---------------------------------------------------------------- the first start, and links

LOCALES = {"en": "en_US", "de": "de_DE", "es": "es_ES", "fr": "fr_FR", "ja": "ja_JP", "ko": "ko_KR", "pt_BR": "pt_BR", "ru": "ru_RU",
           "zh_CN": "zh_CN"}


def bundle_id(program):
    plist = os.path.join(os.path.dirname(os.path.dirname(program)), "Info.plist")
    return subprocess.run(["plutil", "-extract", "CFBundleIdentifier", "raw", plist], capture_output=True, text=True).stdout.strip()


def first(args):
    """The very first start on a computer set to each language: an empty data folder, nothing chosen."""
    bad = False
    for language in (args.languages or ",".join(LOCALES)).split(","):
        locale = LOCALES.get(language, language)
        data = os.path.join(args.work, "first-" + language)
        # Only the update check is off: its window would cover the first screen
        write(os.path.join(data, "portallauncher_update.cfg"), "[General]\nauto_check=false\nupdate_interval=86400\n")
        write(os.path.join(data, ".portal-fixture"), "")
        env = {"LANG": locale + ".UTF-8", "LC_ALL": locale + ".UTF-8", "LANGUAGE": ""}
        if MAC:
            app = bundle_id(args.portal)
            subprocess.run(["defaults", "write", app, "AppleLanguages", "-array", locale.replace("_", "-")])
            subprocess.run(["defaults", "write", app, "AppleLocale", locale])
        portal = Portal(args.portal, data, args.out, "first-" + language, env)
        why = portal.open()
        time.sleep(7)
        said = picture(os.path.join(args.out, "first", language + ".png"))
        portal.close()
        # Portal says which language it took from the computer since the version after 2.2.0
        chosen = re.search(r'Language from this PC: "?(\w+)', portal.said())
        chosen = chosen.group(1) if chosen else ""
        fonts = MAC or language not in ("zh_CN", "ja", "ko") or bool(subprocess.run(
            ["fc-list", ":lang=" + language.split("_")[0].replace("zh", "zh-cn"), "family"], capture_output=True, text=True).stdout.strip())
        expected = language if fonts and language != "en" else "en_US"
        say("first start, computer in %s: %s, picture %s, language %s%s" % (
            locale, why or "opened", said, chosen or "not said", "" if fonts else " (this system has no font for it)"))
        if chosen and chosen != expected:
            say("::error::first start in %s: Portal took %s, not %s" % (language, chosen, expected))
            bad = True
        if why or said != "drawn":
            say("::error::first start in %s: %s" % (language, why or "picture " + said))
            bad = True
        if MAC:
            subprocess.run(["defaults", "delete", bundle_id(args.portal), "AppleLanguages"], capture_output=True)
            subprocess.run(["defaults", "delete", bundle_id(args.portal), "AppleLocale"], capture_output=True)
    return 1 if bad else 0


def links(args):
    """What the system does with each kind of link once Portal has been opened, asked the way a browser asks."""
    data = os.path.join(args.work, "links")
    make_data(data)
    os.remove(os.path.join(data, ".portal-fixture"))
    portal = Portal(args.portal, data, args.out, "links")
    del portal.env["PORTAL_NO_DESKTOP_ENTRY"]
    # The menu entry starts Portal on a player's own folder, which this one stands in for
    portal.env["PORTALLAUNCHER_DATA_DIR"] = data
    why = portal.open()
    if why:
        say("::error::" + why)
        return 1
    time.sleep(8)
    bad = False
    for link in ("portal://friend/WrenHollow", "modrinth://mod/sodium", "curseforge://install?addonId=238222&fileId=1", "portallauncher://show"):
        scheme = link.split(":")[0]
        if not MAC:
            entry = subprocess.run(["xdg-mime", "query", "default", "x-scheme-handler/" + scheme], capture_output=True, text=True).stdout.strip()
            say("%s:// belongs to: %s" % (scheme, entry or "nobody"))
        before = len(read(portal.log))
        # With nobody for the link, xdg-open starts a browser and waits until that is closed
        asker = subprocess.Popen(["open", link] if MAC else ["xdg-open", link], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                                 text=True, env=portal.env, start_new_session=True)
        try:
            told = asker.communicate(timeout=20)[1]
        except subprocess.TimeoutExpired:
            told = "nothing for 20 seconds, so another program took the link"
        time.sleep(6)
        heard = read(portal.log)[before:]
        took = scheme + "://" in heard or "Received message" in heard or "handling" in heard.lower() or "Discover: " in heard
        # A friend link goes to the Friends page and logs nothing: links/portal.png shows it
        took = took or (scheme == "portal" and asker.returncode == 0)
        say("%s: the system said %s %s; Portal %s" % (link, asker.returncode, told.strip()[:200], "heard it" if took else "heard nothing"))
        say("   " + "\n   ".join(heard.strip().splitlines()[:12]))
        picture(os.path.join(args.out, "links", scheme + ".png"))
        if asker.returncode is None:
            os.killpg(asker.pid, signal.SIGKILL)
        if asker.returncode != 0 or not took:
            say("::error::%s:// links do not reach Portal" % scheme)
            bad = True
        if not portal.alive():
            say("::error::Portal went down on " + link)
            return 1
    portal.close()
    return 1 if bad else 0


def sha256(path):
    sum_ = hashlib.sha256()
    with open(path, "rb") as f:
        for part in iter(lambda: f.read(1 << 20), b""):
            sum_.update(part)
    return sum_.hexdigest()


def open_file_of(data):
    """The Portal that is open on this data folder: (process, its environment)."""
    for pid in [int(p) for p in os.listdir("/proc") if p.isdigit()]:
        try:
            with open("/proc/%d/cmdline" % pid, "rb") as f:
                words = os.fsdecode(f.read()).split("\0")
            if data not in words or os.path.basename(words[0]) != "portallauncher":
                continue
            with open("/proc/%d/environ" % pid, "rb") as f:
                env = dict(x.split("=", 1) for x in os.fsdecode(f.read()).split("\0") if "=" in x)
        except OSError:
            continue
        if env.get("APPDIR"):
            return pid, env
    return None, {}


def update(args):
    """An AppImage gives way to a published version (--to), by its own updater, and that one opens on the same folder.

    Portal's part of it is done as Portal does it: the updater starts out of the open file, with what Portal has open,
    and Portal closes. The file is in use until then, and is let go of as soon as nothing has it open any more."""
    said = json.loads(fetch("https://api.github.com/repos/Portal-Launcher/PortalLauncher/releases/tags/" + args.to))
    want = next(a["digest"].split(":")[1] for a in said["assets"] if a["name"].endswith("x86_64.AppImage"))
    data = os.path.join(args.work, "update", args.data_name)
    make_data(data)
    image = os.path.join(args.work, "update", "Meine Spiele", "Portal Launcher.AppImage")
    os.makedirs(os.path.dirname(image))
    shutil.copy(args.portal, image)
    os.chmod(image, 0o755)
    portal = Portal(image, data, args.out, "update")
    why = portal.open()
    if why:
        say("::error::" + why)
        return 1
    pid, env = open_file_of(data)
    if not pid:
        say("::error::Portal runs, and not out of its file")
        return 1
    program = os.readlink("/proc/%d/exe" % pid)
    say("Portal is open: %s" % program)
    keep = []
    for number in os.listdir("/proc/%d/fd" % pid):
        at = "/proc/%d/fd/%s" % (pid, number)
        flags = re.search(r"flags:\s*(\d+)", read("/proc/%d/fdinfo/%s" % (pid, number)))
        try:
            if int(number) > 2 and os.readlink(at).startswith("pipe:") and flags and not int(flags.group(1), 8) & 0o2000000:
                keep.append(os.open(at, (int(flags.group(1), 8) & 3) | os.O_NONBLOCK))
        except OSError:
            pass
    log = os.path.join(args.out, "updater.log")
    updater = subprocess.Popen([os.path.join(os.path.dirname(program), "portallauncher_updater"), "--dir", data, "--install-version",
                                args.to, "--allow-downgrade"], env=env, cwd=data, pass_fds=keep, stdout=open(log, "w"),
                               stderr=subprocess.STDOUT, start_new_session=True)
    for fd in keep:
        os.close(fd)
    portal.close()
    bad = []
    looked = False
    end = time.time() + 300
    while updater.poll() is None and time.time() < end:
        time.sleep(1)
        if not looked and time.time() > end - 296:
            looked = True
            picture(os.path.join(args.out, "update", "updating.png"))
    if updater.poll() is None:
        picture(os.path.join(args.out, "update", "still-updating.png"))
        os.killpg(updater.pid, signal.SIGKILL)
        bad.append("the updater did not come to an end")
    elif updater.returncode != 0:
        bad.append("the updater ended with code %s" % updater.returncode)
    if sha256(image) != want:
        bad.append("the file is not the published " + args.to)
    if not os.access(image, os.X_OK):
        bad.append("the file cannot be started any more")
    left = sorted(set(os.listdir(os.path.dirname(image))) - {os.path.basename(image)})
    if left:
        bad.append("left behind beside it: " + ", ".join(left))
    end = time.time() + 60
    again = None
    while again is None and time.time() < end:
        time.sleep(1)
        again, env = open_file_of(data)
    if again is None:
        bad.append("Portal did not open again")
    else:
        time.sleep(12)
        picture(os.path.join(args.out, "update", "after.png"))
        if env.get("APPIMAGE") != image:
            bad.append("another file was opened: %s" % env.get("APPIMAGE"))
        try:
            os.kill(again, signal.SIGTERM)
        except OSError:
            bad.append("Portal opened again and went down")
    for line in bad:
        say("::error::Updating: " + line)
    if bad:
        say("\n".join(read(log).splitlines()[-40:]))
    else:
        say("The file is Portal %s now, exactly as published, and it opened again on the same folder" % args.to)
    return 1 if bad else 0


def main():
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("what", choices=["play", "pages", "first", "links", "update"])
    ap.add_argument("--portal", required=True, help="the program inside the package: AppRun, or .app/Contents/MacOS/portallauncher")
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", default="", help="where data folders go (a new temporary folder)")
    ap.add_argument("--data-name", default="Portal dätä 測試", help="the data folder's name: a space, accents and another script")
    ap.add_argument("--cases", default=CASES, help="versions, each with +loader or not")
    ap.add_argument("--titles-only", action="store_true")
    ap.add_argument("--port", type=int, default=25600, help="first port for the servers, when two checks run side by side")
    ap.add_argument("--fetch-limit", type=int, default=600, help="seconds for Java, the game and the loader to arrive")
    ap.add_argument("--qml", help="launcher/qml of the version the package was made from; with it, `play` ends games with Portal's Stop")
    ap.add_argument("--languages", default="", help="empty follows the system, as a first start does")
    ap.add_argument("--pages", default="")
    ap.add_argument("--to", default="2.2.0", help="the published version `update` changes to; --portal is the AppImage itself there")
    ap.add_argument("--interval", type=int, default=2500, help="milliseconds on each page")
    ap.add_argument("--together", type=int, default=1, help="languages walked at the same time")
    ap.add_argument("--theme", default="dark")
    ap.add_argument("--screen", action="store_true", help="also a picture of the screen, with the window's own frame")
    args = ap.parse_args()
    args.portal, args.out = os.path.abspath(args.portal), os.path.abspath(args.out)
    args.work = os.path.abspath(args.work) if args.work else tempfile.mkdtemp(prefix="portal-check-")
    os.makedirs(args.out, exist_ok=True)
    if args.what == "pages":
        if not args.qml:
            ap.error("pages needs --qml")
    if args.qml:
        args.qml = os.path.abspath(args.qml)
    return {"play": play, "pages": pages, "first": first, "links": links, "update": update}[args.what](args)


if __name__ == "__main__":
    sys.exit(main())
