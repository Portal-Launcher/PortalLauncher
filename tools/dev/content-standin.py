# SPDX-License-Identifier: GPL-3.0-only
# A local stand-in for the parts of Modrinth and CurseForge the launcher talks
# to while it looks for and installs mod updates, so hidden runs never touch the
# real services.
#
#   python tools\dev\content-standin.py make  --fixture C:\temp\fx
#   python tools\dev\content-standin.py github --fixture C:\temp\fx --port 8765
#   python tools\dev\content-standin.py serve --fixture C:\temp\fx --port 8765
#
# "make" adds four instances to a data folder made by make-fixture.ps1 (a Fabric
# instance with 40 mods, a dozen of which have a newer version; a modpack; a
# Forge instance whose mods come from CurseForge; an empty one) and writes what
# the stand-in serves next to them in standin\. "serve" answers on 127.0.0.1
# only. "github" adds repositories with packs in their releases, under the owner wrenhollow. The launcher is pointed at it with PORTAL_CONTENT_STANDIN, which a
# scripted build reads and nothing else does.
#
# POST /_control takes a JSON object that changes how it answers until the next
# one: { "throttle": 429 count, "throttleFiles": 429 count for downloads, "down": true, "slow": bytes per second,
#        "badHash": [file names], "gone": [version ids], "goneProjects": [project keys], "status": { name: code },
#        "githubLimit": seconds until GitHub answers again, "githubHide": [asset ids not put up yet], "noRanges": true }

import argparse
import hashlib
import io
import json
import os
import random
import sys
import threading
import time
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, unquote, urlparse

DAY = 86400

# name, slug, author, old version, new version (or None), extra
FABRIC_MODS = [
    ("Sodium", "sodium", "jellysquid3", "0.6.0", "0.6.5", {"risk": "pinnedBy"}),
    ("Iris Shaders", "iris", "coderbot", "1.8.0", "1.8.8", {"needs": ["sodium"]}),
    ("Lithium", "lithium", "jellysquid3", "0.13.0", "0.14.3", {}),
    ("Zoomify", "zoomify", "isXander", "2.13.5", "2.14.0", {"newNeeds": ["yacl"]}),
    ("Inventory Profiles Next", "inventory-profiles-next", "jsnwl", "2.0.4", "2.1.0", {"needs": ["libipn", "fabric-language-kotlin"], "newNeeds": ["libipn"]}),
    ("Continuity", "continuity", "PepperCode1", "3.0.0", "3.0.1-beta.1", {"channel": "beta"}),
    ("Bobby", "bobby", "Johni0702", "5.2.4", "5.2.5", {"withdrawn": True}),
    ("Krypton", "krypton", "astei", "0.2.8", "0.2.9", {}),
    ("Mod Menu", "modmenu", "Prospector", "11.0.1", "11.0.3", {}),
    ("Cloth Config API", "cloth-config", "shedaniel", "15.0.127", "15.0.140", {}),
    ("Entity Culling", "entityculling", "tr7zw", "1.7.0", "1.7.2", {}),
    ("ImmediatelyFast", "immediatelyfast", "RaphiMC", "1.3.0", "1.3.4", {}),
    ("Xaero's Minimap", "xaeros-minimap", "xaero96", "24.4.0", "24.6.1", {"held": "Newer builds move my waypoints"}),
    ("Jade", "jade", "Snownee", "15.8.0", "15.8.3", {"skipped": True}),
    ("Fabric API", "fabric-api", "modmuss50", "0.107.0+1.21.1", None, {}),
    ("Indium", "indium", "comp500", "1.0.35+mc1.21", None, {"needsExact": "sodium"}),
    ("libIPN", "libipn", "jsnwl", "6.2.0", None, {}),
    ("Fabric Language Kotlin", "fabric-language-kotlin", "modmuss50", "1.12.3+kotlin.2.0.21", None, {}),
    ("FerriteCore", "ferrite-core", "malte0811", "7.0.2", None, {}),
    ("Dynamic FPS", "dynamic-fps", "juliand665", "3.7.7", None, {}),
    ("AppleSkin", "appleskin", "squeek502", "3.0.5+mc1.21", None, {}),
    ("Mouse Tweaks", "mouse-tweaks", "YaLTeR", "2.26", None, {}),
    ("Xaero's World Map", "xaeros-world-map", "xaero96", "1.39.0", None, {}),
    ("Roughly Enough Items", "rei", "shedaniel", "16.0.783", None, {}),
    ("Architectury API", "architectury-api", "shedaniel", "13.0.8", None, {}),
    ("LambDynamicLights", "lambdynamiclights", "LambdAurora", "3.1.2+1.21.1", None, {}),
    ("Chat Heads", "chat-heads", "dzwdz", "0.12.17", None, {}),
    ("Enhanced Block Entities", "ebe", "FoundationGames", "0.10.2+1.21", None, {}),
    ("Not Enough Animations", "not-enough-animations", "tr7zw", "1.7.6", None, {}),
    ("Shulker Box Tooltip", "shulkerboxtooltip", "MisterPeModder", "5.1.3", None, {}),
    ("Puzzle", "puzzle", "Motschen", "2.0.1", None, {}),
    ("Cull Leaves", "cull-leaves", "Motschen", "3.4.0", None, {}),
    ("Better Ping Display", "better-ping-display-fabric", "Quintinity", "1.1.1", None, {}),
    ("Debugify", "debugify", "isXander", "1.21.1+1.0", None, {}),
    ("BadOptimizations", "badoptimizations", "thosea", "2.2.1", None, {}),
    ("More Culling", "moreculling", "fxmorin", "1.0.6", None, {}),
    ("Sound Physics Remastered", "sound-physics-remastered", "henkelmax", "1.21.1-1.4.5", None, {}),
    ("Visuality", "visuality", "PinkGoosik", "0.7.7+1.21", None, {}),
    ("Falling Leaves", "fallingleaves", "RandomMcSomethin", "2.3.1", None, {}),
    ("Paginated Advancements", "paginatedadvancements", "DaFuqs", "2.5.0", None, {}),
]
# Libraries a newer version asks for that the instance does not have yet.
EXTRA_MODRINTH = [
    ("YetAnotherConfigLib", "yacl", "isXander", "3.6.1+1.21-fabric"),
]

FORGE_MODS = [
    ("Just Enough Items", "jei", 238222, "mezz", "19.19.0.221", "19.21.0.246", {}),
    ("Create", "create", 328085, "simibubi", "0.5.1.f", "0.5.1.j", {"needs": [306770]}),
    ("Waystones", "waystones", 245755, "BlayTheNinth", "14.1.3", "14.1.6", {"needs": [531761]}),
    ("Supplementaries", "supplementaries", 412082, "MehVahdJukaar", "2.8.10", "2.8.17", {"blocked": True, "needs": [499980]}),
    ("Farmer's Delight", "farmers-delight", 398521, "vectorwing", "1.2.4", None, {}),
    ("Balm", "balm", 531761, "BlayTheNinth", "7.3.9", None, {}),
    ("Moonlight Lib", "selene", 499980, "MehVahdJukaar", "2.13.5", None, {}),
    ("Storage Drawers", "storage-drawers", 223852, "Texelsaur", "12.9.13", None, {}),
    ("Macaw's Bridges", "macaws-bridges", 351725, "sketch_macaw", "3.0.0", None, {}),
    ("Flywheel", "flywheel", 306770, "jozufozu", "0.6.11-13", None, {}),
]

PACK_MODS = ["sodium", "lithium", "iris", "modmenu", "cloth-config", "entityculling", "ferrite-core", "dynamic-fps", "fabric-api", "indium"]
ADDED_TO_PACK = ["appleskin", "mouse-tweaks"]

RESOURCE_PACKS = [("Faithful 32x", "faithful-32x", "Faithful Team"), ("Fresh Animations", "fresh-animations", "FreshLX"), ("Stay True", "stay-true", "haubna")]
SHADERS = [("Complementary Reimagined", "complementary-reimagined", "EminGT"), ("BSL Shaders", "bsl-shaders", "capttatsu")]
# Shown in searches but not installed anywhere, so a page has something to hide and something to show.
BROWSE_ONLY = [
    ("Distant Horizons", "distanthorizons", "jeseibel"), ("Noisium", "noisium", "Steveplays"), ("C2ME", "c2me-fabric", "ishland"),
    ("Clumps", "clumps", "Jaredlll08"), ("Model Gap Fix", "modelfix", "Phoenix-Starlight"), ("Exordium", "exordium", "tr7zw"),
    ("Language Reload", "language-reload", "Jerozgen"), ("Fast IP Ping", "fast-ip-ping", "Fallen-Breath"), ("ModernFix", "modernfix", "embeddedt"),
    ("Remove Reloading Screen", "rrls", "dimadencep"), ("Smooth Boot", "smoothboot-fabric", "UltimateBoomer"), ("Particle Rain", "particle-rain", "PigCart"),
    ("Simple Voice Chat", "simple-voice-chat", "henkelmax"), ("Carpet", "carpet", "gnembon"), ("Tweakeroo", "tweakeroo", "masa"),
    ("MiniHUD", "minihud", "masa"), ("Litematica", "litematica", "masa"), ("WorldEdit", "worldedit", "EngineHub"),
    ("Status Effect Bars", "status-effect-bars", "Benjamin-Norton"), ("Wavey Capes", "wavey-capes", "tr7zw"),
    ("3D Skin Layers", "3dskinlayers", "tr7zw"), ("Iceberg", "iceberg", "Grend"), ("Legendary Tooltips", "legendary-tooltips", "Grend"),
    ("Item Highlighter", "item-highlighter", "Grend"), ("Durability Tooltip", "durability-tooltip", "Sollace"),
    ("No Chat Reports", "no-chat-reports", "Aizistral"), ("Controlling", "controlling", "Jaredlll08"), ("Searchables", "searchables", "Jaredlll08"),
    ("Lambda Better Grass", "lambdabettergrass", "LambdAurora"), ("Polytone", "polytone", "MehVahdJukaar"),
]


def rid(text, n=8):
    """A Modrinth-looking id, the same every time for the same text."""
    alphabet = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    digest = hashlib.sha256(text.encode()).digest()
    return "".join(alphabet[b % len(alphabet)] for b in digest[:n])


def iso(ts):
    return time.strftime("%Y-%m-%dT%H:%M:%S.000000Z", time.gmtime(ts))


def mod_jar(mod_id, name, version, author, size, loader="fabric", seed=0):
    rng = random.Random(f"{mod_id}-{version}-{seed}")
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as z:
        if loader == "fabric":
            meta = {"schemaVersion": 1, "id": mod_id.replace("-", "_"), "version": version, "name": name,
                    "description": f"{name} for Fabric.", "authors": [author], "license": "MIT",
                    "depends": {"fabricloader": ">=0.15.0", "minecraft": "~1.21"}}
            z.writestr("fabric.mod.json", json.dumps(meta, indent=2))
        else:
            toml = (f'modLoader="javafml"\nloaderVersion="[47,)"\nlicense="MIT"\n\n[[mods]]\nmodId="{mod_id.replace("-", "_")}"\n'
                    f'version="{version}"\ndisplayName="{name}"\nauthors="{author}"\ndescription=\'\'\'{name} for Forge.\'\'\'\n')
            z.writestr("META-INF/mods.toml", toml)
        z.writestr("META-INF/MANIFEST.MF", f"Manifest-Version: 1.0\nImplementation-Version: {version}\n\n")
        # Filler so files have believable sizes and a download takes long enough to watch.
        z.writestr("assets/filler.bin", rng.randbytes(max(0, size)))
    return buf.getvalue()


def pack_zip(name, kind, seed):
    rng = random.Random(f"{name}-{seed}")
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as z:
        z.writestr("pack.mcmeta", json.dumps({"pack": {"pack_format": 34, "description": name}}))
        if kind == "shader":
            z.writestr("shaders/shaders.properties", "# made for a test\n")
        z.writestr("filler.bin", rng.randbytes(20000))
    return buf.getvalue()


class Data:
    def __init__(self, root, port_hint="{base}"):
        self.root = root
        self.files_dir = os.path.join(root, "files")
        os.makedirs(self.files_dir, exist_ok=True)
        self.projects = {}   # key -> project
        self.versions = {}   # version id -> version
        self.files = {}      # file name -> { sha1, sha512, size }
        self.base = port_hint

    def add_file(self, name, data):
        with open(os.path.join(self.files_dir, name), "wb") as f:
            f.write(data)
        info = {"sha1": hashlib.sha1(data).hexdigest(), "sha512": hashlib.sha512(data).hexdigest(), "size": len(data)}
        self.files[name] = info
        return info

    def save(self):
        with open(os.path.join(self.root, "standin.json"), "w", encoding="utf-8") as f:
            json.dump({"projects": self.projects, "versions": self.versions, "files": self.files}, f, indent=1)


def changelog_for(name, old, new, rng):
    lines = [f"## {name} {new}", ""]
    fixes = ["Fixed a crash when leaving a world with the inventory open", "Fixed chunks flickering at the edge of the render distance",
             "Lowered memory use when many entities are loaded", "Fixed the config screen forgetting the last tab",
             "Fixed a rare freeze when joining a server", "Made startup a little faster", "Updated translations",
             "Fixed lighting on slabs next to water", "Fixed key binds conflicting with the recipe book"]
    rng.shuffle(fixes)
    for line in fixes[: rng.randint(2, 5)]:
        lines.append(f"- {line}")
    lines.append("")
    lines.append(f"Compared with {old}, nothing needs to be done by hand.")
    return "\n".join(lines)


# A NeoForge pack shaped like the ones people really run, for the long-name walk: CurseForge files
# named the way their authors name them, Modrinth numbers with the loader and the game in them,
# bracketed and very long mod names, a name in Chinese and one in Arabic, a mod with no author.
LONG_PACK_NAME = "1.21.1 A Custom Cozy Adventure - NapTime (Farm & Charm, Create and Friends Edition)"
LETS_DO = ["Bakery", "BloomingNature", "Candlelight", "Farm&Charm", "Furniture", "Meadow", "WilderNature", "Vinery", "Brewery",
           "Camping", "Herbal Brews", "Beach Party", "Nethervinery", "Wildflowers"]
LONG_CF = ["Croptopia Delight", "Advanced Chimneys", "Macaw's Bridges", "Supplementaries Squared", "Handcrafted", "Comforts",
           "Sophisticated Backpacks", "Sophisticated Core", "Sophisticated Storage", "Waystones", "Balm", "Chipped", "Athena",
           "Resourceful Lib", "Fzzy Config", "Moonlight Lib", "Cristel Lib", "Puzzles Lib", "Collective", "Nature's Compass",
           "Explorer's Compass", "Storage Drawers", "Farmer's Delight", "Cooking for Blockheads", "Create",
           "Create: Steam 'n' Rails", "Create Crafts & Additions", "Create Deco", "Create Slice & Dice", "Polymorph", "Clumps",
           "Corpse", "Gravestone Mod", "Kotlin for Forge", "Curios API (NeoForge)", "Accessories", "Architectury API",
           "Cloth Config API (Fabric/Forge/NeoForge)", "Jade Addons (NeoForge)", "Comforts Plus", "Better Archeology",
           "Lootr", "Towns and Towers", "YUNG's API", "YUNG's Better Mineshafts", "YUNG's Better Dungeons",
           "YUNG's Better Strongholds", "Dungeons and Taverns", "Underground Villages, Stoneholm", "Immersive Paintings",
           "Immersive Armors", "Biomes O' Plenty", "Regions Unexplored", "Oh The Biomes We've Gone", "TerraBlender",
           "GlitchCore", "Serene Seasons", "Cold Sweat", "Spice of Life: Onion", "Quark", "Zeta", "Supplementaries",
           "Amendments", "Every Compat (Wood Good)", "Copycats+"]
LONG_MR = [("[ETF] Entity Texture Features - [Fabric & Forge]", "entitytexturefeatures"), ("[EMF] Entity Model Features [Fabric & Forge]", "entity-model-features"),
           ("Sodium Extra", "sodium-extra-neo"), ("Embeddium++ (Plus Plus) Rendering Additions", "embeddiumplus"), ("Iris & Oculus Flywheel Compat", "oculus-flywheel-compat"),
           ("ModernFix", "modernfix-neo"), ("FerriteCore ((Neo)Forge)", "ferrite-core-neo"), ("ImmediatelyFast", "immediatelyfast-neo"),
           ("Not Enough Recipe Book [NERB]", "nerb"), ("Fast Item Frames", "fast-item-frames"), ("Better Third Person", "better-third-person"),
           ("Xaero's Minimap", "xaeros-minimap-neo"), ("Xaero's World Map", "xaeros-world-map-neo"), ("Chat Heads", "chat-heads-neo"),
           ("Sound Physics Remastered", "sound-physics-neo"), ("Simple Voice Chat", "voicechat-neo"), ("Mouse Tweaks", "mouse-tweaks-neo"),
           ("Inventory Profiles Next", "ipn-neo"), ("Jade", "jade-neo"), ("Appleskin", "appleskin-neo"), ("EMI", "emi-neo"),
           ("Fancy Menu", "fancymenu"), ("Konkrete", "konkrete"), ("Melody", "melody"), ("Drippy Loading Screen", "drippy"),
           ("Continuity", "continuity-neo"), ("Entity Culling", "entityculling-neo"), ("Clear Despawn", "clear-despawn")]
LONG_LIBS = [("Cloth Config API (Fabric/Forge/NeoForge)", "cloth-config-neo-lib"), ("Architectury API (Fabric/Forge/NeoForge)", "architectury-neo-lib"),
             ("Fzzy Config", "fzzy-config-lib"), ("Resourceful Config", "resourceful-config-lib"), ("Kotlin for Forge", "kotlinforforge-lib"),
             ("YetAnotherConfigLib (YACL)", "yacl-neo-lib"), ("Puzzles Lib", "puzzleslib-lib")]


def make(fixture, big=0, long_names=False):
    rng = random.Random(7)
    now = int(time.time())
    data = Data(os.path.join(fixture, "standin"))
    instances = os.path.join(fixture, "instances")

    def write(path, text):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)

    def instance(iid, name, mc, loader, extra_cfg="", icon="grass", played_hours=4):
        cfg = (f'[General]\nConfigVersion=1.3\nInstanceType=OneSix\nname="{name}"\niconKey={icon}\n'
               f'lastLaunchTime={(now - played_hours * 3600) * 1000}\ntotalTimePlayed={played_hours * 5400}\n' + extra_cfg)
        write(os.path.join(instances, iid, "instance.cfg"), cfg)
        comps = [{"cachedName": "Minecraft", "cachedVersion": mc, "important": True, "uid": "net.minecraft", "version": mc}]
        if loader == "fabric":
            comps.append({"cachedName": "Fabric Loader", "cachedVersion": "0.16.9", "uid": "net.fabricmc.fabric-loader", "version": "0.16.9"})
        elif loader == "neoforge":
            comps.append({"cachedName": "NeoForge", "cachedVersion": "21.1.77", "uid": "net.neoforged", "version": "21.1.77"})
        elif loader == "forge":
            comps.append({"cachedName": "Forge", "cachedVersion": "47.3.0", "uid": "net.minecraftforge", "version": "47.3.0"})
        write(os.path.join(instances, iid, "mmc-pack.json"), json.dumps({"components": comps, "formatVersion": 1}, indent=1) + "\n")
        game = os.path.join(instances, iid, "minecraft")
        os.makedirs(os.path.join(game, "mods"), exist_ok=True)
        return game

    def toml_str(v):
        return json.dumps(v)

    def index_entry(folder, slug, name, file_name, provider, ids, version_number, hash_format, hash_value, url, origin="", loaders=("fabric",), mc="1.21.1"):
        lines = [f"filename = {toml_str(file_name)}", f"name = {toml_str(name)}", "side = 'both'",
                 "x-prismlauncher-loaders = [ " + ", ".join(toml_str(l) for l in loaders) + " ]",
                 f"x-prismlauncher-mc-versions = [ {toml_str(mc)} ]", "x-prismlauncher-release-type = 'release'",
                 f"x-prismlauncher-version-number = {toml_str(version_number)}"]
        if origin:
            lines.append(f"x-portal-pack-origin = {toml_str(origin)}")
        lines += ["", "[download]", f"hash = {toml_str(hash_value)}", f"hash-format = {toml_str(hash_format)}", "mode = 'url'", f"url = {toml_str(url)}", ""]
        if provider == "modrinth":
            lines += ["[update.modrinth]", f"mod-id = {toml_str(ids[0])}", f"version = {toml_str(ids[1])}"]
        else:
            lines += ["[update.curseforge]", f"file-id = {ids[1]}", f"project-id = {ids[0]}"]
        write(os.path.join(folder, ".index", slug + ".pw.toml"), "\n".join(lines) + "\n")

    def modrinth_project(slug, name, author, ptype="mod", loaders=("fabric",), mc=("1.21.1",)):
        pid = rid("project:" + slug)
        data.projects[pid] = {
            "source": "modrinth", "id": pid, "slug": slug, "title": name, "author": author, "type": ptype,
            "description": f"{name}, made by {author}.", "downloads": rng.randint(40_000, 60_000_000),
            "follows": rng.randint(100, 40_000), "loaders": list(loaders), "game_versions": list(mc),
            "categories": ["optimization"] if ptype == "mod" else ["decoration"], "versions": [],
            "published": iso(now - rng.randint(300, 1500) * DAY), "updated": iso(now - rng.randint(1, 60) * DAY),
        }
        return pid

    def modrinth_version(pid, number, file_name, payload, channel="release", age_days=30, deps=(), loaders=("fabric",), mc=("1.21.1",), status="listed", changelog=""):
        vid = rid(f"version:{pid}:{number}")
        info = data.add_file(file_name, payload)
        data.versions[vid] = {
            "id": vid, "project_id": pid, "version_number": number, "name": number, "version_type": channel,
            "date_published": iso(now - age_days * DAY), "status": status, "changelog": changelog,
            "loaders": list(loaders), "game_versions": list(mc),
            "dependencies": [dict(d) for d in deps],
            "file": {"name": file_name, **info},
        }
        data.projects[pid]["versions"].append(vid)
        return vid, info

    # ---- Fabric Adventure: 40 mods from Modrinth ----
    mods_dir = os.path.join(instance("fabric-adventure", "Fabric Adventure", "1.21.1", "fabric", icon="diamond", played_hours=2), "mods")
    by_slug = {}
    for name, slug, author, old, new, extra in FABRIC_MODS:
        by_slug[slug] = (name, slug, author, old, new, extra, modrinth_project(slug, name, author))
    for name, slug, author, number in EXTRA_MODRINTH:
        pid = modrinth_project(slug, name, author)
        modrinth_version(pid, number, f"{slug}-{number}.jar", mod_jar(slug, name, number, author, 180_000), age_days=6,
                         changelog=changelog_for(name, number, number, rng))
    installed_versions = {}
    for name, slug, author, old, new, extra, pid in by_slug.values():
        size = rng.randint(60_000, 900_000)
        deps = [{"project_id": by_slug[d][6], "version_id": None, "dependency_type": "required"} for d in extra.get("needs", [])]
        old_file = f"{slug}-fabric-{old}.jar"
        vid, info = modrinth_version(pid, old, old_file, mod_jar(slug, name, old, author, size), age_days=rng.randint(40, 200), deps=deps,
                                     changelog=changelog_for(name, "earlier", old, rng))
        installed_versions[slug] = vid
        with open(os.path.join(mods_dir, old_file), "wb") as f:
            f.write(open(os.path.join(data.files_dir, old_file), "rb").read())
        index_entry(mods_dir, slug, name, old_file, "modrinth", (pid, vid), old, "sha512", info["sha512"], f"{{base}}/cdn/{old_file}")
    # Indium wants exactly the Sodium that is there now.
    for name, slug, author, old, new, extra, pid in by_slug.values():
        if extra.get("needsExact"):
            other = extra["needsExact"]
            data.versions[installed_versions[slug]]["dependencies"].append(
                {"project_id": by_slug[other][6], "version_id": installed_versions[other], "dependency_type": "required"})
    for name, slug, author, old, new, extra, pid in by_slug.values():
        if not new:
            continue
        size = rng.randint(200_000, 2_400_000)
        needs = extra.get("newNeeds", extra.get("needs", []))
        deps = []
        for d in needs:
            target = by_slug[d][6] if d in by_slug else next(p for p, v in data.projects.items() if v["slug"] == d)
            deps.append({"project_id": target, "version_id": None, "dependency_type": "required"})
        status = "listed"
        modrinth_version(pid, new, f"{slug}-fabric-{new}.jar", mod_jar(slug, name, new, author, size, seed=1), channel=extra.get("channel", "release"),
                         age_days=rng.randint(1, 12), deps=deps, status=status, changelog=changelog_for(name, old, new, rng))
        if extra.get("withdrawn"):
            data.projects[pid]["withdrawnAfterCheck"] = True
    # What a person has chosen about two of them: one held with a reason, one version skipped.
    choices = {"formatVersion": 1, "reasons": {}, "skips": {}}
    pins = {}
    for name, slug, author, old, new, extra, pid in by_slug.values():
        if extra.get("held"):
            pins["modrinth:" + pid] = old
            choices["reasons"]["modrinth:" + pid] = {"text": extra["held"], "when": (now - 3 * DAY) * 1000}
        if extra.get("skipped"):
            choices["skips"]["modrinth:" + pid] = data.projects[pid]["versions"][-1]
    write(os.path.join(instances, "fabric-adventure", "portal-update-choices.json"), json.dumps(choices, indent=1) + "\n")
    write(os.path.join(instances, "fabric-adventure", "portal-pins.json"), json.dumps({"formatVersion": 1, "pins": pins}, indent=1) + "\n")

    # Resource packs and a shader, so Discover has more than mods to hide.
    for kind, rows, folder in (("resourcepack", RESOURCE_PACKS[:2], "resourcepacks"), ("shader", SHADERS[:1], "shaderpacks")):
        target = os.path.join(os.path.dirname(mods_dir), folder)
        os.makedirs(target, exist_ok=True)
        for name, slug, author in rows:
            pid = modrinth_project(slug, name, author, ptype=kind, loaders=("minecraft",) if kind == "resourcepack" else ("iris",))
            file_name = f"{slug}-1.21.1.zip"
            vid, info = modrinth_version(pid, "1.21.1", file_name, pack_zip(name, kind, 0), loaders=("minecraft",) if kind == "resourcepack" else ("iris",))
            with open(os.path.join(target, file_name), "wb") as f:
                f.write(open(os.path.join(data.files_dir, file_name), "rb").read())
            index_entry(target, slug, name, file_name, "modrinth", (pid, vid), "1.21.1", "sha512", info["sha512"], f"{{base}}/cdn/{file_name}",
                        loaders=("minecraft",) if kind == "resourcepack" else ("iris",))
    for name, slug, author in RESOURCE_PACKS[2:] + SHADERS[1:]:
        kind = "shader" if (name, slug, author) in SHADERS else "resourcepack"
        pid = modrinth_project(slug, name, author, ptype=kind, loaders=("minecraft",) if kind == "resourcepack" else ("iris",))
        modrinth_version(pid, "1.21.1", f"{slug}-1.21.1.zip", pack_zip(name, kind, 0), loaders=("minecraft",) if kind == "resourcepack" else ("iris",))
    for name, slug, author in BROWSE_ONLY:
        pid = modrinth_project(slug, name, author)
        number = f"{rng.randint(0, 4)}.{rng.randint(0, 12)}.{rng.randint(0, 9)}"
        modrinth_version(pid, number, f"{slug}-{number}.jar", mod_jar(slug, name, number, author, 50_000), age_days=rng.randint(2, 90))

    # ---- Fabulously Optimized: made from a pack ----
    pack_pid = modrinth_project("fabulously-optimized", "Fabulously Optimized", "robotkoer", ptype="modpack")
    def mrpack(version, slugs):
        # A pack whose mods ride along as overrides: nothing in it is fetched from anywhere else.
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("modrinth.index.json", json.dumps({"formatVersion": 1, "game": "minecraft", "versionId": version, "name": "Fabulously Optimized",
                                                          "files": [], "dependencies": {"minecraft": "1.21.1", "fabric-loader": "0.16.9"}}, indent=1))
            for slug in slugs:
                name, _, author, old, new, extra, pid = by_slug[slug]
                number = new if (version == "6.3.0" and new) else old
                z.writestr(f"overrides/mods/{slug}-fabric-{number}.jar", mod_jar(slug, name, number, author, 2000, seed=7))
        return buf.getvalue()

    old_pack, _ = modrinth_version(pack_pid, "6.2.0", "Fabulously.Optimized-6.2.0.mrpack", mrpack("6.2.0", PACK_MODS), age_days=50)
    modrinth_version(pack_pid, "6.3.0", "Fabulously.Optimized-6.3.0.mrpack", mrpack("6.3.0", [s for s in PACK_MODS if s != "indium"]), age_days=3,
                     changelog="## 6.3.0\n\n- Updated Sodium and Lithium\n- Added More Culling\n- Removed Indium, which Sodium no longer needs")
    pack_cfg = (f"ManagedPack=true\nManagedPackType=modrinth\nManagedPackID={pack_pid}\nManagedPackName=Fabulously Optimized\n"
                f"ManagedPackVersionID={old_pack}\nManagedPackVersionName=6.2.0\nManagedPackUpdateOnLaunch=true\n")
    # Play asks about a waiting pack update only where the launcher is told to.
    with open(os.path.join(fixture, "portallauncher.cfg"), "a", encoding="utf-8") as f:
        f.write("ManagedPackUpdateOnLaunch=true\n")
    pack_mods = os.path.join(instance("fabulously-optimized", "Fabulously Optimized 6.2.0", "1.21.1", "fabric", pack_cfg, icon="flame", played_hours=30), "mods")
    index_files = []
    for slug in PACK_MODS + ADDED_TO_PACK:
        name, _, author, old, new, extra, pid = by_slug[slug]
        vid = installed_versions[slug]
        file_name = data.versions[vid]["file"]["name"]
        with open(os.path.join(pack_mods, file_name), "wb") as f:
            f.write(open(os.path.join(data.files_dir, file_name), "rb").read())
        origin = "added" if slug in ADDED_TO_PACK else "pack"
        index_entry(pack_mods, slug, name, file_name, "modrinth", (pid, vid), old, "sha512", data.versions[vid]["file"]["sha512"],
                    f"{{base}}/cdn/{file_name}", origin=origin)
        if origin == "pack":
            index_files.append({"path": f"mods/{file_name}", "hashes": {"sha1": data.versions[vid]["file"]["sha1"], "sha512": data.versions[vid]["file"]["sha512"]},
                                "downloads": [f"https://cdn.modrinth.com/data/{pid}/versions/{vid}/{file_name}"], "fileSize": data.versions[vid]["file"]["size"]})
    write(os.path.join(instances, "fabulously-optimized", "mrpack", "modrinth.index.json"),
          json.dumps({"formatVersion": 1, "game": "minecraft", "versionId": "6.2.0", "name": "Fabulously Optimized", "files": index_files,
                      "dependencies": {"minecraft": "1.21.1", "fabric-loader": "0.16.9"}}, indent=1) + "\n")

    # ---- Builders Workshop: Forge mods from CurseForge ----
    forge_mods = os.path.join(instance("builders-workshop", "Builders Workshop", "1.20.1", "forge", icon="planks", played_hours=60), "mods")
    file_serial = 5_100_000
    for name, slug, mid, author, old, new, extra in FORGE_MODS:
        key = f"cf:{mid}"
        data.projects[key] = {"source": "curseforge", "id": mid, "slug": slug, "title": name, "author": author, "type": "mod",
                              "description": f"{name}, made by {author}.", "downloads": rng.randint(1_000_000, 200_000_000),
                              "loaders": ["forge"], "game_versions": ["1.20.1"], "versions": []}
        for number, is_new in ((old, False), (new, True)):
            if not number:
                continue
            file_serial += rng.randint(1000, 90000)
            file_name = f"{slug}-forge-1.20.1-{number}.jar"
            payload = mod_jar(slug, name, number, author, rng.randint(100_000, 1_800_000), loader="forge", seed=int(is_new))
            info = data.add_file(file_name, payload)
            fid = str(file_serial)
            data.versions[fid] = {"id": fid, "project_id": key, "version_number": number, "name": file_name, "version_type": "release",
                                  "date_published": iso(now - (rng.randint(1, 10) if is_new else rng.randint(60, 300)) * DAY), "status": "listed",
                                  "loaders": ["forge"], "game_versions": ["1.20.1"],
                                  "dependencies": [{"modId": d, "relationType": 3} for d in extra.get("needs", [])],
                                  "blocked": bool(extra.get("blocked")) and is_new, "file": {"name": file_name, **info},
                                  "changelog": "<p>" + "</p><p>".join(changelog_for(name, old, number, rng).splitlines()[2:]) + "</p>"}
            data.projects[key]["versions"].append(fid)
            if not is_new:
                with open(os.path.join(forge_mods, file_name), "wb") as f:
                    f.write(payload)
                index_entry(forge_mods, slug, name, file_name, "curseforge", (mid, fid), number, "sha1", info["sha1"], f"{{base}}/cdn/{file_name}",
                            loaders=("forge",), mc="1.20.1")

    # ---- Big Pack: hundreds of mods, a run of fifty, for timing ----
    if big > 0:
        big_mods = os.path.join(instance("big-pack", "Big Pack", "1.21.1", "fabric", icon="gear", played_hours=1), "mods")
        words = ["Better", "Simple", "Fast", "Tiny", "Quiet", "Clear", "Smooth", "Lazy", "Bright", "Deep", "Wild", "Cozy"]
        things = ["Caves", "Lanterns", "Bridges", "Boats", "Doors", "Farms", "Signs", "Maps", "Tools", "Chests", "Rails", "Bees", "Clouds", "Leaves", "Paths"]
        for n in range(big):
            name = f"{words[n % len(words)]} {things[(n // len(words)) % len(things)]} {n // (len(words) * len(things)) + 1}"
            slug = name.lower().replace(" ", "-")
            pid = modrinth_project(slug, name, "maker" + str(n % 17))
            old, new = "1.0." + str(n % 9), "1.1." + str(n % 9)
            old_file = f"{slug}-{old}.jar"
            vid, info = modrinth_version(pid, old, old_file, mod_jar(slug, name, old, "maker", 4000), age_days=90)
            with open(os.path.join(big_mods, old_file), "wb") as f:
                f.write(open(os.path.join(data.files_dir, old_file), "rb").read())
            index_entry(big_mods, slug, name, old_file, "modrinth", (pid, vid), old, "sha512", info["sha512"], f"{{base}}/cdn/{old_file}")
            if n % 6 == 0 and n // 6 < 50:
                modrinth_version(pid, new, f"{slug}-{new}.jar", mod_jar(slug, name, new, "maker", 120_000, seed=1), age_days=2,
                                 changelog=changelog_for(name, old, new, rng))

    # ---- Cozy pack: over a hundred updates with the names real ones have ----
    if long_names:
        cozy = os.path.join(instance("cozy-naptime", LONG_PACK_NAME, "1.21.1", "neoforge", icon="flame", played_hours=9), "mods")
        serial = 6_200_000
        names = [(f"[Let's Do] {n}" + (" - Farm&Charm Compat" if i % 2 == 0 else ""), n) for i, n in enumerate(LETS_DO)] + [(n, n) for n in LONG_CF]
        for n, (title, short) in enumerate(names):
            mid = 900_000 + n
            key = f"cf:{mid}"
            slug = "".join(c for c in short.lower().replace(" ", "-") if c.isalnum() or c == "-")
            author = "" if n == 7 else ["satisfy", "MehVahdJukaar", "BlayTheNinth", "sketch_macaw", "Team Resourceful"][n % 5]
            data.projects[key] = {"source": "curseforge", "id": mid, "slug": slug, "title": title, "author": author, "type": "mod",
                                  "description": f"{title}, made for a long-name walk.", "downloads": rng.randint(100_000, 90_000_000),
                                  "loaders": ["neoforge"], "game_versions": ["1.21.1"], "versions": []}
            old, new = f"{1 + n % 4}.{n % 7}.{10 + n % 13}", f"{1 + n % 4}.{n % 7}.{11 + n % 13}"
            for number, is_new in ((old, False), (new, True)):
                serial += 1000 + n
                style = n % 3
                display = (f"{short} - {number} - NEOFORGE - 1.21.1" if style == 0 else
                           f"{short} 1.21.1 v{number} NeoForge" if style == 1 else f"{slug}-neoforge-1.21.1-{number}.jar")
                file_name = f"{slug}-neoforge-1.21.1-{number}.jar"
                size = 28_000_000 if (n == 12 and is_new) else rng.randint(40_000, 900_000)
                payload = mod_jar(slug, title, number, author or "nobody", size, loader="forge", seed=int(is_new))
                info = data.add_file(file_name, payload)
                fid = str(serial)
                data.versions[fid] = {"id": fid, "project_id": key, "version_number": number, "name": file_name, "display": display,
                                      "version_type": "beta" if (is_new and n % 17 == 5) else "release",
                                      "date_published": iso(now - (rng.randint(1, 10) if is_new else rng.randint(60, 300)) * DAY), "status": "listed",
                                      "loaders": ["neoforge"], "game_versions": ["1.21.1"], "dependencies": [],
                                      "blocked": is_new and n == 20, "file": {"name": file_name, **info},
                                      "changelog": "<p>" + "</p><p>".join(changelog_for(title, old, number, rng).splitlines()[2:]) + "</p>"}
                data.projects[key]["versions"].append(fid)
                if not is_new:
                    with open(os.path.join(cozy, file_name), "wb") as f:
                        f.write(payload)
                    index_entry(cozy, slug, title, file_name, "curseforge", (mid, fid), display, "sha1", info["sha1"], f"{{base}}/cdn/{file_name}",
                                loaders=("neoforge",))
        libs = {}
        for title, slug in LONG_LIBS:
            pid = modrinth_project(slug, title, "libmaker", loaders=("neoforge",))
            number = f"{rng.randint(1, 15)}.{rng.randint(0, 9)}.{rng.randint(0, 40)}+1.21.1-neoforge"
            modrinth_version(pid, number, f"{slug}-{number}.jar", mod_jar(slug, title, number, "libmaker", 60_000), age_days=20, loaders=("neoforge",))
            libs[slug] = pid
        cozy_choices = {"formatVersion": 1, "reasons": {}, "skips": {}}
        cozy_pins = {}
        specials = LONG_MR + [("方块世界：简体中文的漂亮方块与家具 Blocky World", "blocky-world-cjk"), ("عالم المكعبات الجميل Cube World", "cube-world-rtl")]
        for n, (title, slug) in enumerate(specials):
            pid = modrinth_project(slug, title, "" if n == 3 else "tr7zw", loaders=("neoforge",))
            style = n % 4
            v_old, v_new = f"{2 + n % 5}.{n % 9}.{n}", f"{2 + n % 5}.{n % 9}.{n + 1}"
            fmt = [lambda v: f"{v}-neoforge-1.21", lambda v: f"mc1.21.1-{v}+build.{n + 3}", lambda v: f"{v}+1.21.1-neoforge", lambda v: f"neoforge-1.21.1-{v}"][style]
            old, new = fmt(v_old), fmt(v_new)
            size = rng.randint(80_000, 1_200_000)
            old_file = f"{slug}-{old}.jar"
            vid, info = modrinth_version(pid, old, old_file, mod_jar(slug, title, old, "tr7zw", size), age_days=rng.randint(40, 200), loaders=("neoforge",))
            with open(os.path.join(cozy, old_file), "wb") as f:
                f.write(open(os.path.join(data.files_dir, old_file), "rb").read())
            index_entry(cozy, slug, title, old_file, "modrinth", (pid, vid), old, "sha512", info["sha512"], f"{{base}}/cdn/{old_file}", loaders=("neoforge",))
            deps = [{"project_id": p, "version_id": None, "dependency_type": "required"} for p in libs.values()] if n == 0 else []
            modrinth_version(pid, new, f"{slug}-{new}.jar", mod_jar(slug, title, new, "tr7zw", size, seed=1), age_days=rng.randint(1, 12), deps=deps,
                             loaders=("neoforge",), channel="beta" if n == 4 else "release",
                             changelog=changelog_for(title, old, new, rng))
            if n == 5:
                data.projects[pid]["withdrawnAfterCheck"] = True
            if n == 1:
                cozy_pins["modrinth:" + pid] = old
                cozy_choices["reasons"]["modrinth:" + pid] = {"text": "The newer builds of this one change how every villager and every horse look in the "
                                                                      "whole pack, and the resource pack we all use has not caught up yet, so leave it here "
                                                                      "until the Fresh Animations people say it is fine", "when": (now - 5 * DAY) * 1000}
            if n == 2:
                cozy_choices["skips"]["modrinth:" + pid] = data.projects[pid]["versions"][-1]
        write(os.path.join(instances, "cozy-naptime", "portal-update-choices.json"), json.dumps(cozy_choices, indent=1) + "\n")
        write(os.path.join(instances, "cozy-naptime", "portal-pins.json"), json.dumps({"formatVersion": 1, "pins": cozy_pins}, indent=1) + "\n")

    # ---- Fresh Fabric: nothing in it yet ----
    os.makedirs(os.path.join(instance("fresh-fabric", "Fresh Fabric", "1.21.1", "fabric", icon="grass", played_hours=0), "mods"), exist_ok=True)

    data.save()
    print(f"stand-in data: {len(data.projects)} projects, {len(data.versions)} versions, {len(data.files)} files in {data.root}")


# ---------------------------------------------------------------------------
# Favorites: more projects with the names people really star, and a favorites file that holds
# them, a CurseForge twin, one starred while offline, one renamed and one the sites took down.

FAV_MR = [
    # name, slug, author, type, loaders, game versions, channel of the only build
    ("YUNG's Better Nether Fortresses (NeoForge)", "yungs-better-nether-fortresses", "YUNGNICKYOUNG", "mod", ("neoforge",), ("1.21.1",), "release"),
    ("Distant Horizons: A Level of Detail mod", "distanthorizons-fav", "jeseibel", "mod", ("fabric", "neoforge"), ("1.21.1", "1.20.1"), "release"),
    ("Sodium Extra", "sodium-extra", "FlashyReese", "mod", ("fabric",), ("1.21.1",), "beta"),
    ("Reese's Sodium Options", "reeses-sodium-options", "FlashyReese", "mod", ("fabric",), ("1.21.1",), "release"),
    ("Create Fabric (Unofficial Port, Refabricated)", "create-fabric-refabricated", "Fabricators of Create", "mod", ("fabric",), ("1.20.1",), "release"),
    ("Not Enough Animations", "not-enough-animations-fav", "tr7zw", "mod", ("fabric", "forge", "neoforge"), ("1.21.1",), "release"),
    ("Better Leaves", "better-leaves", "Motschen", "resourcepack", (), ("1.21.1", "1.20.1"), "release"),
    ("Photon Shader", "photon-shader", "SixthSurge", "shader", ("iris",), ("1.21.1",), "release"),
    ("Terralith Data Pack (World Generation Overhaul)", "terralith", "Stardust Labs", "datapack", (), ("1.21.1",), "release"),
    ("Cobblemon Official Modpack [Fabric]", "cobblemon-fabric", "Cobblemon", "modpack", ("fabric",), ("1.21.1",), "release"),
]
# The same mods on CurseForge: two are the same project (same slug, same author), one only shares a name.
FAV_CF = [
    (910001, "Sodium Extra", "sodium-extra", "FlashyReese", ("fabric",), ("1.21.1",)),
    (910002, "Better Leaves", "better-leaves-remastered", "Saltin", ("forge",), ("1.20.1",)),
    (910003, "Waystones Teleport Plus", "waystones-teleport-plus", "SomebodyElse", ("forge",), ("1.20.1",)),
]


def favorites(fixture):
    root = os.path.join(fixture, "standin")
    with open(os.path.join(root, "standin.json"), encoding="utf-8") as f:
        raw = json.load(f)
    data = Data(root)
    data.projects, data.versions, data.files = raw["projects"], raw["versions"], raw["files"]
    now = int(time.time())
    rng = random.Random(11)

    def add_version(key, pid_for_files, number, loaders, mc, channel, kind, name):
        vid = rid(f"version:{key}:{number}") if not key.startswith("cf:") else str(5_900_000 + len(data.versions))
        if kind in ("mod",):
            payload = mod_jar(pid_for_files, name, number, "author", 30000, loader=(loaders[0] if loaders else "fabric"), seed=3)
            file_name = f"{pid_for_files}-{number}.jar"
        else:
            payload = pack_zip(name, kind, 3)
            file_name = f"{pid_for_files}-{number}.zip"
        info = data.add_file(file_name, payload)
        data.versions[vid] = {
            "id": vid, "project_id": key, "version_number": number, "name": number, "version_type": channel,
            "date_published": iso(now - rng.randint(2, 90) * DAY), "status": "listed", "changelog": "",
            "loaders": list(loaders) or (["minecraft"] if kind != "datapack" else ["datapack"]), "game_versions": list(mc),
            "dependencies": [], "file": {"name": file_name, **info},
        }
        data.projects[key]["versions"].append(vid)

    for name, slug, author, ptype, loaders, mc, channel in FAV_MR:
        pid = rid("project:" + slug)
        if pid in data.projects:
            continue
        data.projects[pid] = {
            "source": "modrinth", "id": pid, "slug": slug, "title": name, "author": author, "type": ptype,
            "description": f"{name}, made by {author}.", "downloads": rng.randint(40_000, 60_000_000), "follows": rng.randint(100, 40_000),
            "loaders": list(loaders), "game_versions": list(mc), "categories": ["utility"], "versions": [],
            "published": iso(now - rng.randint(300, 1500) * DAY), "updated": iso(now - rng.randint(1, 60) * DAY),
        }
        add_version(pid, slug, "1.4.2", loaders, mc, channel, ptype, name)
    for mid, name, slug, author, loaders, mc in FAV_CF:
        key = f"cf:{mid}"
        if key in data.projects:
            continue
        data.projects[key] = {"source": "curseforge", "id": mid, "slug": slug, "title": name, "author": author, "type": "mod",
                              "description": f"{name}, made by {author}.", "downloads": rng.randint(40_000, 9_000_000),
                              "loaders": list(loaders), "game_versions": list(mc), "versions": []}
        add_version(key, slug + "-cf", "2.0.0", loaders, mc, "release", "mod", name)
    # A CurseForge pack lists what it holds as included files (relation 6), so its Contents tab has rows too.
    pack_key = "cf:910010"
    if pack_key not in data.projects:
        inside = [k for k, p in data.projects.items() if p["source"] == "curseforge" and p["type"] == "mod"]
        data.projects[pack_key] = {"source": "curseforge", "id": 910010, "slug": "better-mc-forge-bmc4", "title": "Better MC [FORGE] - BMC4",
                                   "author": "SharkieFPS", "type": "modpack", "description": "Better MC [FORGE] - BMC4, made by SharkieFPS.",
                                   "downloads": 18_400_000, "loaders": ["forge"], "game_versions": ["1.20.1"], "versions": []}
        add_version(pack_key, "better-mc-forge-bmc4", "v41.5", ("forge",), ("1.20.1",), "release", "modpack", "Better MC [FORGE] 1.20.1 v41.5")
        for vid in data.projects[pack_key]["versions"]:
            data.versions[vid]["name"] = "Better MC [FORGE] 1.20.1 v41.5"
            data.versions[vid]["dependencies"] = [{"modId": int(k[3:]), "relationType": 6} for k in inside]
    by_slug = {p["slug"]: k for k, p in data.projects.items() if p["source"] == "modrinth"}
    # The Cobblemon pack lists what it is built on, the way Modrinth packs do, so its Contents tab has rows to star.
    pack = by_slug.get("cobblemon-fabric")
    if pack:
        inside = [by_slug[s] for s in ("sodium", "lithium", "iris", "modmenu", "entityculling", "ferrite-core", "dynamic-fps", "appleskin",
                                        "jade", "xaeros-minimap", "reeses-sodium-options", "not-enough-animations-fav") if s in by_slug]
        for vid in data.projects[pack]["versions"]:
            data.versions[vid]["dependencies"] = [{"project_id": k, "version_id": None, "dependency_type": "embedded"} for k in inside]
    data.save()

    def entry(key, added_days, lists=(), **over):
        p = data.projects[key]
        e = {"id": key, "title": p["title"], "author": p["author"], "summary": p["description"], "type": p["type"],
             "slug": p["slug"], "gameVersions": p["game_versions"], "loaders": p["loaders"] if p["type"] in ("mod", "modpack", "shader") else [],
             "added": (now - added_days * DAY) * 1000, "checked": (now - added_days * DAY) * 1000, "lists": list(lists)}
        e.update(over)
        return e

    every, totry = "l-every", "l-totry"
    picks = [
        ("sodium", 1, (every,)), ("iris", 1, (every,)), ("lithium", 2, (every,)), ("modmenu", 2, (every,)),
        ("entityculling", 3, (every,)), ("ferrite-core", 3, (every,)), ("dynamic-fps", 4, (every,)), ("appleskin", 4, (every,)),
        ("mouse-tweaks", 5, (every,)), ("xaeros-minimap", 5, (every,)), ("jade", 6, (every,)), ("continuity", 6, (every,)),
        ("yungs-better-nether-fortresses", 7, (totry,)), ("distanthorizons-fav", 8, (totry,)), ("sodium-extra", 9, (every, totry)),
        ("reeses-sodium-options", 9, ()), ("create-fabric-refabricated", 10, (totry,)), ("not-enough-animations-fav", 11, ()),
        ("better-leaves", 12, ()), ("photon-shader", 13, (totry,)), ("complementary-reimagined", 13, ()), ("fresh-animations", 14, ()),
        ("faithful-32x", 15, ()), ("terralith", 16, (totry,)), ("cobblemon-fabric", 17, (totry,)), ("fabulously-optimized", 18, ()),
        ("entitytexturefeatures", 19, ()), ("embeddiumplus", 20, ()), ("fancymenu", 21, ()),
    ]
    favs = []
    for slug, days, lists in picks:
        key = by_slug.get(slug)
        if key:
            favs.append(entry(key, days, lists))
    for key, days in (("cf:238222", 22), ("cf:328085", 23), ("cf:900000", 24), ("cf:910003", 25)):
        if key in data.projects:
            favs.append(entry(key, days))
    # Sodium Extra is on both sites: the same slug and the same author, so it is one favorite.
    for f in favs:
        if f.get("slug") == "sodium-extra":
            f["twin"] = "cf:910001"
    # Starred from a Content tab while offline: only what the file said.
    favs.append({"id": rid("project:clear-skies"), "title": "Clear Skies", "author": "grondag", "summary": "", "type": "mod",
                 "gameVersions": [], "loaders": [], "added": (now - 26 * DAY) * 1000, "lists": [totry]})
    # Taken down from Modrinth since it was starred: what was saved stays.
    favs.append({"id": rid("project:better-clouds-gone"), "title": "Better Clouds", "author": "Qendolin",
                 "summary": "Beautiful clouds in touching distance.", "type": "mod", "slug": "better-clouds",
                 "gameVersions": ["1.21.1", "1.20.1"], "loaders": ["fabric"], "added": (now - 40 * DAY) * 1000,
                 "checked": (now - 40 * DAY) * 1000, "lists": []})
    # Renamed on the site since: the saved name is the old one until the sites are asked.
    for f in favs:
        if f.get("slug") == "fancymenu":
            f["title"] = "FancyMenu [Forge]"
            f["checked"] = 0
    lists = [{"id": every, "name": "Every instance", "created": (now - 30 * DAY) * 1000},
             {"id": totry, "name": "To try", "created": (now - 20 * DAY) * 1000}]
    with open(os.path.join(fixture, "portal-favorites.json"), "w", encoding="utf-8") as f:
        json.dump({"version": 1, "lists": lists, "favorites": favs}, f, indent=1)
    print(f"favorites: {len(favs)} in {fixture}, stand-in now {len(data.projects)} projects")


# ---------------------------------------------------------------------------
# Serving


# ---------------------------------------------------------------------------
# GitHub: repositories with packs in their releases, and the ones that have none.

def github(fixture, port):
    root = os.path.join(fixture, "standin")
    os.makedirs(os.path.join(root, "files"), exist_ok=True)
    known = os.path.join(root, "standin.json")
    raw = {"projects": {}, "versions": {}, "files": {}}
    if os.path.exists(known):
        with open(known, encoding="utf-8") as f:
            raw = json.load(f)
    # What is inside a pack is zipped up for good, so its addresses need the port it will be served on.
    data = Data(root, f"http://127.0.0.1:{port}")
    data.projects, data.versions, data.files = raw["projects"], raw["versions"], raw["files"]
    now = int(time.time())
    repos = {}
    serial = [310_400_100]

    def asset(name, payload):
        info = data.add_file(name, payload)
        serial[0] += 17
        return {"id": serial[0], "name": name, "state": "uploaded", "size": info["size"], "download_count": 4127,
                "digest": "sha256:" + hashlib.sha256(payload).hexdigest(), "browser_download_url": f"{{base}}/cdn/{name}"}

    def release(tag, name, days, assets, notes="", test=False):
        return {"tag_name": tag, "name": name, "draft": False, "prerelease": test, "published_at": iso(now - days * DAY), "body": notes, "assets": assets}

    def repo(owner, name, about, releases, readme="", stars=0):
        repos[f"{owner}/{name}".lower()] = {
            "repo": {"full_name": f"{owner}/{name}", "name": name, "description": about, "owner": {"login": owner, "avatar_url": ""},
                     "stargazers_count": stars, "pushed_at": iso(now - 2 * DAY), "created_at": iso(now - 700 * DAY), "has_issues": True,
                     "license": {"spdx_id": "MIT"}},
            "readme": readme, "releases": releases}

    made = set()

    def fetched(mod, version, size=40_000):
        name = f"{mod}-{version}.jar"
        # Made once: a zip carries the time it was made, and with it another hash.
        info = data.files[name] if name in made else data.add_file(name, mod_jar(mod, mod.replace("-", " ").title(), version, "WrenHollow", size))
        made.add(name)
        return {"path": f"mods/{name}", "hashes": {"sha1": info["sha1"], "sha512": info["sha512"]}, "fileSize": info["size"],
                "downloads": [f"{{base}}/cdn/{name}"]}

    def mrpack(title, version, files, inside, loader):
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("modrinth.index.json", json.dumps({"formatVersion": 1, "game": "minecraft", "versionId": version, "name": title, "files": files,
                                                          "dependencies": {"minecraft": "1.21.1", **loader}}, indent=1).replace("{base}", data.base))
            for path, payload in inside.items():
                z.writestr("overrides/" + path, payload)
        return buf.getvalue()

    fabric, neo = {"fabric-loader": "0.16.9"}, {"neoforge": "21.1.77"}
    title = "Cozy Adventures: Farm & Charm Edition"
    big = random.Random(5)
    music = {f"resourcepacks/Cozy Adventures Soundtrack/assets/track{i}.ogg": big.randbytes(1_500_000) for i in range(6)}
    out = []
    for at, (version, days, test) in enumerate([("1.4.0", 60, False), ("1.5.0", 20, False), ("1.6.0-beta.1", 3, True)]):
        assets = []
        for loader, needs in (("fabric", fabric), ("neoforge", neo)):
            inside = {**music, "config/cozy-adventures-client.toml": f"# pack {version}\nlanterns = {at}\n", "options.txt": "guiScale:3\n",
                      f"mods/cozy-core-{loader}-{version}.jar": mod_jar("cozy-core", "Cozy Core", version, "WrenHollow", 30_000)}
            files = [fetched("lantern-paths", "2.1.0"), fetched("farm-and-charm", version)]
            assets.append(asset(f"Cozy-Adventures-Farm-and-Charm-Edition-{loader}-{version}+mc1.21.1.mrpack", mrpack(title, version, files, inside, needs)))
        assets.append(asset(f"Cozy-Adventures-server-{version}.zip", pack_zip("server", "server", at)))
        out.insert(0, release("v" + version, f"Cozy Adventures {version}", days, assets,
                              f"## What's new in {version}\n\n- Updated Farm & Charm to {version}\n- Lanterns along every path to the village\n- Fixed cows walking through the new fences\n\n"
                              "Worlds from the last version open as they are. **Make a copy first** if you care about one.", test))
    out.insert(0, release("v1.5.1-docs", "Only the guide", 10, [asset("Cozy-guide.pdf", b"%PDF-1.4 nothing")], "The guide, without a new pack."))
    repo("WrenHollow", "Cozy-Adventures-Farm-and-Charm-Edition", "A cozy farming and building pack with quiet villages, long roads and Friends & Charm, for evenings on a small server.", out,
         "# Cozy Adventures\n\nA pack for **slow evenings**. Build a farm, meet the village, follow the lanterns.\n\n![the village](docs/village.png)\n\n## Before you start\n\n"
         "Give the game 6 GB. Read the [guide](docs/GUIDE.md) for the rest.\n\n- 140 mods\n- Works on servers\n- No quests, no hurry\n", 418)

    def flame(version, lines):
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("manifest.json", json.dumps({"minecraft": {"version": "1.20.1", "modLoaders": [{"id": "forge-47.3.0", "primary": True}]}, "manifestType": "minecraftModpack",
                                                    "manifestVersion": 1, "name": "Ironworks", "version": version, "author": "WrenHollow", "files": [], "overrides": "overrides"}))
            for path, payload in lines.items():
                z.writestr("overrides/" + path, payload)
        return buf.getvalue()

    repo("WrenHollow", "ironworks", "", [release("2.1", "", 4, [asset("ironworks-2.1.zip", flame("2.1", {"config/iron.cfg": "b=2\n", "config/new.cfg": "c=3\n"}))], "Faster trains."),
                                         release("2.0", "", 40, [asset("ironworks-2.0.zip", flame("2.0", {"config/iron.cfg": "a=1\n"}))])])
    open_file = {"path": "mods/open.jar", "hashes": {"sha1": "0" * 40, "sha512": "0" * 128}, "fileSize": 9, "downloads": ["http://files.example.com/open.jar"]}
    repo("WrenHollow", "open-door", "Downloads over plain http.", [release("v1", "", 9, [asset("open-door-1.mrpack", mrpack("Open Door", "1", [open_file], {}, fabric))])])
    repo("WrenHollow", "empty-field", "Nothing released yet.", [])
    repo("WrenHollow", "just-a-tool", "A tool, not a pack.", [release("v3", "", 9, [asset("tool-sources.zip", pack_zip("tool", "x", 1))])])
    data.save()
    with open(os.path.join(root, "github.json"), "w", encoding="utf-8") as f:
        json.dump(repos, f, indent=1)


class State:
    def __init__(self, root):
        self.github = {}
        if os.path.exists(os.path.join(root, "github.json")):
            with open(os.path.join(root, "github.json"), encoding="utf-8") as f:
                self.github = json.load(f)
        with open(os.path.join(root, "standin.json"), encoding="utf-8") as f:
            raw = json.load(f)
        self.root = root
        self.projects = raw["projects"]
        self.versions = raw["versions"]
        self.files = raw["files"]
        self.by_hash = {}
        for vid, v in self.versions.items():
            self.by_hash[v["file"]["sha1"]] = vid
            self.by_hash[v["file"]["sha512"]] = vid
        self.by_slug = {p["slug"]: k for k, p in self.projects.items()}
        self.control = {}
        self.log = []
        self.lock = threading.Lock()
        # Versions the update lookup has handed out at least once.
        self.offered = set()


def mr_version(state, base, v):
    f = v["file"]
    return {
        "id": v["id"], "project_id": v["project_id"], "author_id": "author", "featured": False, "name": v["name"],
        "version_number": v["version_number"], "changelog": v.get("changelog", ""), "changelog_url": None,
        "date_published": v["date_published"], "downloads": 1000, "version_type": v["version_type"], "status": v["status"],
        "requested_status": None,
        "files": [{"hashes": {"sha1": f["sha1"], "sha512": f["sha512"]}, "url": f"{base}/cdn/{f['name']}", "filename": f["name"],
                   "primary": True, "size": f["size"], "file_type": None}],
        "dependencies": [{"version_id": d.get("version_id"), "project_id": d["project_id"], "file_name": None,
                          "dependency_type": d["dependency_type"]} for d in v["dependencies"]],
        "game_versions": v["game_versions"], "loaders": v["loaders"],
    }


def mr_project(base, key, p):
    return {
        "id": p["id"], "slug": p["slug"], "project_type": p["type"], "title": p["title"], "description": p["description"],
        "body": f"# {p['title']}\n\n{p['description']}\n\nMade for testing.", "categories": p["categories"], "additional_categories": [],
        "client_side": "required", "server_side": "optional", "downloads": p["downloads"], "followers": p["follows"],
        "icon_url": None, "color": None, "game_versions": p["game_versions"], "loaders": p["loaders"], "versions": p["versions"],
        "team": "team", "published": p["published"], "updated": p["updated"], "license": {"id": "MIT", "name": "MIT License", "url": None},
        "gallery": [], "issues_url": None, "source_url": None, "wiki_url": None, "discord_url": None, "donation_urls": [],
        "status": "approved",
    }


def mr_hit(p, latest):
    return {
        "project_id": p["id"], "project_type": p["type"], "slug": p["slug"], "author": p["author"], "title": p["title"],
        "description": p["description"], "categories": p["categories"] + p["loaders"], "display_categories": p["categories"],
        "versions": p["game_versions"], "downloads": p["downloads"], "follows": p["follows"], "icon_url": "",
        "date_created": p["published"], "date_modified": p["updated"], "latest_version": latest, "license": "MIT",
        "client_side": "required", "server_side": "optional", "gallery": [], "featured_gallery": None, "color": None,
    }


def cf_file(base, v):
    f = v["file"]
    loader = {"forge": "Forge", "fabric": "Fabric", "neoforge": "NeoForge"}
    return {
        "id": int(v["id"]), "gameId": 432, "modId": int(v["project_id"][3:]), "isAvailable": v["status"] == "listed",
        "displayName": v.get("display", f["name"]), "fileName": f["name"], "releaseType": {"release": 1, "beta": 2, "alpha": 3}[v["version_type"]],
        "fileStatus": 4, "hashes": [{"value": f["sha1"], "algo": 1}], "fileDate": v["date_published"], "fileLength": f["size"],
        "downloadCount": 1000, "downloadUrl": None if v.get("blocked") else f"{base}/cdn/{f['name']}",
        "gameVersions": v["game_versions"] + [loader[l] for l in v["loaders"]], "sortableGameVersions": [],
        "dependencies": v["dependencies"], "alternateFileId": 0, "isServerPack": False, "fileFingerprint": 0, "modules": [],
    }


# CurseForge's class of a project, as its search and its pages give it.
CF_CLASS = {"mod": 6, "modpack": 4471, "resourcepack": 12, "shader": 6552, "datapack": 6945}


def cf_mod(base, state, key, p):
    files = [state.versions[i] for i in p["versions"]]
    files.sort(key=lambda v: v["date_published"], reverse=True)
    return {
        "id": p["id"], "gameId": 432, "name": p["title"], "slug": p["slug"],
        "links": {"websiteUrl": f"https://www.curseforge.com/minecraft/mc-mods/{p['slug']}", "wikiUrl": "", "issuesUrl": "", "sourceUrl": ""},
        "summary": p["description"], "status": 4, "downloadCount": p["downloads"], "isFeatured": False, "primaryCategoryId": 423,
        "categories": [], "classId": CF_CLASS.get(p["type"], 6), "authors": [{"id": 1, "name": p["author"], "url": ""}], "logo": None, "screenshots": [],
        "mainFileId": int(files[0]["id"]), "latestFiles": [cf_file(base, v) for v in files[:3]],
        "latestFilesIndexes": [{"gameVersion": v["game_versions"][0], "fileId": int(v["id"]), "filename": v["file"]["name"],
                                "releaseType": {"release": 1, "beta": 2, "alpha": 3}[v["version_type"]], "gameVersionTypeId": 1,
                                "modLoader": {"forge": 1, "fabric": 4, "quilt": 5, "neoforge": 6}.get(v["loaders"][0], 1)} for v in files],
        "dateCreated": "2021-01-01T00:00:00Z", "dateModified": files[0]["date_published"], "dateReleased": files[0]["date_published"],
        "allowModDistribution": not any(v.get("blocked") for v in files), "gamePopularityRank": 10, "isAvailable": True, "thumbsUpCount": 0,
    }


def c_gone(state):
    """Projects a test says were taken down from their site."""
    return set(state.control.get("goneProjects", []))


def channel_rank(name):
    return {"release": 0, "beta": 1, "alpha": 2}.get(name, 0)


class Handler(BaseHTTPRequestHandler):
    server_version = "standin/1"

    def log_message(self, fmt, *args):
        pass

    @property
    def state(self):
        return self.server.state

    def base(self):
        return f"http://127.0.0.1:{self.server.server_address[1]}"

    def reply(self, code, body, content_type="application/json", headers=None):
        raw = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(code)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(raw)))
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(raw)

    def gate(self, path):
        """Applies the outage and throttling a test asked for. True when it answered already."""
        c = self.state.control
        with self.state.lock:
            self.state.log.append(f"{self.command} {self.path}")
        if path.startswith("/_"):
            return False
        if c.get("down"):
            self.reply(503, {"error": "down"})
            return True
        if c.get("throttleFiles", 0) > 0 and path.startswith("/cdn/"):
            with self.state.lock:
                c["throttleFiles"] -= 1
            self.reply(429, {"error": "slow down"}, headers={"Retry-After": "90"})
            return True
        if c.get("throttle", 0) > 0 and not path.startswith("/cdn/"):
            with self.state.lock:
                c["throttle"] -= 1
            self.reply(429, {"error": "slow down"}, headers={"Retry-After": str(c.get("retryAfter", 20))})
            return True
        return False

    def body_json(self):
        length = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(length) if length else b"{}"
        try:
            return json.loads(raw or b"{}")
        except ValueError:
            return {}

    def do_HEAD(self):
        self.do_GET()

    def do_GET(self):
        url = urlparse(self.path)
        path = unquote(url.path)
        query = parse_qs(url.query)
        if self.gate(path):
            return
        s = self.state
        base = self.base()
        if path == "/_log":
            return self.reply(200, s.log[-400:])
        if path.startswith("/cdn/"):
            return self.serve_file(path[5:])
        if path.startswith("/modrinth/v2"):
            return self.modrinth_get(path[len("/modrinth/v2"):], query, base)
        if path.startswith("/github/repos/"):
            return self.github_get([part for part in path[len("/github/repos/"):].split("/") if part], base)
        if path.startswith("/github-raw/"):
            parts = path[len("/github-raw/"):].split("/")
            found = s.github.get("/".join(parts[:2]).lower())
            if found and found["readme"] and parts[2:] == ["HEAD", "README.md"]:
                return self.reply(200, found["readme"].encode(), "text/plain")
            return self.reply(404, {"error": "not here"})
        if path.startswith("/curseforge/v1"):
            return self.curseforge_get(path[len("/curseforge/v1"):], query, base)
        self.reply(404, {"error": "not here"})

    def do_POST(self):
        url = urlparse(self.path)
        path = unquote(url.path)
        if self.gate(path):
            return
        body = self.body_json()
        s = self.state
        base = self.base()
        if path == "/_control":
            with s.lock:
                s.control = body
            return self.reply(200, {"ok": True})
        if path == "/modrinth/v2/version_files":
            out = {}
            for h in body.get("hashes", []):
                vid = s.by_hash.get(h)
                if vid and s.versions[vid]["project_id"] in s.projects and s.projects[s.versions[vid]["project_id"]]["source"] == "modrinth":
                    out[h] = mr_version(s, base, s.versions[vid])
            return self.reply(200, out)
        if path == "/modrinth/v2/version_files/update":
            loaders = set(body.get("loaders") or [])
            games = set(body.get("game_versions") or [])
            types = set(body.get("version_types") or ["release", "beta", "alpha"])
            out = {}
            for h in body.get("hashes", []):
                vid = s.by_hash.get(h)
                if not vid:
                    continue
                pid = s.versions[vid]["project_id"]
                best = None
                for cand in s.projects[pid]["versions"]:
                    v = s.versions[cand]
                    if v["status"] != "listed" or v["version_type"] not in types or self.withdrawn(cand):
                        continue
                    if loaders and not loaders.intersection(v["loaders"]):
                        continue
                    if games and not games.intersection(v["game_versions"]):
                        continue
                    if best is None or v["date_published"] > best["date_published"]:
                        best = v
                if best:
                    out[h] = mr_version(s, base, best)
            with s.lock:
                s.offered.update(v["id"] for v in out.values())
            return self.reply(200, out)
        if path == "/curseforge/v1/mods":
            out = []
            for mid in body.get("modIds", []):
                key = f"cf:{mid}"
                if key in s.projects and key not in c_gone(s):
                    out.append(cf_mod(base, s, key, s.projects[key]))
            return self.reply(200, {"data": out})
        if path == "/curseforge/v1/mods/files":
            out = [cf_file(base, s.versions[str(fid)]) for fid in body.get("fileIds", []) if str(fid) in s.versions]
            return self.reply(200, {"data": out})
        if path == "/curseforge/v1/fingerprints/432" or path == "/curseforge/v1/fingerprints":
            return self.reply(200, {"data": {"exactMatches": [], "exactFingerprints": [], "installedFingerprints": body.get("fingerprints", [])}})
        self.reply(404, {"error": "not here"})

    def github_get(self, parts, base):
        c = self.state.control
        left = {"X-RateLimit-Remaining": "41", "X-RateLimit-Reset": str(int(time.time()) + 1500)}
        if c.get("githubLimit"):
            left = {"X-RateLimit-Remaining": "0", "X-RateLimit-Reset": str(int(time.time()) + int(c["githubLimit"]))}
            return self.reply(403, {"message": "API rate limit exceeded"}, headers=left)
        found = self.state.github.get("/".join(parts[:2]).lower())
        if not found:
            return self.reply(404, {"message": "Not Found"}, headers=left)
        body = found["repo"]
        if parts[2:] == ["releases"]:
            hidden = c.get("githubHide", [])
            body = [{**r, "assets": [a for a in r["assets"] if a["id"] not in hidden and a["name"] not in hidden]} for r in found["releases"] if r["tag_name"] not in hidden]
        raw = json.dumps(body).replace("{base}", base).encode()
        tag = '"' + hashlib.sha1(raw).hexdigest() + '"'
        if self.headers.get("If-None-Match") == tag:
            return self.reply(304, b"", headers={"ETag": tag, **left})
        self.reply(200, raw, headers={"ETag": tag, **left})

    def withdrawn(self, vid):
        """A version a test says was taken down after the launcher had looked."""
        v = self.state.versions.get(vid)
        if not v:
            return False
        if vid in self.state.control.get("gone", []):
            return True
        p = self.state.projects.get(v["project_id"], {})
        # Taken down a moment after the launcher first looked, as happens when an author pulls a bad build.
        return bool(p.get("withdrawnAfterCheck") and p["versions"][-1] == vid and vid in self.state.offered and self.state.control.get("withdrawAfterCheck", True))

    def serve_file(self, name):
        s = self.state
        c = s.control
        info = s.files.get(name)
        if not info:
            return self.reply(404, {"error": "no such file"})
        vid = next((k for k, v in s.versions.items() if v["file"]["name"] == name), None)
        if vid and self.withdrawn(vid):
            return self.reply(404, {"error": "gone"})
        code = c.get("status", {}).get(name)
        if code:
            return self.reply(int(code), {"error": "asked for"})
        with open(os.path.join(s.root, "files", name), "rb") as f:
            raw = f.read()
        if name in c.get("badHash", []):
            raw = raw[:-64] + bytes(64)
        # As Modrinth's servers do it: a range with both ends is answered, one from the end of the file is not.
        asked = self.headers.get("Range")
        tag = '"' + hashlib.sha1(raw).hexdigest() + '"'
        whole = len(raw)
        part = None
        if asked and not c.get("noRanges"):
            try:
                first, last = asked.removeprefix("bytes=").split("-")
                part = (int(first), min(int(last), whole - 1))
            except ValueError:
                return self.reply(501, {"error": "no such range"})
            raw = raw[part[0]:part[1] + 1]
        with s.lock:
            s.log.append(f"SENT {name} {len(raw)} of {whole}")
        self.send_response(206 if part else 200)
        self.send_header("Content-Type", "application/java-archive")
        self.send_header("Content-Length", str(len(raw)))
        self.send_header("ETag", tag)
        if not c.get("noRanges"):
            self.send_header("Accept-Ranges", "bytes")
        if part:
            self.send_header("Content-Range", f"bytes {part[0]}-{part[1]}/{whole}")
        self.end_headers()
        if self.command == "HEAD":
            return
        rate = c.get("slow", 0)
        chunk = 16384
        try:
            for at in range(0, len(raw), chunk):
                self.wfile.write(raw[at:at + chunk])
                if rate:
                    time.sleep(chunk / float(rate))
        except (ConnectionError, OSError):
            pass

    def modrinth_get(self, path, query, base):
        s = self.state
        if path.startswith("/version/"):
            vid = path[len("/version/"):]
            if vid not in s.versions or self.withdrawn(vid):
                return self.reply(404, {"error": "not_found"})
            return self.reply(200, mr_version(s, base, s.versions[vid]))
        if path == "/versions":
            ids = json.loads(query.get("ids", ["[]"])[0])
            return self.reply(200, [mr_version(s, base, s.versions[i]) for i in ids if i in s.versions and not self.withdrawn(i)])
        if path.startswith("/project/"):
            rest = path[len("/project/"):].split("/")
            key = rest[0] if rest[0] in s.projects else s.by_slug.get(rest[0])
            if not key or s.projects[key]["source"] != "modrinth" or key in c_gone(s):
                return self.reply(404, {"error": "not_found"})
            p = s.projects[key]
            if len(rest) > 1 and rest[1] == "version":
                rows = [mr_version(s, base, s.versions[i]) for i in p["versions"] if s.versions[i]["status"] == "listed" and not self.withdrawn(i)]
                rows.sort(key=lambda r: r["date_published"], reverse=True)
                return self.reply(200, rows)
            if len(rest) > 1 and rest[1] == "dependencies":
                return self.reply(200, {"projects": [], "versions": []})
            return self.reply(200, mr_project(base, key, p))
        if path == "/projects":
            ids = json.loads(query.get("ids", ["[]"])[0])
            return self.reply(200, [mr_project(base, i, s.projects[i]) for i in ids if i in s.projects and i not in c_gone(s)])
        if path == "/search":
            return self.search(query)
        if path.startswith("/tag/"):
            return self.reply(200, [])
        self.reply(404, {"error": "not_found"})

    def search(self, query):
        s = self.state
        text = (query.get("query", [""])[0] or "").lower()
        facets = query.get("facets", ["[]"])[0]
        offset = int(query.get("offset", ["0"])[0])
        limit = int(query.get("limit", ["20"])[0])
        ptype = "mod"
        for t in ("resourcepack", "shader", "datapack", "modpack"):
            if f"project_type:{t}" in facets:
                ptype = t
        rows = [p for p in s.projects.values() if p["source"] == "modrinth" and p["type"] == ptype and text in p["title"].lower()]
        rows.sort(key=lambda p: -p["downloads"])
        page = rows[offset:offset + limit]
        hits = [mr_hit(p, p["versions"][-1] if p["versions"] else "") for p in page]
        self.reply(200, {"hits": hits, "offset": offset, "limit": limit, "total_hits": len(rows)})

    def curseforge_get(self, path, query, base):
        s = self.state
        parts = [p for p in path.split("/") if p]
        if parts[:2] == ["mods", "search"]:
            return self.reply(200, {"data": [], "pagination": {"index": 0, "pageSize": 0, "resultCount": 0, "totalCount": 0}})
        if len(parts) >= 2 and parts[0] == "mods":
            key = f"cf:{parts[1]}"
            if key not in s.projects or key in c_gone(s):
                return self.reply(404, {"error": "not found"})
            p = s.projects[key]
            if len(parts) == 2:
                return self.reply(200, {"data": cf_mod(base, s, key, p)})
            if parts[2] == "files" and len(parts) == 3:
                rows = [cf_file(base, s.versions[i]) for i in p["versions"]]
                rows.sort(key=lambda r: r["fileDate"], reverse=True)
                return self.reply(200, {"data": rows, "pagination": {"index": 0, "pageSize": len(rows), "resultCount": len(rows), "totalCount": len(rows)}})
            if parts[2] == "files" and len(parts) >= 4:
                fid = parts[3]
                if fid not in s.versions or self.withdrawn(fid):
                    return self.reply(404, {"error": "not found"})
                if len(parts) == 5 and parts[4] == "changelog":
                    return self.reply(200, {"data": s.versions[fid].get("changelog", "")})
                return self.reply(200, {"data": cf_file(base, s.versions[fid])})
        if parts[:1] == ["categories"]:
            return self.reply(200, {"data": []})
        self.reply(404, {"error": "not found"})


def serve(fixture, port):
    state = State(os.path.join(fixture, "standin"))
    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    server.daemon_threads = True
    server.state = state
    print(f"serving on http://127.0.0.1:{server.server_address[1]}", flush=True)
    server.serve_forever()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("what", choices=["make", "serve", "favorites", "github"])
    parser.add_argument("--fixture", required=True)
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--big", type=int, default=0, help="add an instance with this many mods, fifty of them with an update")
    parser.add_argument("--long", action="store_true", help="add a NeoForge pack of over a hundred updates with long, untidy names")
    args = parser.parse_args()
    fixture = os.path.abspath(args.fixture)
    if not os.path.exists(os.path.join(fixture, ".portal-fixture")):
        sys.exit(f"{fixture} was not made by make-fixture.ps1")
    if args.what == "make":
        make(fixture, args.big, args.long)
    elif args.what == "github":
        github(fixture, args.port)
    elif args.what == "favorites":
        favorites(fixture)
    else:
        serve(fixture, args.port)


if __name__ == "__main__":
    main()
