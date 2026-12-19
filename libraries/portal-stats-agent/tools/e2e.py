#!/usr/bin/env python3
"""The stats agent in a real game on a real server.

Downloads a Minecraft client and server (and Fabric, when asked), starts the server in offline mode on this machine,
starts the client with the agent under Xvfb with --quickPlayMultiplayer (or --server before 1.20) at this machine's
own network address (the agent keeps nothing for 127.0.0.1), and waits, with the agent's real schedule, for the
server's file. On the way it hands the player an advancement and a recipe from the server console, and at the end it
kicks the player and closes the game. Then it checks the file, the agent's state and log, and that the game's output
has nothing from the agent in it. With a JDK it also says the agent thread's CPU time and what its objects hold.

    e2e.py --version 1.21.4 --java /path/to/java --agent portal-stats-agent.jar --work DIR [--loader fabric]

Python's standard library only. Prints what it checked; exits 1 on the first thing that is wrong.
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
import time
import urllib.request
import uuid
import zipfile

MANIFEST = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"
FABRIC = "https://meta.fabricmc.net/v2/versions/loader/{v}"
FORGE_PROMOS = "https://files.minecraftforge.net/net/minecraftforge/forge/promotions_slim.json"
FORGE_INSTALLER = "https://maven.minecraftforge.net/net/minecraftforge/forge/{v}/forge-{v}-installer.jar"
NEOFORGE_VERSIONS = "https://maven.neoforged.net/api/maven/versions/releases/net/neoforged/neoforge"
NEOFORGE_INSTALLER = "https://maven.neoforged.net/releases/net/neoforged/neoforge/{v}/neoforge-{v}-installer.jar"
MODRINTH = "https://api.modrinth.com/v2/project/{slug}/version?loaders=%5B%22{loader}%22%5D&game_versions=%5B%22{version}%22%5D"
NAME = "PortalTest"


def say(*a):
    print(*a, flush=True)


def fail(why):
    say("E2E FAILED: " + why)
    sys.exit(1)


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
            if attempt == 3:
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
    lib_dir = os.path.join(work, "libraries")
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
    if args.loader == "fabric":
        loaders = json.loads(fetch(FABRIC.format(v=args.version)))
        loader = next(x for x in loaders if x["loader"]["stable"])["loader"]["version"]
        profile = json.loads(fetch(FABRIC.format(v=args.version) + "/" + loader + "/profile/json"))
        say("Fabric loader", loader)
        main = profile["mainClass"]
        fabric_cp = []
        for lib in profile["libraries"]:
            p = os.path.join(lib_dir, maven_path(lib["name"]))
            jobs.append((lib["url"].rstrip("/") + "/" + maven_path(lib["name"]), p, lib.get("sha1")))
            fabric_cp.append(p)
        # Fabric's own ASM wins over any the game lists
        names = {":".join(lib["name"].split(":")[:2]) for lib in profile["libraries"]}
        cp = fabric_cp + [p for ga, p in named if ga not in names]
    index = info.get("assetIndex")
    if index:
        # every asset but the sounds, which are most of the download and which a game with no sound card never opens
        listed = json.loads(fetch(index["url"], os.path.join(work, "assets", "indexes", index["id"] + ".json"), index["sha1"]))
        for name, obj in listed["objects"].items():
            if name.endswith(".ogg"):
                continue
            h = obj["hash"]
            jobs.append(("https://resources.download.minecraft.net/%s/%s" % (h[:2], h),
                         os.path.join(work, "assets", "objects", h[:2], h), h))
    with concurrent.futures.ThreadPoolExecutor(16) as pool:
        list(pool.map(lambda j: fetch(j[0], j[1], j[2]), jobs))
    for jar in native_jars:
        with zipfile.ZipFile(jar) as z:
            for n in z.namelist():
                if n.endswith(".so") and "/" not in n.strip("/"):
                    z.extract(n, natives)
    extra = {"jvm": [], "game": [], "name": args.version}
    if args.loader in ("forge", "neoforge"):
        main, cp = modlauncher(args, info, named, client, extra)
    else:
        cp.append(client)
    return info, main, cp, natives, server, extra


def modlauncher(args, info, named, client, extra):
    """Forge or NeoForge as their own installer puts them in a launcher's folder, started as a launcher starts them:
    the installer's version json on top of the game's, its module path and arguments as written there."""
    root = os.path.join(args.work, "install")
    os.makedirs(root, exist_ok=True)
    with open(os.path.join(root, "launcher_profiles.json"), "w") as f:
        f.write('{"profiles": {}}')
    if args.loader == "forge":
        promos = json.loads(fetch(FORGE_PROMOS))["promos"]
        v = promos.get(args.version + "-recommended") or promos[args.version + "-latest"]
        full = args.version + "-" + v
        url = FORGE_INSTALLER.format(v=full)
    else:
        # NeoForge numbers its releases after the game's: 21.1.x is for 1.21.1
        major = ".".join(args.version.split(".")[1:]) if args.version.count(".") == 2 else args.version.split(".", 1)[1] + ".0"
        versions = json.loads(fetch(NEOFORGE_VERSIONS))["versions"]
        full = [x for x in versions if x.startswith(major + ".") and "beta" not in x and "alpha" not in x][-1]
        url = NEOFORGE_INSTALLER.format(v=full)
    say(args.loader, full)
    installer = os.path.join(args.work, "installer", os.path.basename(url))
    fetch(url, installer)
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


def vkey(v):
    return tuple(int(x) for x in re.findall(r"\d+", v)[:3])


def start_server(args, server_jar, java):
    sdir = os.path.dirname(server_jar)
    with open(os.path.join(sdir, "eula.txt"), "w") as f:
        f.write("eula=true\n")
    flat = "minecraft\\:flat" if vkey(args.version) >= (1, 19) else "flat"
    with open(os.path.join(sdir, "server.properties"), "w") as f:
        f.write("\n".join(["online-mode=false", "enforce-secure-profile=false", "level-type=" + flat,
                           "generate-structures=false", "spawn-monsters=false", "spawn-animals=false", "view-distance=3",
                           "simulation-distance=3", "server-port=25565", "motd=Portal stats agent e2e", "allow-flight=true",
                           "spawn-protection=0", ""]))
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
    r = re.search(r'"Render thread"[^\n]*cpu=([0-9.]+)ms', dump)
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
    say("E2E OK (fail=%s): the agent switched itself off and the game played on" % args.fail)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--version", required=True)
    ap.add_argument("--java", required=True)
    ap.add_argument("--agent", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--loader", default="vanilla")
    ap.add_argument("--wait", type=int, default=240, help="seconds to wait for the file once the player is in")
    ap.add_argument("--fail", choices=["game", "watch"], help="make the agent fail on purpose, on the game's thread or its own, "
                    "and check the game plays on as if it were not there")
    ap.add_argument("--mods", default="", help="Modrinth projects to put in the mods folder, separated by commas")
    ap.add_argument("--no-agent", action="store_true", help="the same game with no agent: how it plays without it")
    args = ap.parse_args()
    args.work = os.path.abspath(args.work)
    os.makedirs(args.work, exist_ok=True)
    java = args.java

    info, main_class, cp, natives, server_jar, extra = prepare(args)
    say("Minecraft", args.version, args.loader, "main", main_class, "classpath", len(cp), "jars")
    server = start_server(args, server_jar, java)
    if not server_said(args, r"Done \(", 300):
        fail("the server did not start")
    say("server up")

    game = os.path.join(args.work, "game")
    os.makedirs(game, exist_ok=True)
    if args.mods:
        put_mods(args, os.path.join(game, "mods"))
    with open(os.path.join(game, "options.txt"), "w") as f:
        f.write("\n".join(["onboardAccessibility:false", "skipMultiplayerWarning:true", "joinedFirstServer:true",
                           "tutorialStep:none", "renderDistance:2", "simulationDistance:5", "maxFps:30", "soundDevice:\"\"",
                           "narrator:0", "pauseOnLostFocus:false", "graphicsMode:0", "fancyGraphics:false", ""]))
    address = own_address()
    say("joining", address + ":25565")
    player = offline_uuid(NAME)
    newer = "quickPlay" in json.dumps(info.get("arguments", {}))
    join = ["--quickPlayMultiplayer", address + ":25565"] if newer else ["--server", address, "--port", "25565"]
    # Before 1.20 a token the services refuse (401) turns multiplayer off, and the game then passes over --server;
    # services it cannot reach at all leave it on, as for any player whose connection to Mojang is down.
    offline = [] if newer else ["-Dminecraft.api.%s.host=https://unreachable.invalid" % k for k in ("auth", "account", "session", "services")]
    agent = [] if args.no_agent else ["-javaagent:" + os.path.abspath(args.agent) + ("=fail=" + args.fail if args.fail else "")]
    cmd = [java, "-Xmx2G"] + agent + ["-Djava.library.path=" + natives] + offline + extra["jvm"] + [
           "-cp", os.pathsep.join(cp), main_class,
           "--username", NAME, "--uuid", player.replace("-", ""), "--accessToken", "0",
           "--userType", "msa" if vkey(args.version) >= (1, 20) else "legacy",
           "--version", extra["name"], "--versionType", "release", "--gameDir", game,
           "--assetsDir", os.path.join(args.work, "assets"), "--assetIndex", info.get("assetIndex", {}).get("id", "1"),
           "--width", "854", "--height", "480"] + extra["game"] + join
    client_log = open(os.path.join(args.work, "client.log"), "w")
    env = dict(os.environ, LIBGL_ALWAYS_SOFTWARE="1")
    started = time.time()
    client = subprocess.Popen(cmd, cwd=game, stdout=client_log, stderr=subprocess.STDOUT, env=env)
    try:
        if not server_said(args, NAME + " joined the game", 420):
            jstack = jdk_tool(java, "jstack")
            if jstack and client.poll() is None:
                dump = subprocess.run([jstack, str(client.pid)], capture_output=True, text=True).stdout
                for block in dump.split("\n\n"):
                    if "Render thread" in block or "Portal" in block or "portal_launcher" in block:
                        say(block)
            # what the game shows, for the artifact
            if shutil.which("import"):
                subprocess.run(["import", "-window", "root", os.path.join(args.work, "screen.png")], capture_output=True)
            fail("the player never joined (client.log has why)")
        joined = time.time()
        say("in the world after %.0f s" % (joined - started))
        time.sleep(5)
        command(server, "advancement grant %s only minecraft:story/root" % NAME)
        command(server, "advancement grant %s only minecraft:recipes/misc/charcoal" % NAME)

        stats_dir = os.path.join(game, ".portal", "stats")
        if args.no_agent:
            end = time.time() + 90
            while time.time() < end and client.poll() is None:
                time.sleep(1)
            if client.poll() is not None:
                fail("with no agent, the game stopped %.0f s after joining (exit %s)" % (time.time() - joined, client.returncode))
            say("E2E OK (no agent): the game played 90 s on the server")
            return
        if args.fail:
            failed(args, java, client, server, stats_dir, joined)
            return
        want = "server-" + hashlib.sha256(("server " + address + ":25565").encode()).hexdigest()[:24] + ".json"
        path = os.path.join(stats_dir, want)
        end = joined + args.wait
        text = None
        while time.time() < end and client.poll() is None:
            if os.path.isfile(path):
                text = open(path, encoding="utf-8").read()
                if "minecraft:story/root" in text:
                    break
            time.sleep(1)
        if text is None:
            fail("no %s after %d s in the world" % (want, args.wait))
        say("file written %.0f s after joining" % (os.path.getmtime(path) - joined))

        cpu = None
        jstack = jdk_tool(java, "jstack")
        jcmd = jdk_tool(java, "jcmd")
        if jstack:
            dump = subprocess.run([jstack, str(client.pid)], capture_output=True, text=True).stdout
            m = re.search(r'"Portal stats"[^\n]*cpu=([0-9.]+)ms', dump)
            r = re.search(r'"Render thread"[^\n]*cpu=([0-9.]+)ms', dump)
            if m:
                cpu = float(m.group(1))
                say("CPU: the agent's thread %.1f ms, the game's render thread %s ms, over %.0f s"
                    % (cpu, r.group(1) if r else "?", time.time() - started))
        if jcmd:
            hist = subprocess.run([jcmd, str(client.pid), "GC.class_histogram"], capture_output=True, text=True).stdout
            ours = [line for line in hist.splitlines() if "portal_launcher.stats" in line]
            total = sum(int(line.split()[2]) for line in ours if len(line.split()) >= 4 and line.split()[2].isdigit())
            say("heap: the agent's own objects %d bytes in %d classes" % (total, len(ours)))

        command(server, "kick %s" % NAME)
        time.sleep(4)
        client.send_signal(signal.SIGTERM)
        try:
            client.wait(60)
        except subprocess.TimeoutExpired:
            client.kill()
    finally:
        if client.poll() is None:
            client.kill()
        command(server, "stop")
        try:
            server.wait(60)
        except subprocess.TimeoutExpired:
            server.kill()

    # What the agent left
    record = json.loads(open(path, encoding="utf-8").read())
    say("file:", json.dumps(record)[:600])
    if record.get("v") != 1 or record.get("kind") != "server":
        fail("v and kind")
    if record.get("uuid") != player:
        fail("uuid %s, want %s" % (record.get("uuid"), player))
    if "host" in record:
        fail("a host for a server reached by a private address")
    custom = record.get("stats", {}).get("minecraft:custom", {})
    if not any(k in custom for k in ("minecraft:play_time", "minecraft:play_one_minute", "minecraft:time_since_death")):
        fail("no time played among %s" % sorted(custom)[:10])
    adv = record.get("advancements", {})
    if "minecraft:story/root" not in adv or adv["minecraft:story/root"] < started * 1000 - 60000:
        fail("the advancement handed out: %s" % adv)
    if any("recipes/" in a for a in adv):
        fail("a recipe among the advancements")
    state = [w for line in open(os.path.join(stats_dir, "agent-state.txt")) if not line.startswith("#") for w in line.split()]
    if len(state) != 2 or state[0] != want[len("server-"):-len(".json")]:
        fail("the agent's state: %s" % state)
    if os.path.isfile(os.path.join(stats_dir, "agent.log")):
        fail("the agent's log: " + open(os.path.join(stats_dir, "agent.log")).read())
    out = open(os.path.join(args.work, "client.log"), errors="replace").read()
    if "portal_launcher" in out or "Portal stats" in out:
        fail("the game's output has the agent in it:\n" + "\n".join(
            line for line in out.splitlines() if "portal_launcher" in line or "Portal stats" in line))
    say("statistics kept: %d in %d categories, advancements %d" % (
        sum(len(v) for v in record["stats"].values()), len(record["stats"]), len(adv)))
    say("E2E OK")


if __name__ == "__main__":
    main()
