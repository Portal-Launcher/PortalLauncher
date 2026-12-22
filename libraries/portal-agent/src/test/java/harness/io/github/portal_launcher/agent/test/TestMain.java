// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.test;

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Optional;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.stream.Stream;

/**
 * Runs every test of the agent: the unit checks and the fake game matrix on each Java runtime the
 * launcher has, plus the class loading benchmark. No window is ever created and Minecraft is never
 * started. Paths come from system properties set by build.cmd.
 */
public final class TestMain {
    private static final String VANILLA_MAIN = "net.minecraft.client.main.Main";
    private static final String KNOT = "net.fabricmc.loader.impl.launch.knot.KnotClient";
    private static final long WAIT = 60_000;

    private static final List<String> FULL_TIMELINE =
            Arrays.asList("jvm-start", "main-class", "loader-ready", "window-create", "first-frame", "title-screen");

    private final String agentJar = path("portal.agent.jar");
    private final String asmJar = path("portal.asm.jar");
    private final String gameDir = path("portal.game.dir");
    private final String badGameDir = path("portal.work.dir") + File.separator + "bad-game";
    private final String launcherDir = path("portal.launcher.dir");
    private final String moduleDir = path("portal.module.dir");
    private final String modularRunnerDir = path("portal.modrunner.dir");
    private final String unitDir = path("portal.unit.dir");
    private final String otherJar = path("portal.other.jar");
    private final String bridgeDir = path("portal.work.dir") + File.separator + "bridge";

    private final List<String> failures = new ArrayList<String>();
    private int passed;

    private interface Case {
        void run(Jdk jdk) throws Exception;
    }

    public static void main(String[] args) throws Exception {
        Thread watchdog = new Thread("test-watchdog") {
            @Override
            public void run() {
                try {
                    Thread.sleep(20 * 60 * 1000L);
                } catch (InterruptedException e) {
                    return;
                }
                System.out.println("FAIL the whole run took more than 20 minutes");
                Runtime.getRuntime().halt(3);
            }
        };
        watchdog.setDaemon(true);
        watchdog.start();

        int code = 1;
        TestMain tests = new TestMain();
        try {
            code = tests.runAll();
        } finally {
            for (Game game : Game.LIVE) {
                game.process.destroyForcibly();
            }
        }
        System.exit(code);
    }

    private static String path(String property) {
        String value = System.getProperty(property);
        if (value == null) {
            throw new IllegalStateException("system property " + property + " is not set, run build.cmd");
        }
        return value;
    }

    private int runAll() throws Exception {
        List<Jdk> jdks = Jdk.discover();
        System.out.println("runtimes: " + jdks);
        if (jdks.size() < 2) {
            System.out.println("FAIL need at least two Java runtimes (oldest and newest), found " + jdks.size());
            return 1;
        }
        prepareWork();

        for (final Jdk jdk : jdks) {
            System.out.println();
            System.out.println("=== " + jdk + " ===");
            run(jdk, "unit checks", this::unitChecks);
            run(jdk, "vanilla: full timeline", this::vanillaTimeline);
            run(jdk, "vanilla: no agent argument means timeline on, bridge in temp", this::defaultOptions);
            run(jdk, "vanilla: timeline=off does nothing at all", this::timelineOff);
            run(jdk, "players: detection hooks without timeline or meter", this::playersEnabled);
            run(jdk, "lwjgl 2: Display.create and Display.update", this::lwjgl2);
            run(jdk, "frame meter: one line a second, every swap counted", this::frameMeterLines);
            run(jdk, "frame meter: without the timeline", this::frameMeterWithoutTimeline);
            run(jdk, "frame meter: lwjgl 2 Display.update", this::frameMeterLwjgl2);
            run(jdk, "frame meter: a stall shows as a second with 0 frames", this::frameMeterStall);
            run(jdk, "frame meter: bad path is one warning, the game runs", this::frameMeterBadPath);
            run(jdk, "frame meter: with the gate and a mod loader", this::frameMeterWithGate);
            run(jdk, "frame meter: not asked for means no file and no extra hooks", this::frameMeterOff);
            for (final String main : new String[] {KNOT, "org.quiltmc.loader.impl.launch.knot.KnotClient",
                "cpw.mods.bootstraplauncher.BootstrapLauncher", "net.minecraft.launchwrapper.Launch"}) {
                run(jdk, "loader main " + main, j -> loaderMain(j, main));
            }
            run(jdk, "mod loader: mixin-style rewrite before the agent, game loader with null parent", this::mixinAndNullParent);
            run(jdk, "gate: holds, then go releases", this::gateRelease);
            run(jdk, "gate: go before the game is ready", this::gateEarlyRelease);
            run(jdk, "gate: timeout continues", this::gateTimeoutContinue);
            run(jdk, "gate: timeout exits", this::gateTimeoutExit);
            run(jdk, "gate: abort while held", this::gateAbortWhileHeld);
            run(jdk, "gate: abort while still loading", this::gateAbortWhileLoading);
            run(jdk, "gate: nobody listening ends the game", this::gateRefused);
            run(jdk, "gate: launcher killed while held ends the game", this::gateLauncherKilled);
            run(jdk, "gate: bad options leave the game alone", this::gateBadOptions);
            run(jdk, "gate: without timeline only gate lines", this::gateWithoutTimeline);
            run(jdk, "gate: bridge unreachable from the loader, game still runs", this::bridgeUnreachable);
            if (jdk.major >= 9) {
                run(jdk, "gate and timeline: GLFW in a named module", j -> namedModule(j, false));
                run(jdk, "gate and timeline: named module with hand-wired reads", j -> namedModule(j, true));
            }
            run(jdk, "transformer failure: original bytes, one warning, game runs", this::transformerFailure);
            run(jdk, "other agent before and after", this::otherAgent);
            run(jdk, "agent loaded twice", this::doubleAgent);
        }

        System.out.println();
        System.out.println("=== class loading overhead ===");
        for (final Jdk jdk : jdks) {
            run(jdk, "overhead", this::overhead);
        }

        System.out.println();
        System.out.println(passed + " passed, " + failures.size() + " failed");
        for (String failure : failures) {
            System.out.println("  FAILED " + failure);
        }
        return failures.isEmpty() ? 0 : 1;
    }

    private void run(Jdk jdk, String name, Case test) {
        long start = System.nanoTime();
        try {
            test.run(jdk);
            passed++;
            System.out.printf("ok     %-70s %5d ms%n", name, (System.nanoTime() - start) / 1_000_000);
        } catch (Throwable t) {
            failures.add(jdk.name + ": " + name);
            System.out.println("FAIL   " + name + " on " + jdk);
            System.out.println("       " + String.valueOf(t.getMessage()).replace("\n", "\n       "));
            if (!(t instanceof AssertionError)) {
                t.printStackTrace(System.out);
            }
        }
    }

    // ---- setup ----

    /** A copy of the fake game whose GLFW claims to be class file version 99, for the failure test. */
    private void prepareWork() throws IOException {
        Path source = Paths.get(gameDir);
        Path target = Paths.get(badGameDir);
        if (Files.exists(target)) {
            try (Stream<Path> walk = Files.walk(target)) {
                walk.sorted(Collections.reverseOrder()).forEach(p -> p.toFile().delete());
            }
        }
        try (Stream<Path> walk = Files.walk(source)) {
            for (Path file : (Iterable<Path>) walk::iterator) {
                Path copy = target.resolve(source.relativize(file));
                if (Files.isDirectory(file)) {
                    Files.createDirectories(copy);
                } else {
                    Files.copy(file, copy, StandardCopyOption.REPLACE_EXISTING);
                }
            }
        }
        Path glfw = target.resolve("org").resolve("lwjgl").resolve("glfw").resolve("GLFW.class");
        byte[] bytes = Files.readAllBytes(glfw);
        bytes[6] = 0;
        bytes[7] = 99;
        Files.write(glfw, bytes);
        Files.createDirectories(Paths.get(bridgeDir));
    }

    private Game.Builder game(Jdk jdk) {
        return new Game.Builder(jdk);
    }

    private String options(String more) {
        return (more.isEmpty() ? "" : more + ",") + "bridgeDir=" + bridgeDir;
    }

    // ---- unit checks, on this runtime ----

    private void unitChecks(Jdk jdk) throws Exception {
        Game game = game(jdk).cp(agentJar, asmJar, unitDir).prop("unit.game.dir", gameDir)
                .main("io.github.portal_launcher.agent.unit.UnitMain").start();
        int code = game.exitCode(WAIT);
        List<String> fails = new ArrayList<String>();
        for (String line : game.out) {
            if (line.startsWith("FAIL")) {
                fails.add(line);
            }
        }
        expect(code == 0 && fails.isEmpty(), "unit checks failed:\n" + String.join("\n", fails) + "\n" + game.dump());
        expect(game.has(" passed, 0 failed"), "no unit summary\n" + game.dump());
    }

    // ---- timeline ----

    private void vanillaTimeline(Jdk jdk) throws Exception {
        Game game = game(jdk).agent(agentJar, options("timeline=on")).cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.events().equals(FULL_TIMELINE), "events " + game.events() + "\n" + game.dump());
        assertMarkerFormat(game);
        assertNondecreasing(game);
        expect(game.has("GAME hooks=[portal$frame, portal$windowCreate]"), "hooks\n" + game.dump());
        expect(game.has("GAME bridge-on-bootstrap=true"), "bridge\n" + game.dump());
        expect(game.has("GAME first-swap") && game.has("GAME done"), "game did not finish\n" + game.dump());
        expect(game.warnings().isEmpty(), "warnings\n" + game.dump());
        // the markers sit between the game's own lines in the order things happen
        List<String> out = game.out;
        expect(out.indexOf(markerLine(game, "window-create")) < out.indexOf("GAME window-created"),
                "window-create comes before the window\n" + game.dump());
    }

    private void defaultOptions(Jdk jdk) throws Exception {
        Game game = game(jdk).agent(agentJar, null).cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.events().equals(FULL_TIMELINE), "events " + game.events() + "\n" + game.dump());
        String tmp = System.getProperty("java.io.tmpdir");
        try (Stream<Path> files = Files.list(Paths.get(tmp))) {
            expect(files.anyMatch(p -> p.getFileName().toString().matches("portal-bridge-[0-9a-f]{12}\\.jar")),
                    "no bridge jar in " + tmp);
        }
    }

    private void timelineOff(Jdk jdk) throws Exception {
        Game game = game(jdk).agent(agentJar, "timeline=off").cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.markers().isEmpty(), "markers\n" + game.dump());
        expect(game.warnings().isEmpty() && game.err.stream().noneMatch(l -> l.contains("[portal]")), "stderr\n" + game.dump());
        expect(game.has("GAME hooks=[]"), "GLFW was changed\n" + game.dump());
        expect(game.has("GAME bridge-on-bootstrap=false"), "bridge was installed\n" + game.dump());
        expect(game.has("GAME done"), "game did not finish\n" + game.dump());
    }

    private void lwjgl2(Jdk jdk) throws Exception {
        Game game = game(jdk).agent(agentJar, options("")).prop("fake.api", "lwjgl2").cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.events().equals(FULL_TIMELINE), "events " + game.events() + "\n" + game.dump());
        expect(game.has("GAME hooks=[portal$frame, portal$windowCreate]") && game.has("GAME first-update"),
                "Display hooks\n" + game.dump());
    }

    private void loaderMain(Jdk jdk, String main) throws Exception {
        Game game = game(jdk).agent(agentJar, options("")).prop("fake.game.dir", gameDir)
                .cp(launcherDir, asmJar).main(main).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.events().equals(FULL_TIMELINE), "events " + game.events() + "\n" + game.dump());
        // the app loader defines net.minecraft.client.EarlyProbe while the mod loader runs: not loader-ready
        List<String> out = game.out;
        int main1 = out.indexOf(markerLine(game, "main-class"));
        int probe = out.indexOf("GAME early-probe");
        int ready = out.indexOf(markerLine(game, "loader-ready"));
        expect(main1 < probe && probe < ready, "order main-class, probe, loader-ready: " + main1 + " " + probe + " " + ready
                + "\n" + game.dump());
        expect(game.has("GAME main loader=GameLoader"), "game loader\n" + game.dump());
    }

    private void mixinAndNullParent(Jdk jdk) throws Exception {
        Game game = game(jdk).agent(agentJar, options("")).prop("fake.game.dir", gameDir).prop("fake.parent", "null")
                .prop("fake.mixin", "true").cp(launcherDir, asmJar).main(KNOT).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.events().equals(FULL_TIMELINE), "events " + game.events() + "\n" + game.dump());
        expect(game.has("GAME mixin=yes"), "the earlier rewrite was lost\n" + game.dump());
        expect(game.has("GAME hooks=[portal$frame, portal$windowCreate]"), "hooks\n" + game.dump());
        expect(game.warnings().isEmpty(), "warnings\n" + game.dump());
    }

    // ---- frame meter ----

    private static final Pattern FRAMES_HEADER = Pattern.compile("# portal-frames 1 jvm-start-epoch-ms=(\\d+)");
    private static final Pattern FRAMES_LINE = Pattern.compile("(\\d+) (\\d+) (\\d+\\.\\d\\d) (\\d+\\.\\d\\d) (\\d+\\.\\d\\d)");

    private Path framesFile(String name) throws IOException {
        Path dir = Paths.get(bridgeDir).resolveSibling("frames");
        Files.createDirectories(dir);
        Path file = dir.resolve(name);
        Files.deleteIfExists(file);
        return file;
    }

    /** Reads and checks a frames file, returns its data lines as {millis, frames, p50, p99, max}. */
    private static List<double[]> readFrames(Path file, Game game) throws IOException {
        expect(Files.isRegularFile(file), "no frames file " + file + "\n" + game.dump());
        List<String> lines = Files.readAllLines(file, StandardCharsets.ISO_8859_1);
        expect(!lines.isEmpty() && FRAMES_HEADER.matcher(lines.get(0)).matches(), "header " + lines + "\n" + game.dump());
        Matcher header = FRAMES_HEADER.matcher(lines.get(0));
        header.matches();
        long start = Long.parseLong(header.group(1));
        expect(Math.abs(System.currentTimeMillis() - start) < 10 * 60 * 1000L, "jvm start looks wrong: " + start);
        List<double[]> rows = new ArrayList<double[]>();
        double lastMillis = -1;
        for (String line : lines.subList(1, lines.size())) {
            if (line.startsWith("# marker ")) {
                expect(line.matches("# marker [a-z-]+ \\d+"), "bad marker comment '" + line + "'");
                continue;
            }
            if (line.startsWith("# gc ") || line.startsWith("# world ")) {
                expect(line.matches("# gc \\d+ \\d+ \\d+ \\d+") || line.matches("# world \\d+"), "bad comment '" + line + "'");
                continue;
            }
            Matcher m = FRAMES_LINE.matcher(line);
            expect(m.matches(), "bad frames line '" + line + "'");
            double[] row = {Double.parseDouble(m.group(1)), Double.parseDouble(m.group(2)), Double.parseDouble(m.group(3)),
                Double.parseDouble(m.group(4)), Double.parseDouble(m.group(5))};
            expect(row[0] >= lastMillis, "time went backwards in '" + line + "'");
            expect(row[2] <= row[3] && row[3] <= row[4], "p50 <= p99 <= max does not hold in '" + line + "'");
            lastMillis = row[0];
            rows.add(row);
        }
        return rows;
    }

    private static double sumFrames(List<double[]> rows) {
        double total = 0;
        for (double[] row : rows) {
            total += row[1];
        }
        return total;
    }

    private void frameMeterLines(Jdk jdk) throws Exception {
        Path file = framesFile("lines.txt");
        // 5 ms between swaps for about 3.5 seconds: a few hundred swaps in each of three full seconds
        Game game = game(jdk).agent(agentJar, options("frames=" + file)).prop("fake.frames", "600")
                .prop("fake.swapSleepMillis", "5").cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.events().equals(FULL_TIMELINE), "events " + game.events() + "\n" + game.dump());
        expect(game.warnings().isEmpty(), "warnings\n" + game.dump());
        List<double[]> rows = readFrames(file, game);
        expect(rows.size() >= 2, "expected at least two lines, got " + rows.size() + "\n" + game.dump());
        // every swap is in exactly one line, the last (shorter) line is the one written at exit
        expect(sumFrames(rows) == 600, "frames add up to " + sumFrames(rows) + ", not 600\n" + rows.size() + " lines");
        double[] first = rows.get(0);
        expect(first[1] >= 20 && first[1] <= 220, "frames in the first second: " + first[1]);
        // the pacing is a sleep of 5 ms, so the typical gap is 5 ms and a little more, never under 4
        expect(first[2] >= 4.0 && first[2] <= 30.0, "p50 of the first second: " + first[2]);
        expect(first[0] >= 500 && first[0] <= 60000, "first line time: " + first[0]);
        // the markers are still there and in order
        assertMarkerFormat(game);
        assertNondecreasing(game);
        // and the file carries the same markers as comment lines, in the same order, with the same numbers
        List<String> inFile = new ArrayList<String>();
        for (String line : Files.readAllLines(file, StandardCharsets.ISO_8859_1)) {
            if (line.startsWith("# marker ")) {
                inFile.add("[portal] " + line.substring("# marker ".length()));
            }
        }
        expect(inFile.equals(game.markers()), "markers in the file " + inFile + " differ from stdout " + game.markers());
    }

    private void frameMeterWithoutTimeline(Jdk jdk) throws Exception {
        Path file = framesFile("no-timeline.txt");
        Game game = game(jdk).agent(agentJar, options("timeline=off,frames=" + file)).prop("fake.frames", "300")
                .prop("fake.swapSleepMillis", "4").cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.markers().isEmpty(), "markers\n" + game.dump());
        expect(game.warnings().isEmpty(), "warnings\n" + game.dump());
        expect(sumFrames(readFrames(file, game)) == 300, "frame count");
        expect(game.has("GAME done"), "game did not finish\n" + game.dump());
    }

    private void frameMeterLwjgl2(Jdk jdk) throws Exception {
        Path file = framesFile("lwjgl2.txt");
        Game game = game(jdk).agent(agentJar, options("frames=" + file)).prop("fake.api", "lwjgl2").prop("fake.frames", "250")
                .prop("fake.swapSleepMillis", "4").cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.warnings().isEmpty(), "warnings\n" + game.dump());
        expect(sumFrames(readFrames(file, game)) == 250, "Display.update calls were not all counted\n" + game.dump());
    }

    /** The game stops swapping for a while (a loading screen that does not draw): those seconds read 0 frames. */
    private void frameMeterStall(Jdk jdk) throws Exception {
        Path file = framesFile("stall.txt");
        Game game = game(jdk).agent(agentJar, options("frames=" + file)).prop("fake.frames", "3").prop("fake.swapSleepMillis", "2600")
                .cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        List<double[]> rows = readFrames(file, game);
        boolean empty = false;
        for (double[] row : rows) {
            if (row[1] == 0) {
                empty = true;
                expect(row[2] == 0 && row[3] == 0 && row[4] == 0, "an empty second must have zero gaps");
            }
        }
        expect(empty, "no second with 0 frames in " + rows.size() + " lines\n" + game.dump());
        expect(sumFrames(rows) == 3, "frames add up to " + sumFrames(rows));
        // the long gaps are what the maximum is for
        double biggest = 0;
        for (double[] row : rows) {
            biggest = Math.max(biggest, row[4]);
        }
        expect(biggest >= 2500, "the 2.6 second gap did not show in any max: " + biggest);
    }

    private void frameMeterBadPath(Jdk jdk) throws Exception {
        Path missing = framesFile("x").resolveSibling("no-such-folder").resolve("frames.txt");
        Game game = game(jdk).agent(agentJar, options("frames=" + missing)).prop("fake.frames", "5").cp(gameDir)
                .main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.warnings().size() == 1 && game.warnings().get(0).contains("frame meter is off"),
                "expected exactly one warning\n" + game.dump());
        expect(!Files.exists(missing), "a file appeared");
        expect(game.events().equals(FULL_TIMELINE), "the timeline is affected: " + game.events() + "\n" + game.dump());
        expect(game.has("GAME done"), "game did not finish\n" + game.dump());
        // the path of a folder is just as unusable
        Game second = game(jdk).agent(agentJar, options("frames=" + missing.getParent().getParent())).prop("fake.frames", "5")
                .cp(gameDir).main(VANILLA_MAIN).start();
        expect(second.exitCode(WAIT) == 0, "exit code\n" + second.dump());
        expect(second.warnings().size() == 1, "expected exactly one warning\n" + second.dump());
        expect(second.has("GAME done"), "game did not finish\n" + second.dump());
    }

    private void frameMeterWithGate(Jdk jdk) throws Exception {
        Path file = framesFile("gate.txt");
        try (FakeLauncher launcher = new FakeLauncher()) {
            Game game = game(jdk).agent(agentJar, gateOptions(launcher, "frames=" + file)).prop("fake.game.dir", gameDir)
                    .prop("fake.parent", "null").prop("fake.mixin", "true").prop("fake.frames", "400")
                    .prop("fake.swapSleepMillis", "4").cp(launcherDir, asmJar).main(KNOT).start();
            expect(game.awaitOut("[portal] gate-waiting", WAIT), "never reached the gate\n" + game.dump());
            Thread.sleep(1200);
            // while the window is held there are markers (comments) in the file, but no frame line and no window-create
            for (String held : Files.readAllLines(file, StandardCharsets.ISO_8859_1)) {
                expect(held.startsWith("#"), "a frame line was written while the window was held: " + held);
                expect(!held.contains("window-create") && !held.contains("first-frame"), "marker too early: " + held);
            }
            launcher.send("go");
            expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
            expect(game.warnings().isEmpty(), "warnings\n" + game.dump());
            expect(sumFrames(readFrames(file, game)) == 400, "frame count under a mod loader with a mixin rewrite");
        }
    }

    private void frameMeterOff(Jdk jdk) throws Exception {
        Path file = framesFile("off.txt");
        Game game = game(jdk).agent(agentJar, options("")).prop("fake.frames", "50").cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(!Files.exists(file), "a frames file appeared without the option");
        expect(game.events().equals(FULL_TIMELINE), "events " + game.events() + "\n" + game.dump());
    }

    // ---- gate ----

    private String gateOptions(FakeLauncher launcher, String more) {
        return options("gate=" + launcher.token + ",gatePort=" + launcher.port + (more.isEmpty() ? "" : "," + more));
    }

    private void gateRelease(Jdk jdk) throws Exception {
        try (FakeLauncher launcher = new FakeLauncher()) {
            Game game = game(jdk).agent(agentJar, gateOptions(launcher, "")).prop("fake.game.dir", gameDir)
                    .prop("fake.parent", "null").cp(launcherDir, asmJar).main(KNOT).start();
            expect(launcher.awaitHello(WAIT), "no hello\n" + game.dump());
            expect(game.awaitOut("[portal] gate-waiting", WAIT), "never reached the gate\n" + game.dump());
            expect(launcher.awaitMessage("waiting ", 5000), "launcher was not told\n" + launcher.received);

            Thread.sleep(1500);
            expect(game.process.isAlive(), "the game exited while held\n" + game.dump());
            expect(!game.has("GAME window-created") && !game.has("gate-released") && !game.has("] window-create "),
                    "the window was created while the gate was closed\n" + game.dump());

            launcher.send("go");
            expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
            expect(game.events().equals(Arrays.asList("jvm-start", "main-class", "loader-ready", "gate-waiting",
                    "gate-released", "window-create", "first-frame", "title-screen")), "events " + game.events() + "\n" + game.dump());
            expect(game.has("GAME window-created") && game.has("GAME done"), "game did not finish\n" + game.dump());
            expect(game.millis("gate-released") - game.millis("gate-waiting") >= 1400, "was not held long enough");
            expect(launcher.awaitMessage("released ", 5000), "launcher was not told of the release\n" + launcher.received);
            expect(game.warnings().isEmpty(), "warnings\n" + game.dump());
        }
    }

    private void gateEarlyRelease(Jdk jdk) throws Exception {
        try (FakeLauncher launcher = new FakeLauncher()) {
            Game game = game(jdk).agent(agentJar, gateOptions(launcher, "")).prop("fake.loadMillis", "2500")
                    .cp(gameDir).main(VANILLA_MAIN).start();
            expect(launcher.awaitHello(WAIT), "no hello\n" + game.dump());
            launcher.send("go");
            expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
            expect(game.events().equals(Arrays.asList("jvm-start", "main-class", "loader-ready", "gate-waiting",
                    "gate-released", "window-create", "first-frame", "title-screen")), "events " + game.events() + "\n" + game.dump());
            expect(game.millis("gate-released") - game.millis("gate-waiting") < 500, "waited although released\n" + game.dump());
        }
    }

    private void playersEnabled(Jdk jdk) throws Exception {
        Game game = game(jdk).agent(agentJar, "timeline=off,players=on").cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.events().isEmpty(), "timeline must stay off\n" + game.dump());
        expect(game.has("GAME bridge-on-bootstrap=true") && game.has("portal$frame"), "player hook missing\n" + game.dump());
    }

    private void gateTimeoutContinue(Jdk jdk) throws Exception {
        try (FakeLauncher launcher = new FakeLauncher()) {
            Game game = game(jdk).agent(agentJar, gateOptions(launcher, "gateTimeout=1.5")).cp(gameDir)
                    .main(VANILLA_MAIN).start();
            expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
            expect(game.events().equals(Arrays.asList("jvm-start", "main-class", "loader-ready", "gate-waiting",
                    "gate-expired", "gate-released", "window-create", "first-frame", "title-screen")),
                    "events " + game.events() + "\n" + game.dump());
            long held = game.millis("gate-released") - game.millis("gate-waiting");
            expect(held >= 1400 && held < 10_000, "held for " + held + " ms\n" + game.dump());
            expect(game.has("GAME window-created"), "window\n" + game.dump());
        }
    }

    private void gateTimeoutExit(Jdk jdk) throws Exception {
        try (FakeLauncher launcher = new FakeLauncher()) {
            Game game = game(jdk).agent(agentJar, gateOptions(launcher, "gateTimeout=1,gateExpire=exit")).cp(gameDir)
                    .main(VANILLA_MAIN).start();
            expect(game.exitCode(WAIT) == 91, "exit code is not 91\n" + game.dump());
            expect(game.events().contains("gate-expired") && !game.events().contains("gate-released"), "events " + game.events());
            expect(!game.has("GAME window-created"), "window was created\n" + game.dump());
        }
    }

    private void gateAbortWhileHeld(Jdk jdk) throws Exception {
        try (FakeLauncher launcher = new FakeLauncher()) {
            Game game = game(jdk).agent(agentJar, gateOptions(launcher, "")).cp(gameDir).main(VANILLA_MAIN).start();
            expect(game.awaitOut("[portal] gate-waiting", WAIT), "never reached the gate\n" + game.dump());
            launcher.send("abort");
            expect(game.exitCode(WAIT) == 90, "exit code is not 90\n" + game.dump());
            expect(game.events().contains("gate-aborted"), "events " + game.events());
            expect(!game.has("GAME window-created"), "window was created\n" + game.dump());
        }
    }

    private void gateAbortWhileLoading(Jdk jdk) throws Exception {
        try (FakeLauncher launcher = new FakeLauncher()) {
            Game game = game(jdk).agent(agentJar, gateOptions(launcher, "")).prop("fake.loadMillis", "60000")
                    .cp(gameDir).main(VANILLA_MAIN).start();
            expect(launcher.awaitHello(WAIT), "no hello\n" + game.dump());
            launcher.send("abort");
            expect(game.exitCode(20_000) == 90, "exit code is not 90\n" + game.dump());
            expect(!game.events().contains("gate-waiting"), "reached the gate\n" + game.dump());
        }
    }

    private void gateRefused(Jdk jdk) throws Exception {
        int port;
        try (ServerSocket socket = new ServerSocket(0, 1, InetAddress.getByAddress(new byte[] {127, 0, 0, 1}))) {
            port = socket.getLocalPort();
        }
        Game game = game(jdk).agent(agentJar, options("gate=deadbeef,gatePort=" + port)).cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 92, "exit code is not 92\n" + game.dump());
        expect(!game.has("GAME window-created"), "window was created\n" + game.dump());
        expect(game.events().contains("gate-lost"), "events " + game.events());
    }

    private void gateLauncherKilled(Jdk jdk) throws Exception {
        Path outFile = Paths.get(path("portal.work.dir"), "standin-" + jdk.name + ".txt");
        Files.deleteIfExists(outFile);
        List<String> command = Arrays.asList(Paths.get(System.getProperty("java.home"), "bin", "java").toString(), "-cp",
                System.getProperty("java.class.path"), StandIn.class.getName(), jdk.java.toString(), agentJar, gameDir,
                outFile.toString(), bridgeDir);
        Process standIn = new ProcessBuilder(command).redirectErrorStream(true).start();
        long pid = -1;
        try {
            try (BufferedReader in = new BufferedReader(new InputStreamReader(standIn.getInputStream(), StandardCharsets.UTF_8))) {
                String line;
                while ((line = in.readLine()) != null) {
                    if (line.startsWith("GAMEPID ")) {
                        pid = Long.parseLong(line.substring(8).trim());
                        break;
                    }
                }
            }
            expect(pid > 0, "stand-in did not start the game");
            waitForFile(outFile, "[portal] gate-waiting", WAIT);

            standIn.destroyForcibly();
            standIn.waitFor();

            long deadline = System.currentTimeMillis() + 30_000;
            Optional<ProcessHandle> handle = ProcessHandle.of(pid);
            while (handle.isPresent() && handle.get().isAlive() && System.currentTimeMillis() < deadline) {
                Thread.sleep(100);
            }
            boolean stillAlive = handle.isPresent() && handle.get().isAlive();
            String text = Files.readString(outFile);
            expect(!stillAlive, "the game is still running after its launcher was killed\n" + text);
            expect(!text.contains("GAME window-created"), "window was created\n" + text);
            expect(text.contains("[portal] gate-lost"), "no gate-lost marker\n" + text);
        } finally {
            standIn.destroyForcibly();
            if (pid > 0) {
                ProcessHandle.of(pid).ifPresent(ProcessHandle::destroyForcibly);
            }
        }
    }

    private static void waitForFile(Path file, String text, long millis) throws Exception {
        long deadline = System.currentTimeMillis() + millis;
        while (System.currentTimeMillis() < deadline) {
            if (Files.exists(file) && Files.readString(file).contains(text)) {
                return;
            }
            Thread.sleep(50);
        }
        throw new AssertionError("'" + text + "' never appeared in " + file);
    }

    private void gateBadOptions(Jdk jdk) throws Exception {
        Game game = game(jdk).agent(agentJar, options("gate=abc,color=red")).cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.events().equals(FULL_TIMELINE), "events " + game.events() + "\n" + game.dump());
        expect(game.warnings().size() == 2, "expected two warnings, one per bad option\n" + game.dump());
    }

    private void gateWithoutTimeline(Jdk jdk) throws Exception {
        try (FakeLauncher launcher = new FakeLauncher()) {
            Game game = game(jdk).agent(agentJar, gateOptions(launcher, "timeline=off")).cp(gameDir).main(VANILLA_MAIN).start();
            expect(game.awaitOut("[portal] gate-waiting", WAIT), "never reached the gate\n" + game.dump());
            launcher.send("go");
            expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
            expect(game.events().equals(Arrays.asList("gate-waiting", "gate-released")), "events " + game.events() + "\n" + game.dump());
            expect(game.has("GAME hooks=[portal$windowCreate]"), "only the create hook belongs here\n" + game.dump());
        }
    }

    private void bridgeUnreachable(Jdk jdk) throws Exception {
        try (FakeLauncher launcher = new FakeLauncher()) {
            Game game = game(jdk).agent(agentJar, gateOptions(launcher, "")).prop("fake.game.dir", gameDir)
                    .prop("fake.parent", "blocking").cp(launcherDir, asmJar).main(KNOT).start();
            // the hooks cannot reach the bridge, so they do nothing and the game goes on, ungated
            expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
            expect(game.has("GAME window-created") && game.has("GAME done"), "game did not finish\n" + game.dump());
            expect(game.events().equals(Arrays.asList("jvm-start", "main-class", "loader-ready", "title-screen")),
                    "events " + game.events() + "\n" + game.dump());
            expect(game.err.stream().noneMatch(l -> l.contains("Exception") || l.contains("Error")),
                    "something reached the game\n" + game.dump());
        }
    }

    private void namedModule(Jdk jdk, boolean handWiredReads) throws Exception {
        try (FakeLauncher launcher = new FakeLauncher()) {
            Game game = game(jdk).agent(agentJar, gateOptions(launcher, "")).prop("fake.module.dir", moduleDir)
                    .prop("fake.module.reads", String.valueOf(handWiredReads))
                    .cp(modularRunnerDir).main("modularfake.ModularRunner").start();
            expect(game.awaitOut("[portal] gate-waiting", WAIT), "the gate did not hold the module's GLFW\n" + game.dump());
            Thread.sleep(500);
            expect(!game.has("GAME window-created"), "window created while held\n" + game.dump());
            launcher.send("go");
            expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
            expect(game.has("GAME module-named=true name=org.lwjgl.glfw"), "GLFW was not in a named module\n" + game.dump());
            expect(game.events().equals(Arrays.asList("jvm-start", "gate-waiting", "gate-released", "window-create", "first-frame")),
                    "events " + game.events() + "\n" + game.dump());
            expect(game.warnings().isEmpty(), "warnings\n" + game.dump());
        }
    }

    // ---- failures and other agents ----

    private void transformerFailure(Jdk jdk) throws Exception {
        Game game = game(jdk).agent(agentJar, options("")).agent(otherJar, "fixmajor").cp(badGameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.warnings().size() == 1 && game.warnings().get(0).contains("org/lwjgl/glfw/GLFW"),
                "expected one warning naming GLFW\n" + game.dump());
        expect(game.has("GAME hooks=[]") && game.has("GAME done"), "GLFW should load unchanged\n" + game.dump());
        expect(game.events().equals(Arrays.asList("jvm-start", "main-class", "loader-ready", "title-screen")),
                "events " + game.events() + "\n" + game.dump());
    }

    private void otherAgent(Jdk jdk) throws Exception {
        Game otherFirst = game(jdk).agent(otherJar, null).agent(agentJar, options("")).cp(gameDir).main(VANILLA_MAIN).start();
        expect(otherFirst.exitCode(WAIT) == 0, "exit code\n" + otherFirst.dump());
        Game portalFirst = game(jdk).agent(agentJar, options("")).agent(otherJar, null).cp(gameDir).main(VANILLA_MAIN).start();
        expect(portalFirst.exitCode(WAIT) == 0, "exit code\n" + portalFirst.dump());

        for (Game game : Arrays.asList(otherFirst, portalFirst)) {
            expect(game.events().equals(FULL_TIMELINE), "events " + game.events() + "\n" + game.dump());
            expect(game.has("OTHER classes-seen=true"), "the other agent saw nothing\n" + game.dump());
            expect(game.has("GAME done") && game.warnings().isEmpty(), "game\n" + game.dump());
        }
        int sizeSeenFirst = glfwBytes(otherFirst);
        int sizeSeenSecond = glfwBytes(portalFirst);
        expect(sizeSeenFirst > 0 && sizeSeenSecond > sizeSeenFirst,
                "the other agent should see the original GLFW when first and the instrumented one when second: "
                        + sizeSeenFirst + " vs " + sizeSeenSecond);
    }

    private static int glfwBytes(Game game) {
        Matcher m = Pattern.compile("OTHER classes-seen=true glfw-bytes=(\\d+)").matcher(String.join("\n", game.out));
        return m.find() ? Integer.parseInt(m.group(1)) : -1;
    }

    private void doubleAgent(Jdk jdk) throws Exception {
        Game game = game(jdk).agent(agentJar, options("")).agent(agentJar, options("")).cp(gameDir).main(VANILLA_MAIN).start();
        expect(game.exitCode(WAIT) == 0, "exit code\n" + game.dump());
        expect(game.events().equals(FULL_TIMELINE), "markers must not be doubled: " + game.events() + "\n" + game.dump());
        expect(game.warnings().size() == 1 && game.warnings().get(0).contains("already running"), "warnings\n" + game.dump());
    }

    // ---- overhead ----

    private void overhead(Jdk jdk) throws Exception {
        List<Long> without = new ArrayList<Long>();
        List<Long> with = new ArrayList<Long>();
        for (int pair = 0; pair < 5; pair++) {
            without.add(benchmark(jdk, false));
            with.add(benchmark(jdk, true));
        }
        Collections.sort(without);
        Collections.sort(with);
        long base = without.get(2);
        long agent = with.get(2);
        double microseconds = 1e6 / agent - 1e6 / base;
        System.out.printf("       %s: %,d classes/s without the agent, %,d classes/s with it (%+.1f %%, %.1f us per class)%n",
                jdk, base, agent, (agent - base) * 100.0 / base, microseconds);
        expect(agent > base * 0.2, "the agent slows class loading down more than 5x");
    }

    private long benchmark(Jdk jdk, boolean withAgent) throws Exception {
        // Bench takes arguments after the main class, which Game.Builder does not pass on
        List<String> command = new ArrayList<String>(Arrays.asList(jdk.java.toString(), "-Xmx512m"));
        if (withAgent) {
            command.add("-javaagent:" + agentJar + "=" + options("timeline=on"));
        }
        command.addAll(Arrays.asList("-cp", asmJar + File.pathSeparator + unitDir,
                "io.github.portal_launcher.agent.unit.Bench", "4000", "14"));
        Process process = new ProcessBuilder(command).redirectErrorStream(true).start();
        String output;
        try (BufferedReader in = new BufferedReader(new InputStreamReader(process.getInputStream(), StandardCharsets.UTF_8))) {
            StringBuilder text = new StringBuilder();
            String line;
            while ((line = in.readLine()) != null) {
                text.append(line).append('\n');
            }
            output = text.toString();
        }
        process.waitFor();
        Matcher m = Pattern.compile("CPS (\\d+)").matcher(output);
        expect(m.find(), "benchmark printed nothing\n" + output);
        return Long.parseLong(m.group(1));
    }

    // ---- assertions ----

    private static void expect(boolean condition, String message) {
        if (!condition) {
            throw new AssertionError(message);
        }
    }

    private static String markerLine(Game game, String event) {
        for (String marker : game.markers()) {
            if (marker.split(" ")[1].equals(event)) {
                return marker;
            }
        }
        throw new AssertionError("no marker " + event + "\n" + game.dump());
    }

    private static void assertMarkerFormat(Game game) {
        for (String marker : game.markers()) {
            expect(marker.matches("\\[portal\\] [a-z-]+ \\d+"), "bad marker line '" + marker + "'");
        }
    }

    private static void assertNondecreasing(Game game) {
        long last = -1;
        for (String marker : game.markers()) {
            long millis = Long.parseLong(marker.split(" ")[2]);
            expect(millis >= last, "time went backwards at '" + marker + "'");
            last = millis;
        }
    }
}
