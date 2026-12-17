# SPDX-License-Identifier: GPL-3.0-only
# Adds instances that crashed, one for each way the launcher can answer a crash, to a data folder
# made by make-fixture.ps1 and content-standin.py make (it copies the stand-in's Fabric, NeoForge and
# Forge instances, so those have to be there first).
#
#   python tools\dev\crash-fixture.py --fixture C:\temp\fx [--paste-port 8791]
#
# Every crash is written the way the game and its loaders write them: a crash report with a long real
# shaped name, a latest.log, an hs_err file for the one the JVM itself died in, and one run that left
# no report at all. Names are long on purpose; tidy names hide overlap bugs.
#
# The instance "hunt-kitchen-sink" has 300 mods with the dependencies a real Fabric pack has, for the
# search that halves them. The game is never started: a scripted run plays the game's part.

import argparse
import io
import json
import os
import random
import shutil
import time
import zipfile

NOW = int(time.time())
LAUNCHED = NOW - 2 * 3600


def write(path, text, when=None):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    if when:
        os.utime(path, (when, when))


def stamp(ts):
    return time.strftime("%Y-%m-%d_%H.%M.%S", time.localtime(ts))


def clock(ts):
    return time.strftime("%H:%M:%S", time.localtime(ts))


def copy_instance(instances, source, target, name, cfg_extra=""):
    src = os.path.join(instances, source)
    dst = os.path.join(instances, target)
    if os.path.exists(dst):
        shutil.rmtree(dst)
    shutil.copytree(src, dst, ignore=shutil.ignore_patterns("crash-reports", "logs", ".portal-hunt.json", "backups"))
    cfg = os.path.join(dst, "instance.cfg")
    lines = [l for l in open(cfg, encoding="utf-8").read().splitlines() if not l.startswith(("name=", "lastLaunchTime=", "uuid="))]
    lines.insert(3, f'name="{name}"')
    lines.append(f"lastLaunchTime={LAUNCHED * 1000}")
    write(cfg, "\n".join(lines) + "\n" + cfg_extra)
    return os.path.join(dst, "minecraft")


def crash_report(game, description, body, when=None, side="client"):
    when = when or LAUNCHED + 47
    text = ("---- Minecraft Crash Report ----\n// Shall we play a game?\n\n"
            f"Time: {time.strftime('%Y-%m-%d %H:%M:%S', time.localtime(when))}\nDescription: {description}\n\n{body}\n\n"
            "A detailed walkthrough of the error, its code path and all known details is as follows:\n"
            "---------------------------------------------------------------------------------------\n\n"
            "-- System Details --\nDetails:\n\tMinecraft Version: 1.21.1\n\tOperating System: Windows 11 (amd64) version 10.0\n"
            "\tJava Version: 21.0.7, Microsoft\n\tMemory: 1402874880 bytes (1337 MiB) / 4294967296 bytes (4096 MiB) up to 4294967296 bytes (4096 MiB)\n"
            "\tLaunched Version: 1.21.1\n\tBackend library: LWJGL version 3.3.3-snapshot\n")
    write(os.path.join(game, "crash-reports", f"crash-{stamp(when)}-{side}.txt"), text, when)


def latest_log(game, lines, when=None):
    when = when or LAUNCHED + 48
    t = LAUNCHED
    out = []
    for i, line in enumerate(lines):
        out.append(f"[{clock(t + i)}] {line}")
    write(os.path.join(game, "logs", "latest.log"), "\n".join(out) + "\n", when)


FABRIC_START = [
    "[main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.9",
    "[main/INFO]: Loading 41 mods:\n\t- fabric-api 0.107.0+1.21.1\n\t- sodium 0.6.0+mc1.21.1\n\t- iris 1.8.0+mc1.21.1",
    "[main/INFO]: SpongePowered MIXIN Subsystem Version=0.8.7 Source=union:/C:/Users/Kevin%20Walsh/AppData/Roaming/PrismLauncher/libraries/net/fabricmc/sponge-mixin/0.15.4+mixin.0.8.7/sponge-mixin-0.15.4+mixin.0.8.7.jar Service=Knot/Fabric Env=CLIENT",
    "[main/INFO]: Compatibility level set to JAVA_21",
    "[main/WARN]: Reference map 'xaeros-minimap.refmap.json' for xaerominimap.mixins.json could not be read. If this is a development environment you can ignore this message",
    "[main/INFO]: Searching for graphics cards...",
    "[main/INFO]: Found graphics adapter: AdapterInfo{vendor=AMD, description='AMD Radeon RX 6700 XT', adapterType=0x00000308, openglIcdFilePath='C:\\WINDOWS\\System32\\DriverStore\\FileRepository\\u0405921.inf_amd64_8f3a1c2b\\B405788\\amdxx64.dll', openglIcdVersion=31.0.24027.1012}",
    "[main/INFO]: Setting user: KevWalsh_2009",
]


def make(fixture, paste_port):
    instances = os.path.join(fixture, "instances")
    rng = random.Random(9)

    # ---- 1. A mixin from a mod that has a newer version: update it from the row ----
    game = copy_instance(instances, "fabric-adventure", "crash-sodium-update",
                         "Weekend Survival 1.21.1 (Iris + Sodium, do not touch the shaders folder)")
    mixin = ("org.spongepowered.asm.mixin.transformer.throwables.MixinTransformerError: An unexpected critical error was encountered\n"
             "\tat org.spongepowered.asm.mixin.transformer.MixinProcessor.applyMixins(MixinProcessor.java:392)\n"
             "Caused by: org.spongepowered.asm.mixin.throwables.MixinApplyError: Mixin [sodium-common.mixins.json:features.render.compositing.RenderTargetMixin from mod sodium] from phase [DEFAULT] in config [sodium-common.mixins.json] FAILED during APPLY\n"
             "\tat org.spongepowered.asm.mixin.transformer.MixinProcessor.handleMixinError(MixinProcessor.java:638)\n"
             "Caused by: org.spongepowered.asm.mixin.injection.throwables.InvalidInjectionException: Critical injection failure: @Inject annotation on sodium$blitToScreen could not find any targets matching 'method_1237' in net.minecraft.class_276. Using refmap sodium-common-refmap.json [PREINJECT Applicator Phase -> sodium-common.mixins.json:features.render.compositing.RenderTargetMixin from mod sodium -> Prepare Injections ->  -> handler$zza000$sodium$blitToScreen(IIZLorg/spongepowered/asm/mixin/injection/callback/CallbackInfo;)V -> Parse]")
    crash_report(game, "Initializing game", mixin)
    latest_log(game, FABRIC_START + ["[Render thread/ERROR]: Mixin apply for mod sodium failed sodium-common.mixins.json:features.render.compositing.RenderTargetMixin from mod sodium -> net.minecraft.class_276: org.spongepowered.asm.mixin.injection.throwables.InvalidInjectionException Critical injection failure"])

    # ---- 2. A mod that needs a mod that is not there: get it ----
    game = copy_instance(instances, "fabric-adventure", "crash-missing-dep",
                         "Zoomify + Distant Horizons test 1.21.1 [Fabric] - copied from Kev's pack")
    latest_log(game, FABRIC_START[:2] + [
        "[main/ERROR]: Incompatible mods found!",
        "net.fabricmc.loader.impl.FormattedException: Some of your mods are incompatible with the game or each other!",
        "A potential solution has been determined, this may resolve your problem:",
        "\t - Install yet_another_config_lib_v3, version 3.6.1 or later.",
        "More details:",
        "\t - Mod 'Zoomify' (zoomify) 2.14.0+1.21.1 requires version 3.6.1 or later of mod 'YetAnotherConfigLib' (yet_another_config_lib_v3), which is missing!",
        "\tat net.fabricmc.loader.impl.FormattedException.ofLocalized(FormattedException.java:51)",
        "\tat net.fabricmc.loader.impl.FabricLoaderImpl.load(FabricLoaderImpl.java:203)",
        "Exception in thread \"main\" java.lang.RuntimeException: Some of your mods are incompatible with the game or each other!",
    ])

    # ---- 3. A mod that needs a newer version of one that is there, newer than any known ----
    game = copy_instance(instances, "fabric-adventure", "crash-old-dep",
                         "All the Shaders 1.21.1 - Iris 1.8.8 testing (Fabric) [DO NOT UPDATE]")
    latest_log(game, FABRIC_START[:2] + [
        "[main/ERROR]: Incompatible mods found!",
        "net.fabricmc.loader.impl.FormattedException: Some of your mods are incompatible with the game or each other!",
        "A potential solution has been determined, this may resolve your problem:",
        "\t - Replace mod 'Sodium' (sodium) 0.6.0+mc1.21.1 with version 0.6.13 or later.",
        "More details:",
        "\t - Mod 'Iris Shaders' (iris) 1.8.8+mc1.21.1 requires version 0.6.13 or later of mod 'Sodium' (sodium), but only the wrong version is present: 0.6.0+mc1.21.1!",
        "Exception in thread \"main\" java.lang.RuntimeException: Some of your mods are incompatible with the game or each other!",
    ])

    # ---- 4. NeoForge, a crash inside a mod with no newer version: turn it off ----
    game = copy_instance(instances, "cozy-naptime", "crash-neoforge-inside",
                         "1.21.1 A Custom Cozy Adventure - NapTime (Farm & Charm, Create and Friends Edition) - crash test copy")
    frames = ("java.lang.NullPointerException: Cannot invoke \"net.minecraft.world.level.block.state.BlockState.getBlock()\" because \"state\" is null\n"
              "\tat TRANSFORMER/supplementaries@4.5.20/net.mehvahdjukaar.supplementaries.common.block.tiles.BookPileBlockTile.updateTileOnInventoryChanged(BookPileBlockTile.java:84) ~[supplementaries-neoforge-1.21.1-4.5.20.jar%23412!/:4.5.20] {re:classloading}\n"
              "\tat TRANSFORMER/supplementaries@4.5.20/net.mehvahdjukaar.supplementaries.common.block.tiles.ItemDisplayTile.setChanged(ItemDisplayTile.java:61) ~[supplementaries-neoforge-1.21.1-4.5.20.jar%23412!/:4.5.20] {re:classloading}\n"
              "\tat TRANSFORMER/minecraft@1.21.1/net.minecraft.world.level.chunk.LevelChunk.setBlockState(LevelChunk.java:301) ~[client-1.21.1-20240808.144430-srg.jar%23998!/:?] {re:mixin,pl:accesstransformer:B,re:classloading}\n"
              "\tat TRANSFORMER/neoforge@21.1.77/net.neoforged.neoforge.common.CommonHooks.onPlaceItemIntoWorld(CommonHooks.java:812) ~[neoforge-21.1.77-universal.jar%231003!/:?] {re:classloading}\n"
              "\tat MC-BOOTSTRAP/fml_loader@4.0.24/net.neoforged.fml.loading.targets.CommonLaunchHandler.runTarget(CommonLaunchHandler.java:136) ~[loader-4.0.24.jar%23161!/:4.0] {}")
    crash_report(game, "Ticking block entity", frames)
    latest_log(game, ["[main/INFO]: ModLauncher running: args [--username, KevWalsh_2009, --version, 1.21.1, --gameDir, C:\\Users\\Kevin Walsh\\AppData\\Roaming\\PrismLauncher\\instances\\cozy\\minecraft, --accessToken, ❄❄❄❄❄❄❄❄, --userType, msa]",
                      "[Server thread/INFO]: Preparing start region for dimension minecraft:overworld",
                      "[Render thread/INFO]: Connecting to localhost, 25565",
                      "[Server thread/ERROR]: Encountered an unexpected exception",
                      "net.minecraft.ReportedException: Ticking block entity"])

    # ---- 5. A mixin from something that is not a file ----
    game = copy_instance(instances, "fabric-adventure", "crash-not-a-file",
                         "Fabric Adventure but faster (Noisium, ModernFix and the C2ME modules off)")
    latest_log(game, FABRIC_START + [
        "[Render thread/ERROR]: Mixin apply for mod c2me_client_uncapvd failed c2me_client_uncapvd.mixins.json:MixinClientChunkCache from mod c2me_client_uncapvd -> net.minecraft.class_631: org.spongepowered.asm.mixin.transformer.throwables.InvalidMixinException @Shadow field field_16246 was not located in the target class net.minecraft.class_631",
        "[Render thread/ERROR]: Unreported exception thrown!",
        "org.spongepowered.asm.mixin.transformer.throwables.MixinTransformerError: An unexpected critical error was encountered",
    ])
    crash_report(game, "Initializing game", "org.spongepowered.asm.mixin.transformer.throwables.MixinTransformerError: An unexpected critical error was encountered\nCaused by: org.spongepowered.asm.mixin.throwables.MixinApplyError: Mixin [c2me_client_uncapvd.mixins.json:MixinClientChunkCache from mod c2me_client_uncapvd] from phase [DEFAULT] in config [c2me_client_uncapvd.mixins.json] FAILED during APPLY")

    # ---- 6. The same, with the mod that carries it installed: it is part of C2ME ----
    game = copy_instance(instances, "fabric-adventure", "crash-nested-module",
                         "Fabric Adventure but faster (Noisium, ModernFix, C2ME 0.3.0 alpha)")
    jar = io.BytesIO()
    with zipfile.ZipFile(jar, "w") as z:
        z.writestr("fabric.mod.json", json.dumps({"schemaVersion": 1, "id": "c2me", "version": "0.3.0+alpha.0.362", "name": "Concurrent Chunk Management Engine",
                                                  "description": "A Fabric mod designed to improve the chunk performance of Minecraft.", "authors": ["ishland"],
                                                  "depends": {"fabricloader": ">=0.15.0", "minecraft": "1.21.1"},
                                                  "jars": [{"file": "META-INF/jars/c2me-client-uncapvd-mc1.21.1-0.3.0+alpha.0.362.jar"}]}))
    with open(os.path.join(game, "mods", "c2me-fabric-mc1.21.1-0.3.0+alpha.0.362.jar"), "wb") as f:
        f.write(jar.getvalue())
    latest_log(game, FABRIC_START + [
        "[Render thread/ERROR]: Mixin apply for mod c2me_client_uncapvd failed c2me_client_uncapvd.mixins.json:MixinClientChunkCache from mod c2me_client_uncapvd -> net.minecraft.class_631: org.spongepowered.asm.mixin.transformer.throwables.InvalidMixinException @Shadow field field_16246 was not located in the target class net.minecraft.class_631",
    ])
    crash_report(game, "Initializing game", "Caused by: org.spongepowered.asm.mixin.throwables.MixinApplyError: Mixin [c2me_client_uncapvd.mixins.json:MixinClientChunkCache from mod c2me_client_uncapvd] from phase [DEFAULT] in config [c2me_client_uncapvd.mixins.json] FAILED during APPLY")

    # ---- 7. Out of memory, on a Forge pack held at 2 GB ----
    game = copy_instance(instances, "builders-workshop", "crash-out-of-memory",
                         "Builders Workshop 1.20.1 (Create: Above and Beyond style) - Dad's PC",
                         "OverrideMemory=true\nMinMemAlloc=512\nMaxMemAlloc=2048\n")
    crash_report(game, "Exception in server tick loop",
                 "java.lang.OutOfMemoryError: Java heap space\n\tat java.base/java.util.Arrays.copyOf(Arrays.java:3537)\n"
                 "\tat TRANSFORMER/minecraft@1.20.1/net.minecraft.world.level.chunk.storage.RegionFile.write(RegionFile.java:244)", side="server")
    latest_log(game, ["[main/INFO]: ModLauncher running: args [--username, KevWalsh_2009, --version, forge-47.3.0]",
                      "[Server thread/INFO]: Preparing spawn area: 84%", "[Server thread/WARN]: Can't keep up! Is the server overloaded? Running 9132ms or 182 ticks behind",
                      "[Server thread/ERROR]: Encountered an unexpected exception", "java.lang.OutOfMemoryError: Java heap space"])

    # ---- 8. Built for a newer Java than it was started with ----
    java_dir = os.path.join(fixture, "java")
    write(os.path.join(java_dir, "java-runtime-delta", "release"), 'IMPLEMENTOR="Microsoft"\nJAVA_VERSION="21.0.7"\nJAVA_VERSION_DATE="2025-04-15"\nOS_ARCH="amd64"\nOS_NAME="Windows"\n')
    write(os.path.join(java_dir, "java-runtime-delta", "bin", "javaw.exe"), "")
    old_java = os.path.join(java_dir, "jdk-17.0.12+7", "bin", "javaw.exe").replace("\\", "/")
    write(os.path.join(java_dir, "jdk-17.0.12+7", "release"), 'IMPLEMENTOR="Eclipse Adoptium"\nJAVA_VERSION="17.0.12"\n')
    write(old_java, "")
    game = copy_instance(instances, "fabric-adventure", "crash-wrong-java",
                         "Fresh Fabric 1.21.1 on the old Java 17 install (school laptop)",
                         f"OverrideJavaLocation=true\nAutomaticJava=false\nJavaPath={old_java}\n")
    latest_log(game, [
        "[main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.9",
        "Error: LinkageError occurred while loading main class net.fabricmc.loader.impl.launch.knot.KnotClient",
        "\tjava.lang.UnsupportedClassVersionError: net/minecraft/client/main/Main has been compiled by a more recent version of the Java Runtime (class file version 65.0), this version of the Java Runtime only recognizes class file versions up to 61.0",
    ])

    # ---- 9. The JVM itself died in the graphics driver: hs_err, no report ----
    game = copy_instance(instances, "builders-workshop", "crash-driver-hserr",
                         "MC Eternal 2 - 1.20.1 (AMD laptop, shaders off)")
    write(os.path.join(game, f"hs_err_pid{20000 + rng.randint(0, 9999)}.log"),
          "#\n# A fatal error has been detected by the Java Runtime Environment:\n#\n#  EXCEPTION_ACCESS_VIOLATION (0xc0000005) at pc=0x00007ffb2c41a2b3, pid=21844, tid=19560\n#\n"
          "# JRE version: OpenJDK Runtime Environment Microsoft-9889606 (17.0.12+7) (build 17.0.12+7-LTS)\n"
          "# Java VM: OpenJDK 64-Bit Server VM Microsoft-9889606 (17.0.12+7-LTS, mixed mode, tiered, compressed oops, compressed class ptrs, g1 gc, windows-amd64)\n"
          "# Problematic frame:\n# C  [atio6axx.dll+0x1a2b3c]\n#\n"
          "# If you would like to submit a bug report, please visit:\n#   https://github.com/microsoft/openjdk/issues\n#\n\n"
          "---------------  S U M M A R Y ------------\n\nCommand Line: -Xms512m -Xmx6144m -Duser.home=C:\\Users\\Kevin Walsh net.minecraftforge.bootstrap.ForgeBootstrap\n",
          LAUNCHED + 52)
    latest_log(game, ["[main/INFO]: ModLauncher running: args [--username, KevWalsh_2009, --version, forge-47.3.0]",
                      "[Render thread/INFO]: Backend library: LWJGL version 3.3.1 build 7",
                      "[Render thread/INFO]: Reloading ResourceManager: vanilla, mod_resources"])

    # ---- 10. A log that ends in an exception and no report at all ----
    game = copy_instance(instances, "builders-workshop", "crash-no-report",
                         "Homestead - A Cozy Survival Experience 1.20.1 (server copy for the boys)")
    latest_log(game, ["[main/INFO]: ModLauncher running: args [--username, KevWalsh_2009, --version, forge-47.3.0]",
                      "[main/INFO]: Loading tweak class name net.minecraftforge.fml.common.launcher.FMLTweaker",
                      "[Worker-Main-4/ERROR]: Registry 'minecraft:block' was frozen while 3 entries were still waiting",
                      "Exception in thread \"main\" java.lang.IllegalStateException: Failed to load registries due to above errors",
                      "\tat net.minecraftforge.registries.GameData.lambda$loadRegistries$4(GameData.java:395)"])

    # ---- 11. A shared pack you joined ----
    game = copy_instance(instances, "fabric-adventure", "crash-shared-member",
                         "KelpForest's SMP pack (shared) - season 3")
    write(os.path.join(instances, "crash-shared-member", "shared-instance.json"),
          json.dumps({"id": "FixtureShare02", "role": "member", "appliedVersion": 7, "configSpec": "all", "lastChangeLog": ["Updated Lithium", "Added Bobby"],
                      "lastChangeVersion": 7, "managedFiles": [], "optionalFiles": [], "disabledOptional": [], "sharedServers": []}, indent=1))
    crash_report(game, "Initializing game", "Caused by: org.spongepowered.asm.mixin.throwables.MixinApplyError: Mixin [lithium.mixins.json:world.chunk_access.ChunkHolderMixin from mod lithium] from phase [DEFAULT] in config [lithium.mixins.json] FAILED during APPLY")
    latest_log(game, FABRIC_START + ["[Render thread/ERROR]: Mixin apply for mod lithium failed lithium.mixins.json:world.chunk_access.ChunkHolderMixin from mod lithium -> net.minecraft.class_3193"])

    # ---- 12. 300 mods, a crash that names nothing: the search ----
    make_kitchen_sink(instances, rng)

    # The fixture's logs go to the stand-in on 127.0.0.1, never to the real service.
    cfg = os.path.join(fixture, "portallauncher.cfg")
    lines = [l for l in open(cfg, encoding="utf-8").read().splitlines() if not l.startswith(("PastebinType=", "PastebinCustomAPIBase="))]
    lines += ["PastebinType=3", f"PastebinCustomAPIBase=http://127.0.0.1:{paste_port}"]
    write(cfg, "\n".join(lines) + "\n")


LIBS = [
    ("fabric-api", "Fabric API", "0.107.0+1.21.1", []),
    ("fabric-language-kotlin", "Fabric Language Kotlin", "1.12.3+kotlin.2.0.21", []),
    ("cloth-config", "Cloth Config API", "15.0.140", ["fabric-api"]),
    ("architectury", "Architectury API", "13.0.8", ["fabric-api"]),
    ("yet_another_config_lib_v3", "YetAnotherConfigLib", "3.6.1+1.21-fabric", ["fabric-api"]),
    ("owo", "oωo (owo-lib)", "0.12.15.4+1.21", ["fabric-api"]),
    ("geckolib", "GeckoLib 4", "4.7.1", ["fabric-api"]),
    ("resourcefullib", "Resourceful Lib", "3.0.11", ["fabric-api"]),
    ("balm", "Balm (Fabric Edition)", "21.0.29+fabric-1.21.1", ["fabric-api"]),
    ("trinkets", "Trinkets", "3.10.0", ["fabric-api", "cardinal-components-base"]),
    ("cardinal-components-base", "Cardinal Components API", "6.1.1", ["fabric-api", "trinkets"]),
    ("puzzleslib", "Puzzles Lib [Fabric & Forge]", "21.1.23", ["fabric-api"]),
    ("forgeconfigapiport", "Forge Config API Port", "21.1.3", ["fabric-api"]),
    ("lithostitched", "lithostitched", "1.4.4", []),
    ("create", "Create Fabric", "0.5.1-j-build.1631+mc1.20.1", ["fabric-api", "forgeconfigapiport"]),
]
REAL_NAMES = [
    "Sodium", "Lithium", "Iris Shaders", "Indium", "Continuity", "Entity Culling", "ImmediatelyFast", "FerriteCore", "ModernFix", "Krypton",
    "Distant Horizons", "Noisium", "Particle Rain", "Falling Leaves", "Visuality", "Wavey Capes", "3D Skin Layers", "Not Enough Animations",
    "Xaero's Minimap", "Xaero's World Map", "Jade", "Jade Addons (Fabric)", "Mod Menu", "Roughly Enough Items (REI)", "EMI", "AppleSkin",
    "Mouse Tweaks", "Inventory Profiles Next", "Shulker Box Tooltip", "Chat Heads", "Zoomify", "Dynamic FPS", "Sound Physics Remastered",
    "AmbientSounds 6", "Presence Footsteps", "Farmer's Delight Refabricated", "Supplementaries", "Amendments", "Moonlight Lib",
    "Let's Do: Vinery", "Let's Do: Bakery", "Let's Do: Candlelight", "Let's Do: Meadow", "Let's Do: Brewery", "Let's Do: Herbal Brews",
    "Create: Steam 'n' Rails", "Create Crafts & Additions", "Create Deco", "Create: Copies & Cats", "Create: Enchantment Industry",
    "YUNG's Better Mineshafts", "YUNG's Better Dungeons", "YUNG's Better Strongholds", "YUNG's Better Desert Temples", "YUNG's Extras",
    "Towns and Towers", "Dungeons and Taverns", "Explorify", "Terralith", "Tectonic", "Incendium", "Nullscape", "Biomes O' Plenty",
    "Regions Unexplored", "Oh The Biomes We've Gone", "Waystones", "Traveler's Backpack", "Sophisticated Backpacks (Unofficial Fabric)",
    "Storage Drawers", "Tom's Simple Storage Mod", "Macaw's Bridges", "Macaw's Doors", "Macaw's Fences and Walls", "Macaw's Lights and Lamps",
    "Macaw's Paintings", "Macaw's Roofs", "Macaw's Windows", "Handcrafted", "Chipped", "Rechiseled", "Comforts", "Universal Graves",
    "Lootr", "Better Archeology", "Friends&Foes", "Naturalist", "Alex's Mobs (Fabric port)", "Snow! Real Magic!", "Serene Seasons",
    "Bountiful", "Spell Engine", "Wizards (RPG Series)", "Paladins & Priests (RPG Series)", "Archers (RPG Series)", "Better Combat",
    "Combat Roll", "Simply Swords", "Artifacts", "Relics", "Spice of Fabric", "Croptopia", "Expanded Delight", "Nature's Compass",
    "Explorer's Compass", "Collective", "Clumps", "Paginated Advancements", "Better Advancements", "Controlling", "Searchables",
    "Fast IP Ping", "No Chat Reports", "Debugify", "BadOptimizations", "More Culling", "Language Reload", "Remove Reloading Screen",
    "Model Gap Fix", "Exordium", "Cull Leaves", "Enhanced Block Entities", "Status Effect Bars", "Durability Tooltip", "Legendary Tooltips",
    "Iceberg", "Item Highlighter", "Better Ping Display", "Puzzle", "Bobby", "Lambda Better Grass", "LambDynamicLights", "Polytone",
    "Fabric Seasons", "Fabric Seasons: Extras", "Climate Rivers", "William Wythers' Overhauled Overworld", "Ecologics", "Deeper and Darker",
    "Galosphere", "Spelunkery", "Hybrid Aquatic", "Fish of Thieves", "Aquaculture 2", "Fishing Real", "Tide", "Fabric Waystones Compat",
    "Better End", "Better Nether", "BCLib", "Wraith Waystones", "Trade Cycling", "Villager Names", "Easy Villagers", "Easy Piglins",
    "Leaves Be Gone", "FallingTree", "Veinminer", "Carry On", "Pick Up Notifier", "Inventory Sorting", "Trinkets Compat for Artifacts",
    "Accessories Compat Layer", "Simple Voice Chat", "Voice Chat Interaction", "Emotecraft", "Skin Shuffle", "Cosmetica",
]


def mod_jar(mod_id, name, version, depends):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as z:
        deps = {"fabricloader": ">=0.15.0", "minecraft": "~1.21"}
        for d in depends:
            deps[d] = "*"
        z.writestr("fabric.mod.json", json.dumps({"schemaVersion": 1, "id": mod_id, "version": version, "name": name,
                                                  "description": f"{name} for Fabric.", "authors": ["someone"], "depends": deps}, indent=1))
        z.writestr("META-INF/MANIFEST.MF", "Manifest-Version: 1.0\n\n")
    return buf.getvalue()


def slug(name):
    out = "".join(c.lower() if c.isalnum() else "-" for c in name)
    while "--" in out:
        out = out.replace("--", "-")
    return out.strip("-")


def make_kitchen_sink(instances, rng):
    iid = "hunt-kitchen-sink"
    root = os.path.join(instances, iid)
    if os.path.exists(root):
        shutil.rmtree(root)
    write(os.path.join(root, "instance.cfg"),
          f'[General]\nConfigVersion=1.3\nInstanceType=OneSix\nname="Better Than Vanilla+ 1.21.1 - 300 mods (kitchen sink, Fabric) [season 4]"\niconKey=grass\n'
          f"lastLaunchTime={LAUNCHED * 1000}\ntotalTimePlayed=611200\nOverrideMemory=true\nMaxMemAlloc=8192\n")
    write(os.path.join(root, "mmc-pack.json"), json.dumps({"formatVersion": 1, "components": [
        {"cachedName": "Minecraft", "cachedVersion": "1.21.1", "important": True, "uid": "net.minecraft", "version": "1.21.1"},
        {"cachedName": "Fabric Loader", "cachedVersion": "0.16.9", "uid": "net.fabricmc.fabric-loader", "version": "0.16.9"}]}, indent=1) + "\n")
    game = os.path.join(root, "minecraft")
    mods = os.path.join(game, "mods")
    os.makedirs(mods, exist_ok=True)
    made = []
    for mod_id, name, version, deps in LIBS:
        made.append((mod_id, name, version, deps))
    names = list(REAL_NAMES)
    serial = 0
    while len(made) < 300:
        base = names[serial % len(names)]
        name = base if serial < len(names) else f"{base} Addon {serial // len(names) + 1}"
        serial += 1
        mod_id = slug(name).replace("-", "_")[:40]
        if any(m[0] == mod_id for m in made):
            continue
        deps = []
        if rng.random() < 0.82:
            deps.append("fabric-api")
        if rng.random() < 0.28:
            deps.append("cloth-config")
        if rng.random() < 0.10:
            deps.append("architectury")
        if rng.random() < 0.05:
            deps.append("owo")
        if rng.random() < 0.06:
            deps.append("geckolib")
        if rng.random() < 0.05:
            deps.append("fabric-language-kotlin")
        if name.startswith("Create") and name != "Create Fabric":
            deps.append("create")
        if name.startswith("Let's Do"):
            deps.append("architectury")
        if "RPG Series" in name or name in ("Better Combat", "Combat Roll"):
            deps += ["trinkets", "owo"]
        version = f"{rng.randint(0, 6)}.{rng.randint(0, 20)}.{rng.randint(0, 12)}+1.21.1"
        made.append((mod_id, name, version, sorted(set(deps))))
    for mod_id, name, version, deps in made:
        file_name = f"{slug(name)}-fabric-{version}.jar"
        with open(os.path.join(mods, file_name), "wb") as f:
            f.write(mod_jar(mod_id, name, version, deps))
    # A crash that names no mod: the renderer fell over on a null it was handed.
    crash_report(game, "Rendering overlay",
                 "java.lang.NullPointerException: Cannot invoke \"net.minecraft.class_1087.method_4709()\" because \"model\" is null\n"
                 "\tat net.minecraft.class_776.method_3353(class_776.java:84)\n\tat net.minecraft.class_4184.method_19296(class_4184.java:207)\n"
                 "\tat net.minecraft.class_310.method_1523(class_310.java:1302)\n\tat net.minecraft.client.main.Main.main(Main.java:265)")
    latest_log(game, ["[main/INFO]: Loading Minecraft 1.21.1 with Fabric Loader 0.16.9", "[main/INFO]: Loading 300 mods:",
                      "[Render thread/INFO]: Backend library: LWJGL version 3.3.3-snapshot",
                      "[Render thread/INFO]: Reloading ResourceManager: vanilla, fabric, moonlight:merged_pack",
                      "[Render thread/ERROR]: Reported exception thrown!", "net.minecraft.class_148: Rendering overlay"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--fixture", required=True)
    parser.add_argument("--paste-port", type=int, default=8791)
    args = parser.parse_args()
    if not os.path.exists(os.path.join(args.fixture, ".portal-fixture")):
        raise SystemExit(f"{args.fixture} was not made by make-fixture.ps1")
    make(args.fixture, args.paste_port)
    print("crash fixture ready")
