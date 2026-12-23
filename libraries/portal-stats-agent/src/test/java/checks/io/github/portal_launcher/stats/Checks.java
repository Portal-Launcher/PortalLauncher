// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.stats;

import java.io.BufferedReader;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.net.InetAddress;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.TimeUnit;

/**
 * The checks of the stats agent that need no Minecraft: the name table, places, the file, the folder, the schedule,
 * and whole visits to servers by the stand-in game (src/test/java/game), with the jar attached as a real agent in a
 * JVM of its own. Run with -Dchecks.agent=<jar> -Dchecks.game=<stand-in jar> [-Dchecks.java=<java>]. Ends with
 * "CHECKS OK" and exit code 0, or the failures and exit code 1.
 */
public final class Checks {
    private static int passed, failed;

    public static void main(String[] args) throws Exception {
        table();
        places();
        record();
        disk();
        schedule();
        if (System.getProperty("checks.game") != null) {
            visits();
            oldVisits();
            startup();
        }
        System.out.println(passed + " passed, " + failed + " failed");
        System.out.println(failed == 0 ? "CHECKS OK" : "CHECKS FAILED");
        System.exit(failed == 0 ? 0 : 1);
    }

    static void check(boolean ok, String what) {
        if (ok) {
            passed++;
        } else {
            failed++;
            System.out.println("FAILED: " + what);
        }
    }

    static void same(Object got, Object want, String what) {
        check(want == null ? got == null : want.equals(got), what + ": got " + got + ", want " + want);
    }

    // The name table

    static final String[][] NEEDED = {
        { "mc.instance" }, { "mc.player" }, { "mc.connection" }, { "mc.isLocalServer", "mc.hasSingleplayerServer" },
        { "mc.currentServer" }, { "server.isRealm", "mc.isConnectedToRealms" }, { "server.ip" }, { "mc.user" },
        { "user.uuid", "user.profileId" }, { "listener.connection", "common.connection" }, { "connection.remote" },
        { "player.stats" }, { "counter.stats" }, { "criteria.name" }, { "listener.advancements" }, { "advancements.progress" },
        { "holder.id", "advancement.id" }, { "progress.isDone" }, { "progress.criteria" }, { "criterion.obtained" },
        { "command.new" }, { "action.requestStats" }, { "listener.send", "common.send" },
    };

    /** What takes the place of some of those in older games: before 1.13, before 1.12 and before 1.8.5. */
    static boolean without(String version, String[] need) {
        String key = need[0];
        return before(version, "1.13") && (key.equals("counter.stats") || key.equals("criteria.name"))
            || before(version, "1.12") && (key.equals("listener.advancements") || key.startsWith("advancements.") || key.equals("holder.id")
                || key.startsWith("progress.") || key.startsWith("criterion."))
            || before(version, "1.8.5") && key.equals("server.isRealm");
    }

    static final String[] NEEDED_BEFORE_1_13 = { "counter.oldStats", "stat.id", "statValue.get" };
    static final String[] NEEDED_IN_1_7_10 = { "item.registry", "registry.byId", "registry.name" };

    static List<String> versions() throws Exception {
        List<String> out = new ArrayList<>();
        BufferedReader r = new BufferedReader(new InputStreamReader(table("names.txt"), StandardCharsets.UTF_8));
        for (String l; (l = r.readLine()) != null;) {
            if (l.startsWith("v "))
                out.add(l.substring(2));
        }
        r.close();
        return out;
    }

    /** Whether release {@code a} came before {@code b}. */
    static boolean before(String a, String b) {
        String[] x = a.split("\\."), y = b.split("\\.");
        for (int i = 0; i < Math.max(x.length, y.length); i++) {
            int p = i < x.length ? Integer.parseInt(x[i]) : 0, q = i < y.length ? Integer.parseInt(y[i]) : 0;
            if (p != q)
                return p < q;
        }
        return false;
    }

    static InputStream table(String name) {
        return Checks.class.getResourceAsStream("/portal-stats/" + name);
    }

    static final List<String> NO_FORGE = Arrays.asList("1.8.1", "1.8.2", "1.8.3", "1.8.4", "1.8.5", "1.8.6", "1.8.7", "1.9.1", "1.9.3", "1.10.1");

    static void table() throws Exception {
        List<String> versions = versions();
        for (String v : new String[] { "1.7.10", "1.8", "1.8.9", "1.9.4", "1.10.2", "1.11.2", "1.12.2", "1.13.2", "1.14", "1.14.4", "1.15.2", "1.16.5",
                 "1.17.1", "1.18.2", "1.19.2", "1.20.1", "1.21.1", "26.1" })
            check(versions.contains(v), "the table has " + v + ": " + versions);
        for (String v : versions) {
            Names n = Names.read(table("names.txt"), v);
            check(n != null && v.equals(n.version), v + " reads");
            if (n == null)
                continue;
            boolean obfuscated = !n.className(Game.MINECRAFT, Names.OBF).equals(Game.MINECRAFT) || before(v, "1.14");
            if (before(v, "1.13")) {
                for (String k : NEEDED_BEFORE_1_13)
                    check(n.has(k), v + " has " + k);
            }
            if (before(v, "1.14"))
                check(n.has("mc.addTask"), v + " has mc.addTask");
            for (String k : NEEDED_IN_1_7_10)
                check(n.has(k) == v.equals("1.7.10"), v + ": " + k + " in 1.7.10 alone");
            for (String[] need : NEEDED) {
                if (without(v, need))
                    continue;
                String key = null;
                for (String k : need) {
                    if (key == null && n.has(k))
                        key = k;
                }
                check(key != null, v + " has " + Arrays.toString(need));
                if (key == null)
                    continue;
                Names.Member m = n.member(key);
                // every naming the version runs with has the member and every class in its descriptor
                int[] namings = obfuscated ? before(v, "1.14") ? new int[] { Names.OBF } : new int[] { Names.OBF, Names.INTERMEDIARY, Names.MOJANG } : new int[] { Names.OBF, Names.MOJANG };
                for (int naming : namings) {
                    check(m.name(naming) != null, v + " " + key + " has a name in naming " + naming);
                    check(n.className(m.owner, naming) != null && n.descriptor(m.desc, naming) != null,
                        v + " " + key + " has its classes in naming " + naming);
                }
            }
        }
        // the releases Forge was never made for: no SRG names, and no Forge that would want them
        // Forge runs with SRG member names up to 1.20.4 (from 1.20.5 on, Mojang's): before 1.17 the old func_ and field_ ones
        for (String v : versions) {
            if (before(v, "1.20.5") && !NO_FORGE.contains(v)) {
                Names n = Names.read(table("names.txt"), v);
                for (String[] need : NEEDED) {
                    for (String k : need) {
                        if (!n.has(k) || n.member(k).name(Names.OBF).equals("<init>"))
                            continue;
                        String s = n.member(k).name(Names.SRG);
                        boolean old = before(v, "1.17");
                        if (n.member(k).kind == 'g') { // an enum's constants keep their names
                            same(s, n.member(k).name(Names.MOJANG), v + " " + k + " SRG name");
                            continue;
                        }
                        check(s != null && (old ? s.matches("(func|field)_\\d+_[a-zA-Z]+_?") : s.matches("[mf]_\\d+_")), v + " " + k + " SRG name: " + s);
                    }
                }
            }
        }
        // A few names, read off Mojang's and Fabric's and Forge's files by hand
        Names n = Names.read(table("names.txt"), "1.20.1");
        same(n.className(Game.MINECRAFT, Names.OBF), "enn", "1.20.1 Minecraft, obfuscated");
        same(n.className(Game.MINECRAFT, Names.INTERMEDIARY), "net/minecraft/class_310", "1.20.1 Minecraft, intermediary");
        same(n.member("mc.instance").name(Names.SRG), "m_91087_", "1.20.1 getInstance, SRG");
        same(n.member("mc.instance").name(Names.INTERMEDIARY), "method_1551", "1.20.1 getInstance, intermediary");
        same(n.className(Game.MINECRAFT, Names.SRG), null, "1.20.1 Forge runs with Mojang's class names");
        same(n.descriptor("(Lnet/minecraft/network/protocol/Packet;)V", Names.INTERMEDIARY), "(Lnet/minecraft/class_2596;)V",
            "1.20.1 descriptor in intermediary");
        Names old = Names.read(table("names.txt"), "1.16.5");
        same(old.className("net/minecraft/client/player/LocalPlayer", Names.SRG), "net/minecraft/client/entity/player/ClientPlayerEntity",
            "1.16.5 Forge's own class name");
        Names u = Names.read(table("names.txt"), "26.1");
        same(u.className(Game.MINECRAFT, Names.OBF), Game.MINECRAFT, "26.1 is not obfuscated");
        same(u.className(Game.MINECRAFT, Names.INTERMEDIARY), null, "26.1 has no intermediary");
        Names oldest = Names.read(table("names.txt"), "1.7.10");
        same(oldest.className(Game.MINECRAFT, Names.OBF), "bao", "1.7.10 Minecraft, obfuscated");
        same(oldest.className("net/minecraft/client/player/LocalPlayer", Names.SRG), "net/minecraft/client/entity/EntityClientPlayerMP",
            "1.7.10 has a class of its own for a player on a server");
        same(oldest.member("player.stats").name(Names.OBF), "m", "1.7.10 the player's statistics, obfuscated");
        same(Names.read(table("names.txt"), "1.7.9"), null, "a version before the table");
        same(Names.read(table("names.txt"), "99.1"), null, "a version after it");
        same(Names.read(null, "1.20.1"), null, "no table");
    }

    // Where a connection goes

    static void places() throws Exception {
        same(Place.normal("Play.Example.COM."), "play.example.com:25565", "a name with a dot at the end");
        same(Place.normal(" play.example.com:25566 "), "play.example.com:25566", "a name with a port");
        same(Place.normal("[2001:db8::1]:25566"), "[2001:db8::1]:25566", "IPv6 with a port");
        same(Place.normal("2001:db8::1"), "[2001:db8::1]:25565", "bare IPv6");
        same(Place.normal("example.com:99999"), null, "a port that is not one");
        same(Place.normal(""), null, "nothing");
        check(Place.isPublicName("mc.hypixel.net"), "a public name");
        check(!Place.isPublicName("1.2.3.4"), "an address is not a name");
        check(!Place.isPublicName("localhost"), "localhost");
        check(!Place.isPublicName("myserver"), "a name without a dot");
        check(!Place.isPublicName("box.lan") && !Place.isPublicName("nas.local") && !Place.isPublicName("pc.home.arpa"), "local names");
        InetAddress pub = InetAddress.getByName("93.184.216.34");
        check(Place.isPublicAddress(pub), "a public address");
        for (String a : new String[] { "10.1.2.3", "172.16.0.1", "192.168.1.5", "127.0.0.1", "169.254.1.1", "100.64.0.1", "0.0.0.0", "::1",
            "fe80::1", "fd00::1", "192.0.2.1", "::ffff:192.168.1.1" })
            check(!Place.isPublicAddress(InetAddress.getByName(a)), a + " is not public");
        check(Place.isPublicAddress(InetAddress.getByName("2606:4700::1111")), "a public IPv6 address");

        Place p = Place.server("Play.Example.com", pub);
        same(p.host, "play.example.com", "the host of a public server");
        same(p.id, Place.hash("server play.example.com:25565"), "the id is the hash of the address as written");
        check(p.id.matches("[0-9a-f]{24}"), "the id fits the launcher's file name");
        same(Place.server("play.example.com:25565", pub).id, p.id, "the default port written or not is the same server");
        check(!Place.server("play.example.com:25566", pub).id.equals(p.id), "another port is another server");
        same(Place.server("play.example.com", InetAddress.getByName("192.168.1.10")).host, null,
            "a public name that leads to a local address has no host");
        same(Place.server("93.184.216.34", pub).host, null, "an address is never a host");
        check(Place.server("192.168.1.10:25565", InetAddress.getByName("192.168.1.10")) != null, "a server on the local network is kept, unnamed");
        same(Place.server("localhost", InetAddress.getByName("127.0.0.1")), null, "a connection to this PC is not kept");
        same(Place.server("127.0.0.1:50123", InetAddress.getByName("127.0.0.1")), null, "a Portal friend's world is not kept");
        same(Place.server(null, pub), null, "no address");
        check(!Place.realm(1).id.equals(Place.realm(2).id), "two Realms");
    }

    // The file

    static void record() {
        Record r = new Record("server", "069a79f4-44e9-4726-a5be-fca90e38aaf5", "play.example.com", 1790000000000L);
        check(r.stat("minecraft.mined:minecraft.stone", 12), "a block");
        check(r.stat("minecraft.custom:minecraft.play_time", 72000), "a custom statistic");
        check(r.stat("minecraft.custom:create.wrench_uses", 3), "a mod's statistic");
        check(r.stat("somemod.things:somemod.a/b.c", 1), "a mod's category, a path with a dot and a slash");
        check(!r.stat("nodots:here", 1) && !r.stat("minecraft.mined", 1) && !r.stat(null, 1) && !r.stat("a.b:c.d:e.f", 1), "names that are not");
        r.advancement("minecraft:story/root", 1767261600000L);
        r.advancement("minecraft:recipes/misc/torch", 1767261600000L);
        r.advancement("minecraft:story/mine_stone", 0);
        same(r.json(true), "{\"v\":1,\"kind\":\"server\",\"uuid\":\"069a79f4-44e9-4726-a5be-fca90e38aaf5\",\"host\":\"play.example.com\","
            + "\"at\":1790000000000,\"stats\":{\"minecraft:custom\":{\"create:wrench_uses\":3,\"minecraft:play_time\":72000},"
            + "\"minecraft:mined\":{\"minecraft:stone\":12},\"somemod:things\":{\"somemod:a/b.c\":1}},"
            + "\"advancements\":{\"minecraft:story/root\":1767261600000}}", "the file");
        check(!r.json(false).contains("\"at\""), "the text compared leaves the time out");

        Record big = new Record("server", "u", null, 1);
        for (int i = 0; i < Record.STATS_AT_MOST + 10; i++)
            big.stat("minecraft.mined:minecraft.b" + i, i);
        same(big.statCount, Record.STATS_AT_MOST, "statistics are kept to the launcher's limit");
        for (int i = 1; i <= Record.ADVANCEMENTS_AT_MOST + 5; i++)
            big.advancement("m:a" + i, i);
        String text = big.json(true);
        check(!text.contains("\"m:a5\":") && text.contains("\"m:a6\":6") && text.contains("\"m:a2005\":2005"),
            "the newest advancements are the ones kept");
        check(!text.contains("\"host\""), "no host, no host field");
        StringBuilder sb = new StringBuilder();
        Record.string(sb, "a\"b\\c\nd\u0001");
        same(sb.toString(), "\"a\\\"b\\\\c\\u000ad\\u0001\"", "text is escaped");
        same(Record.id("minecraft.stone"), "minecraft:stone", "an id");
        same(Record.id("stone"), null, "not an id");
    }

    // The folder

    static void disk() throws Exception {
        File dir = Files.createTempDirectory("portal-stats-disk").toFile();
        Disk d = new Disk(new File(dir, ".portal/stats"));
        d.write("server-abc.json", "{\"v\":1}");
        same(new String(Files.readAllBytes(new File(d.dir, "server-abc.json").toPath()), StandardCharsets.UTF_8), "{\"v\":1}", "written whole");
        d.write("server-abc.json", "{\"v\":2}");
        same(new String(Files.readAllBytes(new File(d.dir, "server-abc.json").toPath()), StandardCharsets.UTF_8), "{\"v\":2}", "replaced whole");
        same(Arrays.asList(d.dir.list()).contains(".server-abc.json.tmp"), false, "no temporary file left");
        d.asked("0123abcd", 1000);
        d.asked("ffff", 2000);
        Disk again = new Disk(d.dir);
        again.readState();
        same(again.lastAsked("0123abcd"), 1000L, "when a server was asked, read back");
        same(again.lastAsked("ffff"), 2000L, "and another");
        same(again.lastAsked("nope"), 0L, "a server never asked");
        // A file nobody can replace just now: a folder with something in it stands in its place.
        File busy = new File(d.dir, "server-busy.json");
        File inside = new File(busy, "x");
        check(inside.mkdirs(), "a file that is in the way");
        check(!d.keep("server-busy.json", "{\"v\":1}") && !d.keep("server-busy.json", "{\"v\":2}"), "a busy file waits and stops nothing");
        check(d.keep("server-free.json", "{}") == false && new File(d.dir, "server-free.json").isFile(), "the others are written meanwhile");
        check(inside.delete() && busy.delete() && d.again(), "and is written once it can be");
        same(new String(Files.readAllBytes(busy.toPath()), StandardCharsets.UTF_8), "{\"v\":2}", "with its newest text");
        File state = new File(d.dir, Disk.STATE);
        check(state.delete() && new File(state, "x").mkdirs(), "a state that cannot be written");
        boolean refused = false;
        try {
            d.asked("ffff", 3000);
        } catch (java.io.IOException e) {
            refused = true;
        }
        check(refused && d.lastAsked("ffff") == 2000L, "an ask that cannot be written down did not happen");
        check(new File(state, "x").delete() && state.delete(), "the state is free again");
        Files.write(new File(d.dir, Disk.STATE).toPath(), "garbage\n0123 notanumber\n".getBytes(StandardCharsets.UTF_8));
        again.readState();
        same(again.lastAsked("0123"), 0L, "a state that cannot be read is no state");
        for (int i = 0; i < 2000; i++)
            d.log("off: line " + i);
        long size = new File(d.dir, Disk.LOG).length();
        check(size <= Disk.LOG_AT_MOST && size > 0, "the log stays small: " + size);
        String log = new String(Files.readAllBytes(new File(d.dir, Disk.LOG).toPath()), StandardCharsets.UTF_8);
        check(log.endsWith("off: line 1999\n"), "the newest line is kept");
    }

    // The schedule

    static void schedule() throws Exception {
        Watch w = new Watch(null, StatsAgent.Options.parse(""));
        long now = 1_800_000_000_000L;
        for (int i = 0; i < 200; i++) {
            long first = w.firstAsk(0, now);
            check(first >= now + 45_000 && first <= now + 90_000, "first ask 45 to 90 s in: " + (first - now));
            long back = w.firstAsk(now - 10 * 60_000, now);
            check(back >= now + 20 * 60_000 && back <= now + 20 * 60_000 + 45_000,
                "asked 10 minutes ago: the next once 30 have passed since: " + (back - now));
            long justNow = w.firstAsk(now - 30 * 60_000 + 1000, now);
            check(justNow >= now + 45_000 && justNow <= now + 90_000, "asked almost 30 minutes ago: 45 to 90 s in: " + (justNow - now));
            long later = w.firstAsk(now - 31 * 60_000, now);
            check(later <= now + 90_000, "asked 31 minutes ago: asked again on joining");
        }
        same(Watch.dashed("069A79F444E94726A5BEFCA90E38AAF5"), "069a79f4-44e9-4726-a5be-fca90e38aaf5", "a player id");
        same(Watch.dashed("069a79f4-44e9-4726-a5be-fca90e38aaf5"), "069a79f4-44e9-4726-a5be-fca90e38aaf5", "a dashed one");
        same(Watch.dashed("nope"), null, "not a player id");
        same(Watch.startedWith("net.minecraft.client.main.Main --username A --server play.example.com --port 25566 --width 854"),
            "play.example.com:25566", "the server a game was started with");
        same(Watch.startedWith("net.minecraft.client.main.Main --server play.example.com"), "play.example.com", "with no port");
        same(Watch.startedWith("net.minecraft.client.main.Main --username A"), null, "started with none");
        same(Watch.startedWith("net.minecraft.client.main.Main --server --port 1"), null, "an empty one");
        same(Watch.startedWith(null), null, "a JVM that does not say");
        same(Watch.versionId("{\n  \"id\": \"1.21.4\",\n  \"name\": \"1.21.4\"}"), "1.21.4", "the version of version.json");
        same(Watch.versionId("{\"id\": \"1.14 / 5dac5567e13e46bdb0c1d90aa8d8b3f7\", \"name\": \"1.14\"}"), "1.14", "1.14 writes its build behind it");
        StatsAgent.Options o = StatsAgent.Options.parse("requests=off,dir=/tmp/x,quick");
        check(!o.requests && o.quick && o.dir != null && !o.off, "options");
        check(StatsAgent.Options.parse(null).requests && StatsAgent.Options.parse("what=ever").requests, "no options, unknown options");
        check(o.fail == null && "game".equals(StatsAgent.Options.parse("fail=game").fail)
            && "watch".equals(StatsAgent.Options.parse("fail=watch").fail) && StatsAgent.Options.parse("fail=other").fail == null,
            "a failure on purpose, only when asked for by name");
        check(Watch.modLauncher("cpw.mods.modlauncher.TransformingClassLoader", Names.SRG, Names.SRG)
            && Watch.modLauncher("cpw.mods.cl.ModuleClassLoader", Names.MOJANG, Names.MOJANG)
            && Watch.modLauncher("jdk.internal.loader.ClassLoaders$AppClassLoader", Names.MOJANG, Names.SRG)
            && !Watch.modLauncher("jdk.internal.loader.ClassLoaders$AppClassLoader", Names.OBF, Names.OBF)
            && !Watch.modLauncher("net.fabricmc.loader.impl.launch.knot.KnotClassLoader", Names.INTERMEDIARY, Names.INTERMEDIARY)
            && !Watch.modLauncher("jdk.internal.loader.ClassLoaders$AppClassLoader", Names.MOJANG, Names.MOJANG)
            && !Watch.modLauncher(null, Names.OBF, Names.OBF), "Forge and NeoForge are told from the others");
        String list = "# a comment\nvanilla 1.21.4 played\nforge 1.20.1 played\nfabric 1.20 like 1.20.1\n";
        check(played(list, "vanilla", "1.21.4") && played(list, "forge", "1.20.1") && played(list, "fabric", "1.20")
            && !played(list, "forge", "1.21.4") && !played(list, "vanilla", "1.21") && !played(list, null, "1.20.1")
            && !played(list, "#", "a") && !Watch.played(null, "vanilla", "1.21.4"), "only a loader and version that is on the list");
        List<String> known = versions();
        BufferedReader r = new BufferedReader(new InputStreamReader(table("played.txt"), StandardCharsets.UTF_8));
        List<String> played = new ArrayList<>(), like = new ArrayList<>();
        for (String l; (l = r.readLine()) != null;) {
            if (l.startsWith("#"))
                continue;
            String[] x = l.split(" ");
            check(x.length == 3 && x[2].equals("played") || x.length == 4 && x[2].equals("like"), "a line of played.txt: " + l);
            check(Arrays.asList("vanilla", "fabric", "quilt", "forge", "neoforge").contains(x[0]) && known.contains(x[1]),
                "played.txt names a loader and a version of the table: " + l);
            (x.length == 3 ? played : like).add(x[0] + " " + x[1]);
            if (x.length == 4)
                like.set(like.size() - 1, x[0] + " " + x[3]);
        }
        r.close();
        check(!played.isEmpty() && played.containsAll(like), "every \"like\" leans on a version that was played with that loader");
        same(Watch.trailingNumber("stat.mineBlock.1"), 1, "a block's number");
        same(Watch.trailingNumber("stat.useItem.4096"), 4096, "an item's");
        same(Watch.trailingNumber("stat.mineBlock.minecraft.stone"), -1, "a name is no number");
        same(Watch.trailingNumber("stat.killEntity.1"), -1, "nor is a mob");
        same(Watch.trailingNumber("stat.jump"), -1, "nor a plain count");
        StatsAgent.Options told = StatsAgent.Options.parse("mc=1.12.2,loader=forge");
        check("1.12.2".equals(told.mc) && "forge".equals(told.loader) && !told.any && told.first == 0 && !told.time, "what the launcher says about the game");
    }

    static boolean played(String list, String loader, String version) throws Exception {
        return Watch.played(new java.io.ByteArrayInputStream(list.getBytes(StandardCharsets.UTF_8)), loader, version);
    }

    // Visits by the stand-in game

    static final class Run {
        String report = "", output = "", log, state;
        int exit;
        File stats;
        List<String> files = new ArrayList<>();

        String file(String name) throws Exception {
            File f = new File(stats, name);
            return f.isFile() ? new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8) : null;
        }
    }

    static Run run(String version, String agentOptions, String... props) throws Exception {
        return runGame(version, "checks.game", agentOptions, props);
    }

    /** @param version what the game's version.json says; null for a game that has none (before 1.14) */
    static Run runGame(String version, String gameJar, String agentOptions, String... props) throws Exception {
        return runGame(version, gameJar, agentOptions, new String[0], props);
    }

    /** @param words what the launcher adds to the game's command line */
    static Run runGame(String version, String gameJar, String agentOptions, String[] words, String[] props) throws Exception {
        File root = Files.createTempDirectory("portal-stats-visit").toFile();
        File versionDir = new File(root, "version");
        versionDir.mkdirs();
        if (version != null)
            Files.write(new File(versionDir, "version.json").toPath(), ("{\"id\": \"" + version + "\", \"stable\": true}").getBytes(StandardCharsets.UTF_8));
        File game = new File(root, "game");
        game.mkdirs();
        String java = System.getProperty("checks.java", new File(System.getProperty("java.home"), "bin/java").getPath());
        List<String> cmd = new ArrayList<>(Arrays.asList(java));
        for (String p : props)
            cmd.add("-D" + p);
        cmd.add("-javaagent:" + System.getProperty("checks.agent") + "=quick" + (agentOptions.isEmpty() ? "" : "," + agentOptions));
        cmd.addAll(Arrays.asList("-cp", versionDir + File.pathSeparator + System.getProperty(gameJar), "net.minecraft.client.main.Main",
            game.getPath(), new File(root, "report.txt").getPath()));
        cmd.addAll(Arrays.asList(words));
        Process p = new ProcessBuilder(cmd).directory(game).redirectErrorStream(true).start(); // a launcher starts the game in its folder
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        InputStream in = p.getInputStream();
        byte[] buf = new byte[4096];
        for (int n; (n = in.read(buf)) > 0;)
            out.write(buf, 0, n);
        Run r = new Run();
        r.exit = p.waitFor(60, TimeUnit.SECONDS) ? p.exitValue() : -1;
        r.output = out.toString("UTF-8");
        File report = new File(root, "report.txt");
        r.report = report.isFile() ? new String(Files.readAllBytes(report.toPath()), StandardCharsets.UTF_8).trim() : "";
        r.stats = new File(game, ".portal/stats");
        String[] names = r.stats.list();
        if (names != null)
            r.files.addAll(Arrays.asList(names));
        r.log = r.file(Disk.LOG);
        r.state = r.file(Disk.STATE);
        return r;
    }

    /**
     * How much later a JVM is ready with the agent than without: the most the agent can add to a game's start. Also
     * with the agent told "off" (its premain returns at once), which is what any -javaagent costs the JVM, so the part
     * that is the agent's own is plain.
     */
    static void startup() throws Exception {
        String jvm = System.getProperty("checks.java", new File(System.getProperty("java.home"), "bin/java").getPath());
        String agent = System.getProperty("checks.agent");
        String[][] ways = { {}, { "-javaagent:" + agent + "=off" }, { "-javaagent:" + agent } };
        List<List<Long>> times = new ArrayList<>();
        for (int w = 0; w < ways.length; w++)
            times.add(new ArrayList<Long>());
        for (int i = 0; i < 25; i++) {
            for (int k = 0; k < ways.length; k++) {
                int w = (i + k) % ways.length; // taken in turn, so no way gets the warmer disk
                List<String> cmd = new ArrayList<>(Arrays.asList(jvm, "-Xshare:auto"));
                cmd.addAll(Arrays.asList(ways[w]));
                cmd.addAll(Arrays.asList("-cp", System.getProperty("checks.game"), "net.minecraft.client.main.Main", "--exit"));
                long t = System.nanoTime();
                Process p = new ProcessBuilder(cmd).redirectErrorStream(true).start();
                while (p.getInputStream().read() >= 0) {
                    // drained
                }
                p.waitFor();
                times.get(w).add(System.nanoTime() - t);
            }
        }
        long[] median = new long[ways.length];
        for (int w = 0; w < ways.length; w++) {
            java.util.Collections.sort(times.get(w));
            median[w] = times.get(w).get(times.get(w).size() / 2) / 1000;
        }
        System.out.println("startup: JVM to main and out, median of 25: " + median[0] + " us without an agent, " + median[1]
            + " us with any agent (" + (median[1] - median[0]) + " us, the JVM's), " + median[2] + " us with this one ("
            + (median[2] - median[1]) + " us more, its own)");
        // GitHub's machines are shared, and a busy one takes several times as long for either: there only a start that is
        // slow beyond any such doubt fails, and the times printed above are what to read.
        int slack = System.getenv("CI") != null ? 10 : 1;
        check(median[2] - median[1] < 10_000L * slack, "the agent's own part of a start is under " + 10 * slack + " ms");
        check(median[2] - median[0] < 50_000L * slack, "the agent adds under " + 50 * slack + " ms to a start, the JVM's part with it");
    }

    static void visits() throws Exception {
        String id = Place.hash("server play.example.com:25565");
        String name = "server-" + id + ".json";

        Run r = run("26.1", "");
        System.out.println("visit: " + r.report);
        same(r.exit, 0, "the game ends as it would");
        same(r.output, "", "the agent says nothing in the game's output");
        check(r.report.contains("requests=2 "), "asked twice: on joining, and on joining again after 30 (quick: 1.8 s)");
        check(r.report.contains("screenRequests=1 "), "the player asked once with the Statistics screen");
        check(r.report.contains("offThread=0 ") && r.report.contains("taskThrew=0 "), "sent on the game's thread, nothing thrown at it");
        same(r.log, null, "nothing went wrong");
        check(r.state != null && r.state.contains(id + " "), "when the server was asked is kept");
        List<String> servers = new ArrayList<>();
        for (String f : r.files) {
            if (f.endsWith(".json"))
                servers.add(f);
        }
        same(servers, Arrays.asList(name), "one file, for the public server: none for the friend's world or the local network's");
        String text = r.file(name);
        check(text != null && text.startsWith("{\"v\":1,\"kind\":\"server\",\"uuid\":\"069a79f4-44e9-4726-a5be-fca90e38aaf5\",\"host\":\"play.example.com\",\"at\":"),
            "the file's head: " + text);
        check(text != null && text.contains("\"stats\":{\"minecraft:custom\":{\"create:wrench_uses\":3,\"minecraft:jump\":21},\"minecraft:mined\":{\"minecraft:stone\":12}}"),
            "the server's numbers, as the last answer had them: " + text);
        check(text != null && text.contains("\"minecraft:story/root\":1767261600000") && text.contains("\"minecraft:story/mine_stone\":1767348000000")
            && !text.contains("recipes/"), "the advancements done, the one done last too, no recipes: " + text);

        Run quiet = run("26.1", "requests=off");
        System.out.println("requests off: " + quiet.report);
        check(quiet.report.contains("requests=0 "), "requests off: nothing is ever sent");
        String q = quiet.file(name);
        check(q != null && q.contains("\"minecraft:jump\":7"), "requests off: the answer to the player's own Statistics screen is kept: " + q);

        Run unknown = run("9.9", "");
        same(unknown.exit, 0, "an unknown version: the game ends as it would");
        check(unknown.report.contains("requests=0 ") && unknown.report.contains("tasks=0 "), "an unknown version: the agent does nothing at all");
        check(unknown.log != null && unknown.log.contains("off: Minecraft 9.9 is not one the agent knows"), "and says so in its log: " + unknown.log);
        same(unknown.output, "", "and nothing in the game's output");

        Run unplayed = run("26.1", "loader=nobodys"); // no such loader, so never on the list
        same(unplayed.exit, 0, "a loader and version that was not played: the game ends as it would");
        check(unplayed.report.contains("requests=0 ") && unplayed.report.contains("tasks=0 "), "a loader and version that was not played: nothing at all");
        check(unplayed.log != null && unplayed.log.contains("off: nobodys 26.1 is not one the agent was played with"),
            "and says so in its log: " + unplayed.log);

        Run broken = run("26.1", "", "fake.throw=true");
        System.out.println("throwing game: " + broken.report);
        same(broken.exit, 0, "a game that throws at the agent ends as it would");
        check(broken.report.contains("taskThrew=0 ") && broken.report.contains("requests=0 "), "the agent's task caught it and the agent stopped before asking");
        check(broken.log != null && broken.log.contains("off: copying: java.lang.IllegalStateException: a game that throws"),
            "one line in the log: " + broken.log);
        same(broken.output, "", "nothing in the game's output");

        Run big = run("26.1", "", "fake.big=true");
        System.out.println("a player of years (3000 statistics, 1000 advancements): " + big.report);
        String b = big.file(name);
        check(b != null && b.contains("\"minecraft:block_2999\":") && b.contains("\"somemod:quest_999\":"), "every statistic and advancement");
    }

    /** A game like 1.7.10 under Forge: no version.json, "Client thread", blocks and items by number, no advancements. */
    static void oldVisits() throws Exception {
        String name = "server-" + Place.hash("server play.example.com:25565") + ".json";
        String other = "server-" + Place.hash("server other.example.com:25565") + ".json";
        Run r = runGame(null, "checks.oldgame", "any,mc=1.7.10");
        System.out.println("old visit: " + r.report + " " + r.log);
        same(r.exit, 0, "1.7.10: the game ends as it would");
        same(r.output, "", "1.7.10: nothing in the game's output");
        same(r.log, null, "1.7.10: nothing went wrong");
        check(r.report.contains("requests=2 ") && r.report.contains("offThread=0 ") && r.report.contains("taskThrew=0"),
            "1.7.10: each server asked once, on the game's thread: " + r.report);
        String a = r.file(name), b = r.file(other);
        String head = "\"flat\":{\"achievement.openInventory\":1,\"stat.jump\":7,\"stat.killEntity.CaveSpider\":2,";
        check(a != null && a.contains(head + "\"stat.mineBlock.minecraft.stone\":12,\"stat.mineBlock.thaumcraft.blockCustomOre\":3}"),
            "1.7.10: numbers become the names this server has for them, one without a name is left out: " + a);
        check(b != null && b.contains(head + "\"stat.mineBlock.ic2.blockOreCopper\":5,\"stat.mineBlock.minecraft.stone\":12}"),
            "1.7.10: the same number is another item on another server: " + b);
        check(a != null && !a.contains("the_pc_s_own") && b != null && !b.contains("the_pc_s_own"),
            "1.7.10: never by the numbers this PC has outside a server");

        // Started right onto a server the game has no entry for it, and before 1.19 never loads the class of one.
        String[] onto = { "--server", "play.example.com", "--port", "25565" };
        Run direct = runGame(null, "checks.oldgame", "any,mc=1.7.10", onto, new String[0]);
        System.out.println("started onto a server: " + direct.report + " " + direct.log);
        // (from Java 16 on the stand-in may not ask, and says "?")
        check(direct.report.contains(" entryLoaded=") && !direct.report.contains("entryLoaded=true"), "started onto a server: neither the game nor the agent loads the entry's class: " + direct.report);
        check(direct.report.contains("requests=1 ") && direct.report.contains("taskThrew=0"), "started onto a server: asked once: " + direct.report);
        String d = direct.file(name);
        check(d != null && d.contains(head), "started onto a server: its numbers are kept: " + d);
        same(direct.log, null, "started onto a server: nothing went wrong");

        // Forge's own version.json, and a Forge that comes to its own classes later than to the game's
        Run named = runGame("1.7.10-Forge10.13.4.1614-1.7.10", "checks.oldgame", "any,mc=1.7.10", "fake.late=true");
        check(named.log == null && named.file(name) != null, "Forge's name for its version, and Forge late: " + named.log + " " + named.files);

        Run untold = runGame(null, "checks.oldgame", "any");
        check(untold.log != null && untold.log.contains("does not say which version") && untold.report.contains("requests=0 "),
            "a game that does not say its version, with a launcher that does not either: nothing at all: " + untold.log);
        Run unplayed = runGame(null, "checks.oldgame", "mc=1.7.10,loader=vanilla");
        check(unplayed.log != null && unplayed.log.contains("off: forge 1.7.10 is not one") || unplayed.report.contains("requests=2 "),
            "the game's own loader decides, not what was said: " + unplayed.log);
    }
}
