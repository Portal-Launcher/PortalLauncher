#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Write the name table the Portal stats agent reads: src/main/resources/portal-stats/names.txt.

The agent needs about thirty names out of Minecraft: a few classes, their methods and fields. Their runtime names
depend on the Minecraft version and on how the game runs:

  obf  vanilla before 26.1 (and anything that leaves the names alone): Mojang's obfuscated names
  int  Fabric and Quilt before 26.1: Fabric's intermediary names
  moj  Mojang's own names: every loader from 26.1 on, NeoForge and newer Forge before it
  srg  Forge's SRG names (1.14.4 to 1.20.x), classes as Forge names them, members m_/func_

This script reads each release's official mappings (client_mappings in Mojang's version manifest), Fabric's
intermediary for it and Forge's MCPConfig for it, and keeps only the wanted names. Versions without official
mappings (26.1 and later ship unobfuscated) are checked against the client jar itself instead.

Nothing here runs in the launcher's build: the table is committed and the jar is built from it. Run it again when a
Minecraft release comes out (the stats-agent workflow does, on request) and commit the result.

Only the Python standard library. Downloads are cached in --cache.
"""

import argparse
import hashlib
import io
import json
import os
import re
import struct
import sys
import urllib.error
import urllib.request
import zipfile

MANIFEST = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"
INTERMEDIARY = "https://maven.fabricmc.net/net/fabricmc/intermediary/{v}/intermediary-{v}-v2.jar"
MCP_META = "https://maven.minecraftforge.net/de/oceanlabs/mcp/mcp_config/maven-metadata.xml"
# The MCPConfig build Forge itself is made with, where it is not the newest (Forge 1.16.x build.gradle: MCP_VERSION).
# 1.16.5's newest build is a later one with the 1.17-style names Forge 1.16.5 never runs with.
MCP_PINNED = {"1.16.5": "1.16.5-20210115.111550"}
# Intermediary names a method only where it is first declared: where the owner does not have it, these are looked in.
ANCESTORS = {
    "net/minecraft/client/multiplayer/ClientPacketListener": [
        "net/minecraft/network/protocol/game/ClientGamePacketListener", "net/minecraft/network/PacketListener"],
}
MCP_ZIP = "https://maven.minecraftforge.net/de/oceanlabs/mcp/mcp_config/{v}/mcp_config-{v}.zip"
FIRST = "1.14.4"

# The classes the agent names. Classes that only appear in a wanted descriptor are added on their own.
CLASSES = [
    "net/minecraft/client/Minecraft",
    "net/minecraft/client/player/LocalPlayer",
    "net/minecraft/client/User",
    "net/minecraft/client/gui/screens/Screen",
    "net/minecraft/client/gui/screens/achievement/StatsScreen",
    "net/minecraft/client/multiplayer/ClientPacketListener",
    "net/minecraft/client/multiplayer/ClientCommonPacketListenerImpl",
    "net/minecraft/client/multiplayer/ClientAdvancements",
    "net/minecraft/client/multiplayer/ServerData",
    "net/minecraft/network/Connection",
    "net/minecraft/network/protocol/Packet",
    "net/minecraft/network/protocol/game/ServerboundClientCommandPacket",
    "net/minecraft/network/protocol/game/ServerboundClientCommandPacket$Action",
    "net/minecraft/stats/StatsCounter",
    "net/minecraft/world/scores/criteria/ObjectiveCriteria",
    "net/minecraft/advancements/Advancement",
    "net/minecraft/advancements/AdvancementHolder",
    "net/minecraft/advancements/AdvancementProgress",
    "net/minecraft/advancements/CriterionProgress",
]

M = "net/minecraft/"
# key, kind (m method, f field, s static method, g static field, i constructor), owner, name, descriptors allowed
# (None: any, as long as the name is not overloaded). Alternatives have their own keys; the agent picks what is there.
MEMBERS = [
    ("mc.instance", "s", M + "client/Minecraft", "getInstance", ["()L" + M + "client/Minecraft;"]),
    ("mc.player", "f", M + "client/Minecraft", "player", None),
    ("mc.screen", "f", M + "client/Minecraft", "screen", None),
    ("mc.screenMethod", "m", M + "client/Minecraft", "screen", ["()L" + M + "client/gui/screens/Screen;"]),
    ("mc.getScreen", "m", M + "client/Minecraft", "getScreen", ["()L" + M + "client/gui/screens/Screen;"]),
    ("mc.connection", "m", M + "client/Minecraft", "getConnection", ["()L" + M + "client/multiplayer/ClientPacketListener;"]),
    ("mc.isLocalServer", "m", M + "client/Minecraft", "isLocalServer", ["()Z"]),
    ("mc.hasSingleplayerServer", "m", M + "client/Minecraft", "hasSingleplayerServer", ["()Z"]),
    ("mc.currentServer", "m", M + "client/Minecraft", "getCurrentServer", ["()L" + M + "client/multiplayer/ServerData;"]),
    ("mc.isConnectedToRealms", "m", M + "client/Minecraft", "isConnectedToRealms", ["()Z"]),
    ("mc.user", "m", M + "client/Minecraft", "getUser", ["()L" + M + "client/User;"]),
    ("mc.gameDirectory", "f", M + "client/Minecraft", "gameDirectory", ["Ljava/io/File;", "Ljava/nio/file/Path;"]),
    ("user.uuid", "m", M + "client/User", "getUuid", ["()Ljava/lang/String;"]),
    ("user.profileId", "m", M + "client/User", "getProfileId", ["()Ljava/util/UUID;"]),
    ("server.ip", "f", M + "client/multiplayer/ServerData", "ip", ["Ljava/lang/String;"]),
    ("server.isRealm", "m", M + "client/multiplayer/ServerData", "isRealm", ["()Z"]),
    ("server.isLan", "m", M + "client/multiplayer/ServerData", "isLan", ["()Z"]),
    ("player.stats", "m", M + "client/player/LocalPlayer", "getStats", ["()L" + M + "stats/StatsCounter;"]),
    ("counter.stats", "f", M + "stats/StatsCounter", "stats", ["Lit/unimi/dsi/fastutil/objects/Object2IntMap;"]),
    ("criteria.name", "m", M + "world/scores/criteria/ObjectiveCriteria", "getName", ["()Ljava/lang/String;"]),
    ("listener.advancements", "m", M + "client/multiplayer/ClientPacketListener", "getAdvancements",
     ["()L" + M + "client/multiplayer/ClientAdvancements;"]),
    ("listener.send", "m", M + "client/multiplayer/ClientPacketListener", "send", ["(L" + M + "network/protocol/Packet;)V"]),
    ("common.send", "m", M + "client/multiplayer/ClientCommonPacketListenerImpl", "send", ["(L" + M + "network/protocol/Packet;)V"]),
    ("listener.connection", "m", M + "client/multiplayer/ClientPacketListener", "getConnection", ["()L" + M + "network/Connection;"]),
    ("common.connection", "m", M + "client/multiplayer/ClientCommonPacketListenerImpl", "getConnection",
     ["()L" + M + "network/Connection;"]),
    ("connection.remote", "m", M + "network/Connection", "getRemoteAddress", ["()Ljava/net/SocketAddress;"]),
    ("advancements.progress", "f", M + "client/multiplayer/ClientAdvancements", "progress", ["Ljava/util/Map;"]),
    ("advancement.id", "m", M + "advancements/Advancement", "getId", None),
    ("holder.id", "m", M + "advancements/AdvancementHolder", "id", None),
    ("progress.isDone", "m", M + "advancements/AdvancementProgress", "isDone", ["()Z"]),
    ("progress.criteria", "f", M + "advancements/AdvancementProgress", "criteria", ["Ljava/util/Map;"]),
    ("criterion.obtained", "m", M + "advancements/CriterionProgress", "getObtained", ["()Ljava/util/Date;", "()Ljava/time/Instant;"]),
    ("command.new", "i", M + "network/protocol/game/ServerboundClientCommandPacket", "<init>",
     ["(L" + M + "network/protocol/game/ServerboundClientCommandPacket$Action;)V"]),
    ("action.requestStats", "g", M + "network/protocol/game/ServerboundClientCommandPacket$Action", "REQUEST_STATS", None),
]

PRIMITIVES = {"void": "V", "boolean": "Z", "byte": "B", "char": "C", "short": "S", "int": "I", "long": "J", "float": "F",
              "double": "D"}


def fetch(url, cache, name=None):
    path = os.path.join(cache, name or hashlib.sha256(url.encode()).hexdigest()[:24] + "-" + url.rsplit("/", 1)[-1])
    if os.path.exists(path):
        with open(path, "rb") as f:
            return f.read()
    req = urllib.request.Request(url, headers={"User-Agent": "portal-stats-mappings"})
    try:
        with urllib.request.urlopen(req, timeout=120) as r:
            data = r.read()
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None
        raise
    with open(path + ".part", "wb") as f:
        f.write(data)
    os.replace(path + ".part", path)
    return data


def vkey(v):
    """Sort key for release ids: 1.14.4, 1.21.11, 26.1, 26.1.2."""
    return tuple(int(x) for x in re.findall(r"\d+", v))


def java_desc(t):
    dims = 0
    while t.endswith("[]"):
        dims += 1
        t = t[:-2]
    d = PRIMITIVES.get(t) or "L" + t.replace(".", "/") + ";"
    return "[" * dims + d


def parse_proguard(text):
    """Mojang's mappings: named -> obf, for classes, fields and methods (descriptors in named terms)."""
    classes = {}
    cur = None
    for line in text.splitlines():
        if not line or line.startswith("#"):
            continue
        if not line.startswith(" "):
            named, obf = line.rstrip(":").split(" -> ")
            cur = {"obf": obf.replace(".", "/"), "fields": {}, "methods": {}}
            classes[named.replace(".", "/")] = cur
            continue
        left, obf = line.strip().split(" -> ")
        if "(" in left:
            left = re.sub(r"^\d+:\d+:", "", left)
            ret, rest = left.split(" ", 1)
            name, args = rest.split("(", 1)
            args = args.rstrip(")")
            args = args.split(":")[0]
            desc = "(" + "".join(java_desc(a) for a in args.split(",") if a) + ")" + java_desc(ret)
            cur["methods"].setdefault(name, []).append((desc, obf))
        else:
            typ, name = left.split(" ")
            cur["fields"][name] = (java_desc(typ), obf)
    return classes


def remap_desc(desc, cmap):
    return re.sub(r"L([^;]+);", lambda m: "L" + cmap.get(m.group(1), m.group(1)) + ";", desc)


def parse_tiny(data):
    """Fabric intermediary v2: official -> intermediary."""
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        text = z.read("mappings/mappings.tiny").decode()
    lines = text.splitlines()
    head = lines[0].split("\t")
    src, dst = head.index("official") - 3, head.index("intermediary") - 3
    classes, cur = {}, None
    for line in lines[1:]:
        parts = line.split("\t")
        if parts[0] == "c":
            cur = {"name": parts[1 + dst], "fields": {}, "methods": {}}
            classes[parts[1 + src]] = cur
        elif len(parts) > 2 and parts[0] == "" and parts[1] in ("m", "f") and cur is not None:
            desc, names = parts[2], parts[3:]
            (cur["methods"] if parts[1] == "m" else cur["fields"])[(names[src], desc)] = names[dst]
    return classes


def parse_tsrg(text):
    """MCPConfig joined.tsrg, v1 or v2: obf -> srg. Fields keyed by name, methods by name and obf descriptor."""
    lines = text.splitlines()
    v2 = lines and lines[0].startswith("tsrg2")
    classes, cur = {}, None
    for line in lines[1 if v2 else 0:]:
        if not line.strip() or line.startswith("\t\t"):
            continue
        parts = line.strip().split(" ")
        if not line.startswith("\t"):
            cur = {"name": parts[1], "fields": {}, "methods": {}}
            classes[parts[0]] = cur
        elif cur is not None:
            if len(parts) >= 3 and parts[1].startswith("("):
                cur["methods"][(parts[0], parts[1])] = parts[2]
            elif len(parts) >= 4:
                cur["fields"][parts[0]] = parts[2]  # a field written with its descriptor
            else:
                cur["fields"][parts[0]] = parts[1]
    return classes


def read_jar_members(data):
    """For a version without mappings: the classes in the client jar with their fields and methods."""
    out = {}
    z = zipfile.ZipFile(io.BytesIO(data))
    for n in z.namelist():
        if n.endswith(".class") and (n.startswith("net/minecraft/") or n.startswith("com/mojang/")):
            out[n[:-6]] = None  # parsed when asked for
    cache = {}

    def members(cls):
        if cls not in cache:
            cache[cls] = parse_class(z.read(cls + ".class"))
        return cache[cls]
    return out, members


def parse_class(b):
    off = 10
    count = struct.unpack(">H", b[8:10])[0]
    utf = {}
    i = 1
    while i < count:
        tag = b[off]
        if tag == 1:
            ln = struct.unpack(">H", b[off + 1:off + 3])[0]
            utf[i] = b[off + 3:off + 3 + ln].decode("utf-8", "replace")
            off += 3 + ln
        elif tag in (3, 4, 9, 10, 11, 12, 17, 18):
            off += 5
        elif tag in (5, 6):
            off += 9
            i += 1
        elif tag in (7, 8, 16, 19, 20):
            off += 3
        elif tag == 15:
            off += 4
        else:
            raise ValueError("constant pool tag %d" % tag)
        i += 1
    off += 6
    ifaces = struct.unpack(">H", b[off:off + 2])[0]
    off += 2 + 2 * ifaces
    result = {"fields": {}, "methods": {}}
    for kind in ("fields", "methods"):
        n = struct.unpack(">H", b[off:off + 2])[0]
        off += 2
        for _ in range(n):
            _, ni, di, ac = struct.unpack(">HHHH", b[off:off + 8])
            off += 8
            for _ in range(ac):
                ln = struct.unpack(">I", b[off + 2:off + 6])[0]
                off += 6 + ln
            result[kind].setdefault(utf[ni], []).append(utf[di])
    return result


def pick(cands, allowed):
    """cands: [(desc, obf)]. allowed: list of descriptors or None (then the name must not be overloaded)."""
    if allowed is None:
        return cands[0] if len(cands) == 1 else None
    for want in allowed:
        for c in cands:
            if c[0] == want:
                return c
    return None


def build_version(v, meta, cache, mcp_versions):
    info = json.loads(fetch(meta["url"], cache, "version-" + v + ".json"))
    rows = {}
    classes_out = {}
    notes = []
    cm = info.get("downloads", {}).get("client_mappings")
    if cm:
        pg = parse_proguard(fetch(cm["url"], cache, "client-" + v + ".txt").decode())
        obf_of = {k: c["obf"] for k, c in pg.items()}
        jar_members = None
    else:
        # unobfuscated: the jar is the truth, and every name is Mojang's
        jar = fetch(info["downloads"]["client"]["url"], cache, "client-" + v + ".jar")
        present, jar_members = read_jar_members(jar)
        pg = None
        obf_of = {k: k for k in present}

    tiny = None
    if cm:
        data = fetch(INTERMEDIARY.format(v=v), cache, "intermediary-" + v + ".jar")
        tiny = parse_tiny(data) if data else None
        if tiny is None:
            notes.append("no intermediary")
    srg = None
    mcpv = mcp_versions.get(v)
    if cm and mcpv:
        data = fetch(MCP_ZIP.format(v=mcpv), cache, "mcp_config-" + mcpv + ".zip")
        if data:
            with zipfile.ZipFile(io.BytesIO(data)) as z:
                srg = parse_tsrg(z.read("config/joined.tsrg").decode())
    if cm and srg is None:
        notes.append("no srg")

    def class_names(named):
        obf = obf_of.get(named)
        if obf is None:
            return None
        i = tiny[obf]["name"] if tiny and obf in tiny else "-"
        s = srg[obf]["name"] if srg and obf in srg else "-"
        # From 1.17 Forge runs with Mojang's class names and SRG names for members only; MCPConfig's own class
        # names (net/minecraft/src/C_123_) are never seen at run time.
        if s.startswith("net/minecraft/src/"):
            s = "-"
        return (obf, i, s)

    members_out = []
    for key, kind, owner, name, allowed in MEMBERS:
        if owner not in obf_of:
            continue
        if pg is not None:
            c = pg[owner]
            if kind in ("f", "g"):
                f = c["fields"].get(name)
                if f is None or (allowed and f[0] not in allowed):
                    continue
                desc, obf = f
            else:
                got = pick(c["methods"].get(name, []), allowed)
                if got is None:
                    continue
                desc, obf = got
        else:
            m = jar_members(owner)
            lst = (m["fields"] if kind in ("f", "g") else m["methods"]).get(name, [])
            got = pick([(d, name) for d in lst], allowed)
            if got is None:
                continue
            desc, obf = got
        # every game class in the descriptor has to be known too
        refs = re.findall(r"L([^;]+);", desc)
        game_refs = [r for r in refs if r in obf_of]
        if any(r.startswith(("net/minecraft/", "com/mojang/")) and r not in obf_of for r in refs):
            continue
        obf_desc = remap_desc(desc, obf_of)
        obf_owner = obf_of[owner]
        if kind == "i":
            names = ("<init>", "<init>", "<init>")
        else:
            i = s = "-"
            for o in [obf_owner] + [obf_of[a] for a in ANCESTORS.get(owner, []) if a in obf_of]:
                if i == "-" and tiny and o in tiny:
                    tc = tiny[o]
                    table = tc["fields"] if kind in ("f", "g") else tc["methods"]
                    i = table.get((obf, obf_desc), "-")
                if s == "-" and srg and o in srg:
                    sc = srg[o]
                    s = sc["fields"].get(obf, "-") if kind in ("f", "g") else sc["methods"].get((obf, obf_desc), "-")
            names = (obf, i, s)
        for r in [owner] + game_refs:
            if r not in classes_out:
                cn = class_names(r)
                if cn:
                    classes_out[r] = cn
        members_out.append((key, kind, owner, name, desc) + names)
    for named in CLASSES:
        if named not in classes_out:
            cn = class_names(named)
            if cn:
                classes_out[named] = cn
    return classes_out, members_out, notes


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", default=".mappings-cache")
    ap.add_argument("--out", required=True)
    ap.add_argument("--only", nargs="*", help="these versions only (for a quick look)")
    args = ap.parse_args()
    os.makedirs(args.cache, exist_ok=True)

    manifest = json.loads(fetch(MANIFEST, args.cache, "manifest-%d.json" % (os.getpid())))
    releases = [m for m in manifest["versions"] if m["type"] == "release" and vkey(m["id"]) >= vkey(FIRST)]
    releases.sort(key=lambda m: vkey(m["id"]))
    if args.only:
        releases = [m for m in releases if m["id"] in args.only]

    meta = fetch(MCP_META, args.cache, "mcp-meta-%d.xml" % os.getpid()).decode()
    mcp_versions = {}
    for mv in re.findall(r"<version>([^<]+)</version>", meta):
        base = mv.split("-")[0]
        if vkey(base) >= vkey(FIRST):
            # the newest of a version's builds; a plain version wins over a dated one when both exist
            prev = mcp_versions.get(base)
            if prev is None or (prev != base and mv > prev):
                mcp_versions[base] = mv
    mcp_versions.update({k: v for k, v in MCP_PINNED.items() if k in mcp_versions})

    head = ["# Portal stats agent: runtime names, written by tools/mappings.py from Mojang's official mappings,",
            "# Fabric's intermediary and Forge's MCPConfig. Do not edit by hand.",
            "# k <id> <kind> <key> <mojang owner> <mojang name> <mojang descriptor>   what a member is, once",
            "#   kind: m method, s static method, f field, g static field, i constructor",
            "# v <version>                                  the names below are this version's, until the next v",
            "# c <mojang class> <obf> <intermediary> <srg>  a class there",
            "# <id> <obf> <intermediary> <srg>              a member there",
            "#   - not there in that naming, = the same as the last version that had it"]
    defs, body, report = {}, [], []
    last = {}

    def same(slot, values):
        out = []
        for n, val in enumerate(values):
            prev = last.get((slot, n))
            out.append("=" if prev == val and val != "-" else val)
            last[(slot, n)] = val
        return out

    for m in releases:
        v = m["id"]
        classes, members, notes = build_version(v, m, args.cache, mcp_versions)
        keys = {x[0] for x in members}
        body.append("v " + v)
        for named in sorted(classes):
            body.append("c %s %s" % (named, " ".join(same(named, classes[named]))))
        for key, kind, owner, name, desc, *names in members:
            ident = defs.get((key, kind, owner, name, desc))
            if ident is None:
                ident = defs[(key, kind, owner, name, desc)] = len(defs)
                head.append("k %d %s %s %s %s %s" % (ident, kind, key, owner, name, desc))
            body.append("%d %s" % (ident, " ".join(same(ident, names))))
        missing = [k for k, *_ in MEMBERS if k not in keys]
        if args.only:
            # a quick look: what the owner has that comes close to a name that is not there
            for k, kind, owner, name, allowed in MEMBERS:
                if k in keys:
                    continue
                info = json.loads(fetch(m["url"], args.cache, "version-" + v + ".json"))
                if "client_mappings" not in info.get("downloads", {}):
                    _, members_of = read_jar_members(fetch(info["downloads"]["client"]["url"], args.cache, "client-" + v + ".jar"))
                    try:
                        got = members_of(owner)
                    except KeyError:
                        continue
                    near = [n + d for part in ("fields", "methods") for n, ds in got[part].items() for d in ds
                            if name.lower().replace("get", "") in n.lower()]
                    print("   near %s: %s" % (k, ", ".join(near[:12])))
        report.append("%-8s %2d classes %2d names; not there: %s%s" % (
            v, len(classes), len(members), ", ".join(missing) or "-", ("; " + ", ".join(notes)) if notes else ""))
        print(report[-1], flush=True)
    with open(args.out, "w", newline="\n") as f:
        f.write("\n".join(head + body) + "\n")
    print("wrote %s: %d versions, %d bytes" % (args.out, len(releases), os.path.getsize(args.out)))


if __name__ == "__main__":
    sys.exit(main())
