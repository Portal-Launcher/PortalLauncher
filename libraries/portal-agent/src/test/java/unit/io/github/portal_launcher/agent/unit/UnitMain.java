// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.unit;

import io.github.portal_launcher.agent.FrameMeter;
import io.github.portal_launcher.agent.Options;
import io.github.portal_launcher.agent.Timeline;
import io.github.portal_launcher.agent.Transformer;
import io.github.portal_launcher.agent.World;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.PrintStream;
import java.lang.reflect.Method;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/**
 * Checks that call the transformer and the option parser directly, in one JVM. The harness runs this
 * class on every JDK, so the class files the transformer writes are verified by every JVM's verifier.
 * Prints PASS or FAIL per check and exits with the number of failures.
 */
public final class UnitMain {
    private static int passed;
    private static int failed;
    private static File gameDir;

    private UnitMain() {
    }

    public static void main(String[] args) throws Exception {
        gameDir = new File(System.getProperty("unit.game.dir"));

        options();
        players();
        sessionCover();
        otherClassesAreLeftAlone();
        failureReturnsOriginalBytes();
        for (int version : new int[] {Opcodes.V1_5, Opcodes.V1_6, Opcodes.V1_7, Opcodes.V1_8}) {
            instrumentation("org/lwjgl/glfw/GLFW", version, true);
            instrumentation("org/lwjgl/opengl/Display", version, true);
        }
        instrumentation("org/lwjgl/glfw/GLFW", Opcodes.V1_8, false);
        for (int version : new int[] {Opcodes.V1_5, Opcodes.V1_8}) {
            pollHooks(version);
        }
        sdlHooks();
        worldClasses();
        worldForgetsItself();
        worldShapes();
        worldTalks();
        timelineEvents();
        frameMeterText();
        frameMeterCost();
        frameMeterStall();

        System.out.println("UNIT " + passed + " passed, " + failed + " failed on Java " + System.getProperty("java.version"));
        System.exit(failed == 0 ? 0 : 1);
    }

    // ---- frame meter ----

    private static void frameMeterText() {
        check("meter: millis text rounds to two decimals", text(0).equals("0.00") && text(1_000_000).equals("1.00")
                && text(4_166_667).equals("4.17") && text(12_345_678).equals("12.35") && text(104_999).equals("0.10")
                && text(1_005_000).equals("1.01") && text(250_000_000).equals("250.00"));
        long[] gaps = new long[100];
        for (int i = 0; i < 100; i++) {
            gaps[i] = (i + 1) * 1_000_000L; // 1 ms to 100 ms
        }
        check("meter: nearest rank percentiles", FrameMeter.percentile(gaps, 100, 50) == 50_000_000L
                && FrameMeter.percentile(gaps, 100, 99) == 99_000_000L && FrameMeter.percentile(gaps, 100, 100) == 100_000_000L);
        check("meter: percentile of one gap and of none", FrameMeter.percentile(new long[] {7_000_000L}, 1, 99) == 7_000_000L
                && FrameMeter.percentile(new long[0], 0, 50) == 0);
        check("meter: a full line", FrameMeter.line(5123, 100, gaps, 100).equals("5123 100 50.00 99.00 100.00"));
        check("meter: a second without frames", FrameMeter.line(9000, 0, new long[0], 0).equals("9000 0 0.00 0.00 0.00"));
        check("meter: only collectors that stop the game count as pauses", FrameMeter.pauses("G1 Young Generation") && FrameMeter.pauses("ZGC Pauses")
                && FrameMeter.pauses("ZGC Major Pauses") && FrameMeter.pauses("PS MarkSweep") && FrameMeter.pauses("Shenandoah Pauses")
                && !FrameMeter.pauses("ZGC Cycles") && !FrameMeter.pauses("ZGC Minor Cycles") && !FrameMeter.pauses("Shenandoah Cycles")
                && !FrameMeter.pauses("G1 Concurrent GC") && !FrameMeter.pauses(null));
        check("meter: the threads a world starts", FrameMeter.worldThread("Server thread") && FrameMeter.worldThread("Server Connector #3")
                && FrameMeter.worldThread("Netty Client IO #2") && FrameMeter.worldThread("Netty Epoll Client IO #0") && FrameMeter.worldThread("Sound engine")
                && !FrameMeter.worldThread("Render thread") && !FrameMeter.worldThread("Netty Server IO #1") && !FrameMeter.worldThread("Worker-Main-4")
                && !FrameMeter.worldThread(null));
        StackTraceElement sleeps = new StackTraceElement("java.lang.Thread", "sleep0", "Thread.java", -2);
        StackTraceElement parks = new StackTraceElement("java.util.concurrent.locks.LockSupport", "parkNanos", "LockSupport.java", 1);
        StackTraceElement future = new StackTraceElement("java.util.concurrent.CompletableFuture", "timedGet", "CompletableFuture.java", 1);
        StackTraceElement mod = new StackTraceElement("com.example.Mod", "tick", "Mod.java", 7);
        check("meter: a frame limit is no stall", FrameMeter.rests(new StackTraceElement[] {sleeps, mod})
                && FrameMeter.rests(new StackTraceElement[] {parks, mod}) && !FrameMeter.rests(new StackTraceElement[] {parks, future, mod})
                && !FrameMeter.rests(new StackTraceElement[] {mod}) && !FrameMeter.rests(new StackTraceElement[0]));
        check("meter: a sample is one word", FrameMeter.sample(new StackTraceElement[] {future, parks, mod})
                .equals("java.util.concurrent.CompletableFuture.timedGet,com.example.Mod.tick"));
        check("meter: a second with one frame has no gap", FrameMeter.line(1000, 1, new long[0], 0).equals("1000 1 0.00 0.00 0.00"));
    }

    private static String text(long nanos) {
        return FrameMeter.line(0, 1, new long[] {nanos}, 1).split(" ")[4];
    }

    /** A picture that takes long, and the line that says what it was busy with. */
    private static void frameMeterStall() throws Exception {
        java.io.File file = java.io.File.createTempFile("portal-frames-stall", ".txt");
        try {
            java.lang.reflect.Method open = FrameMeter.class.getDeclaredMethod("open", String.class, Timeline.class);
            open.setAccessible(true);
            FrameMeter meter = (FrameMeter) open.invoke(null, file.getPath(), new Timeline(false));
            java.lang.reflect.Method start = FrameMeter.class.getDeclaredMethod("start");
            start.setAccessible(true);
            start.invoke(meter);
            for (int i = 0; i < 20; i++) {
                meter.run();
                Thread.sleep(10);
            }
            meter.run();
            busyWork(600);
            meter.run();
            Thread.sleep(150);
            meter.run();
            String text = new String(java.nio.file.Files.readAllBytes(file.toPath()), "ISO-8859-1");
            int at = text.indexOf("# stall ");
            check("meter: a long picture is noted once, with its calls", at >= 0 && text.indexOf("# stall ", at + 1) < 0
                    && text.indexOf("UnitMain.busyWork", at) > 0);
        } finally {
            file.delete();
        }
    }

    private static long busyWork(int millis) {
        long end = System.nanoTime() + millis * 1000000L;
        long sum = 0;
        while (System.nanoTime() < end) {
            sum += end % 7;
        }
        return sum;
    }

    /** The cost of one swap in the meter, printed so a regression is visible, loosely bounded. */
    private static void frameMeterCost() throws Exception {
        java.io.File file = java.io.File.createTempFile("portal-frames-cost", ".txt");
        try {
            Timeline timeline = new Timeline(false);
            java.lang.reflect.Method open = FrameMeter.class.getDeclaredMethod("open", String.class, Timeline.class);
            open.setAccessible(true);
            FrameMeter meter = (FrameMeter) open.invoke(null, file.getPath(), timeline);
            check("meter: opens a temp file", meter != null);
            if (meter == null) {
                return;
            }
            long best = Long.MAX_VALUE;
            for (int round = 0; round < 7; round++) {
                long start = System.nanoTime();
                for (int i = 0; i < 500_000; i++) {
                    meter.run();
                }
                best = Math.min(best, System.nanoTime() - start);
            }
            long perSwap = best / 500_000;
            System.out.println("UNIT meter cost " + perSwap + " ns per swap on Java " + System.getProperty("java.version"));
            check("meter: under 1000 ns per swap", perSwap < 1000);
        } finally {
            file.delete();
        }
    }

    // ---- options ----

    public static final class PlayerProfile {
        private final java.util.UUID uuid;
        private final String name;
        PlayerProfile(String uuid, String name) { this.uuid = java.util.UUID.fromString(uuid); this.name = name; }
        public java.util.UUID getId() { return uuid; }
        public String getName() { return name; }
    }
    public static final class PlayerEntry {
        private final PlayerProfile profile;
        PlayerEntry(PlayerProfile profile) { this.profile = profile; }
        public PlayerProfile getProfile() { return profile; }
    }
    public static final class PlayerSession {
        public java.util.UUID getProfileId() { return java.util.UUID.fromString("00000000-0000-0000-0000-000000000001"); }
    }
    public static final class PlayerConnection {
        public static String friendName = "Ramseyy_";
        public java.util.Collection<PlayerEntry> getOnlinePlayers() {
            return Arrays.asList(
                new PlayerEntry(new PlayerProfile("00000000-0000-0000-0000-000000000001", "LocalPlayer")),
                new PlayerEntry(new PlayerProfile("00000000-0000-0000-0000-000000000002", friendName)),
                new PlayerEntry(new PlayerProfile("00000000-0000-0000-0000-000000000003", "bad name")));
        }
    }
    public static final class PlayerClient {
        public static PlayerClient getInstance() { return new PlayerClient(); }
        public PlayerConnection getConnection() { return new PlayerConnection(); }
        public PlayerSession getUser() { return new PlayerSession(); }
    }
    private static void players() throws Exception {
        Class<?> type = Class.forName("io.github.portal_launcher.agent.Players");
        java.lang.reflect.Constructor<?> constructor = type.getDeclaredConstructor(java.lang.instrument.Instrumentation.class);
        constructor.setAccessible(true);
        Runnable detector = (Runnable) constructor.newInstance(new Object[] {null});
        java.lang.reflect.Field client = type.getDeclaredField("clientClass");
        client.setAccessible(true);
        client.set(detector, PlayerClient.class);
        // Forge's loading screen swaps buffers on its own thread; the detector must not start there.
        Thread loadingScreen = new Thread(detector, "loading-screen");
        loadingScreen.start();
        loadingScreen.join();
        java.lang.reflect.Field untouched = type.getDeclaredField("next");
        untouched.setAccessible(true);
        check("players: another thread's frames never touch the game", untouched.getLong(detector) == 0, "");
        ByteArrayOutputStream captured = new ByteArrayOutputStream();
        PrintStream old = System.out;
        System.setOut(new PrintStream(captured, true));
        try {
            detector.run();
            java.lang.reflect.Field next = type.getDeclaredField("next");
            next.setAccessible(true);
            next.setLong(detector, 0);
            detector.run();
        } finally { System.setOut(old); }
        String output = captured.toString().trim();
        check("players: UUID and Minecraft name, excluding self and invalid names, no repeated markers",
            output.equals("PORTAL_PLAYER 00000000-0000-0000-0000-000000000002 Ramseyy_"), output);
        captured.reset();
        PlayerConnection.friendName = "NewName";
        java.lang.reflect.Field timer = type.getDeclaredField("next");
        timer.setAccessible(true);
        timer.setLong(detector, 0);
        System.setOut(new PrintStream(captured, true));
        try { detector.run(); } finally { System.setOut(old); }
        check("players: renamed account keeps its UUID",
            captured.toString().trim().equals("PORTAL_PLAYER 00000000-0000-0000-0000-000000000002 NewName"), captured.toString());
        check("players: explicit option, independent of timeline", Options.parse("timeline=off,players=on").players && !Options.parse("timeline=off").players, "");
        client.set(detector, String.class);
        java.lang.reflect.Field next = type.getDeclaredField("next");
        next.setAccessible(true);
        next.setLong(detector, 0);
        detector.run();
        check("players: unsupported mappings do not interrupt the game", true, "");
    }

    public static final class CoverClient {
        static final CoverClient INSTANCE = new CoverClient();
        public Object level = new Object();
        public Object screen;
        static int looks;
        public static CoverClient getInstance() { looks++; return INSTANCE; }
        public CoverBuffer getMainRenderTarget() { return new CoverBuffer(); }
    }
    public static final class CoverBuffer { }
    public static final class CoverImage implements AutoCloseable {
        static int captures;
        static int closes;
        public void writeToFile(java.nio.file.Path path) throws Exception {
            javax.imageio.ImageIO.write(new java.awt.image.BufferedImage(8, 8, java.awt.image.BufferedImage.TYPE_INT_RGB), "png", path.toFile());
        }
        @Override public void close() { closes++; }
    }
    public static final class CoverScreenshots {
        public static CoverImage capture(CoverBuffer buffer) { CoverImage.captures++; return new CoverImage(); }
    }
    /** The way of 1.21.5 and later: the picture comes to a consumer, a frame later. */
    public static final class LaterScreenshots {
        static java.util.function.Consumer<Object> waiting;
        public static void takeScreenshot(CoverBuffer buffer, java.util.function.Consumer<Object> callback) { waiting = callback; }
        // Not this one, whatever its shape.
        public static void other(CoverBuffer buffer, java.util.function.Consumer<Object> callback) { throw new IllegalStateException(); }
    }
    private static void set(Object cover, String name, Object value) throws Exception {
        java.lang.reflect.Field field = cover.getClass().getDeclaredField(name);
        field.setAccessible(true);
        field.set(cover, value);
    }
    private static Object get(Object cover, String name) throws Exception {
        java.lang.reflect.Field field = cover.getClass().getDeclaredField(name);
        field.setAccessible(true);
        return field.get(cover);
    }
    private static void look(Runnable cover) throws Exception {
        set(cover, "next", 0L);
        cover.run();
    }
    /** An Instrumentation that knows no class of the game and counts how often it is asked. */
    private static java.lang.instrument.Instrumentation strangerTo(final int[] asked) {
        return (java.lang.instrument.Instrumentation) java.lang.reflect.Proxy.newProxyInstance(UnitMain.class.getClassLoader(),
            new Class<?>[] {java.lang.instrument.Instrumentation.class}, new java.lang.reflect.InvocationHandler() {
                @Override public Object invoke(Object self, Method method, Object[] args) {
                    if (!method.getName().equals("getAllLoadedClasses")) throw new UnsupportedOperationException(method.getName());
                    asked[0]++;
                    return new Class<?>[] {String.class};
                }
            });
    }
    private static void searchEnds(String name, Class<?>[] shape, Object... rest) throws Exception {
        int[] asked = new int[1];
        Object[] args = new Object[rest.length + 1];
        args[0] = strangerTo(asked);
        System.arraycopy(rest, 0, args, 1, rest.length);
        java.lang.reflect.Constructor<?> ctor = Class.forName("io.github.portal_launcher.agent." + name).getDeclaredConstructor(shape);
        ctor.setAccessible(true);
        Runnable watcher = (Runnable) ctor.newInstance(args);
        for (int i = 0; i < 200; i++) look(watcher);
        check(name + ": the search for the game's classes ends", asked[0] > 0 && asked[0] <= 60);
    }
    private static void sessionCover() throws Exception {
        searchEnds("Players", new Class<?>[] {java.lang.instrument.Instrumentation.class});
        searchEnds("SessionCover", new Class<?>[] {java.lang.instrument.Instrumentation.class, java.nio.file.Path.class},
            Files.createTempDirectory("portal-cover-none").resolve("last-session.png"));
        Class<?> type = Class.forName("io.github.portal_launcher.agent.SessionCover");
        java.lang.reflect.Constructor<?> ctor = type.getDeclaredConstructor(java.lang.instrument.Instrumentation.class, java.nio.file.Path.class);
        ctor.setAccessible(true);
        java.nio.file.Path folder = Files.createTempDirectory("portal-cover-test");
        java.nio.file.Path target = folder.resolve("last-session.png");
        Runnable cover = (Runnable) ctor.newInstance(null, target);
        for (String name : new String[] {"clientClass", "screenshotClass"}) {
            java.lang.reflect.Field field = type.getDeclaredField(name);
            field.setAccessible(true);
            field.set(cover, name.equals("clientClass") ? CoverClient.class : CoverScreenshots.class);
        }
        Thread loadingScreen = new Thread(cover, "loading-screen");
        loadingScreen.start();
        loadingScreen.join();
        check("cover: another thread's frames never touch the game", CoverImage.captures == 0);
        for (int i = 0; i < 1000; i++) cover.run();
        check("cover: a frame costs nothing between two looks", CoverClient.looks == 1);
        check("cover: no picture of a world that is still loading", CoverImage.captures == 0);
        set(cover, "nextPicture", 0L);
        look(cover);
        check("cover: captures gameplay without writing during play", CoverImage.captures == 1 && !Files.exists(target));
        for (int i = 0; i < 20; i++) look(cover);
        check("cover: the next picture is a minute away", CoverImage.captures == 1
            && (Long) get(cover, "nextPicture") - System.nanoTime() > 50_000_000_000L);
        CoverClient.INSTANCE.screen = new Object();
        set(cover, "nextPicture", 0L);
        look(cover);
        check("cover: preserves gameplay while a menu is open", CoverImage.captures == 1);
        CoverClient.INSTANCE.level = null;
        look(cover);
        long deadline = System.nanoTime() + 3_000_000_000L;
        while ((!Files.exists(target) || CoverImage.closes == 0) && System.nanoTime() < deadline) Thread.sleep(10);
        check("cover: logout saves a valid image and releases it", Files.exists(target) && javax.imageio.ImageIO.read(target.toFile()) != null && CoverImage.closes == 1);
        Files.deleteIfExists(target);

        CoverClient.INSTANCE.level = new Object();
        CoverClient.INSTANCE.screen = null;
        set(cover, "screenshotClass", LaterScreenshots.class);
        look(cover);
        set(cover, "nextPicture", 0L);
        look(cover);
        check("cover: asks for a picture that comes later", LaterScreenshots.waiting != null && !(Boolean) get(cover, "unavailable"));
        if (LaterScreenshots.waiting != null) LaterScreenshots.waiting.accept(new CoverImage());
        CoverClient.INSTANCE.level = null;
        look(cover);
        deadline = System.nanoTime() + 3_000_000_000L;
        while ((!Files.exists(target) || CoverImage.closes < 2) && System.nanoTime() < deadline) Thread.sleep(10);
        check("cover: a picture that came later is saved and released", Files.exists(target) && CoverImage.closes == 2);
        Files.deleteIfExists(target);
        Files.deleteIfExists(folder);
    }

    private static void options() {
        Options boxed = Options.parse("way=PortalBox.1a2b,helpers=on");
        check("options: the way out of the sandbox", "PortalBox.1a2b".equals(boxed.way) && boxed.helpers && boxed.problems.isEmpty());
        check("options: no sandbox unless it is said", Options.parse(null).way == null && !Options.parse(null).helpers);
        Options world = Options.parse("world=abc,worldPort=4712");
        check("options: world", "abc".equals(world.worldToken) && world.worldPort == 4712 && world.problems.isEmpty());
        check("options: world without a port is ignored", Options.parse("world=abc").worldToken == null
                && Options.parse("world=abc").problems.size() == 1 && Options.parse(null).worldToken == null);
        Options keyed = Options.parse("worldKey=C:/x/world-1.key,worldPort=4712");
        check("options: world key", "C:/x/world-1.key".equals(keyed.worldKey) && keyed.worldToken == null && keyed.problems.isEmpty());
        check("options: world key without a port, or beside a token, is ignored", Options.parse("worldKey=k").worldKey == null
                && Options.parse("world=abc,worldKey=k,worldPort=4712").worldKey == null
                && Options.parse("world=abc,worldKey=k,worldPort=4712").problems.size() == 1);
        check("options: covers are opt-in", !Options.parse(null).covers && Options.parse("covers=on").covers
                && !Options.parse("covers=off").covers && Options.parse("covers=bad").problems.size() == 1);
        Options defaults = Options.parse(null);
        check("options: defaults", defaults.timeline && !defaults.gateEnabled()
                && defaults.gateTimeoutMillis == 600000L && !defaults.expireExit && defaults.problems.isEmpty());

        check("options: empty string is the defaults", Options.parse("").timeline && Options.parse(" , ,").problems.isEmpty());

        Options off = Options.parse("timeline=off");
        check("options: timeline=off", !off.timeline && !off.gateEnabled());

        Options gate = Options.parse("gate=abc123,gatePort=4711,gateTimeout=2.5,gateExpire=exit,timeline=on,bridgeDir=C:\\x y");
        check("options: full gate", gate.gateEnabled() && gate.gateToken.equals("abc123") && gate.gatePort == 4711
                && gate.gateTimeoutMillis == 2500L && gate.expireExit && gate.timeline
                && "C:\\x y".equals(gate.bridgeDir) && gate.problems.isEmpty());

        Options noPort = Options.parse("gate=abc");
        check("options: gate without port is ignored", !noPort.gateEnabled() && noPort.problems.size() == 1);

        Options badPort = Options.parse("gate=abc,gatePort=70000");
        check("options: bad port is ignored", !badPort.gateEnabled() && badPort.problems.size() == 2);

        Options badToken = Options.parse("gate=a b,gatePort=1234");
        check("options: token with a space is ignored", !badToken.gateEnabled() && badToken.problems.size() == 1);

        Options badTimeout = Options.parse("gate=a,gatePort=1,gateTimeout=-3");
        check("options: negative timeout falls back to 600", badTimeout.gateEnabled()
                && badTimeout.gateTimeoutMillis == 600000L && badTimeout.problems.size() == 1);
        check("options: NaN timeout falls back to 600", Options.parse("gateTimeout=NaN").gateTimeoutMillis == 600000L);

        Options junk = Options.parse("nonsense,color=red,gateExpire=maybe,timeline=sometimes");
        check("options: junk is reported, defaults stay", junk.timeline && !junk.expireExit && junk.problems.size() == 4);

        check("options: value may contain =", Options.parse("gate=a=b,gatePort=9").gateToken.equals("a=b"));

        Options frames = Options.parse("frames=C:\\x y\\frames=1.txt,timeline=off");
        check("options: frames path, may hold = and spaces", "C:\\x y\\frames=1.txt".equals(frames.framesFile)
                && !frames.timeline && frames.problems.isEmpty());
        check("options: no frames option means no meter", Options.parse(null).framesFile == null
                && Options.parse("timeline=on").framesFile == null);
        Options noPath = Options.parse("frames=");
        check("options: frames without a path is reported", noPath.framesFile == null && noPath.problems.size() == 1);
    }

    // ---- transformer, classes that must not change ----

    private static void otherClassesAreLeftAlone() throws Exception {
        ByteArrayOutputStream captured = new ByteArrayOutputStream();
        PrintStream oldOut = System.out;
        PrintStream oldErr = System.err;
        System.setOut(new PrintStream(captured, true));
        System.setErr(new PrintStream(captured, true));
        Transformer transformer = new Transformer(new Timeline(false), false, true);
        List<String> unchanged = new ArrayList<String>();
        try {
            byte[] bytes = glfwBytes();
            for (String name : new String[] {"java/lang/String", "net/minecraft/client/Minecraft",
                "org/lwjgl/glfw/GLFW$Callback", "org/lwjgl/glfw/GLFWX", "org/lwjgl/opengl/DisplayMode",
                "org/lwjgl/glfw", "x", "org/lwjgl/opengl/GL11"}) {
                if (transformer.transform(null, name, null, null, bytes) != null) {
                    unchanged.add(name);
                }
            }
            if (transformer.transform(null, null, null, null, bytes) != null) {
                unchanged.add("<null name>");
            }
        } finally {
            System.setOut(oldOut);
            System.setErr(oldErr);
        }
        check("transform: any other class returns null", unchanged.isEmpty(), unchanged.toString());
        check("transform: any other class prints nothing", captured.size() == 0, captured.toString());
    }

    private static void failureReturnsOriginalBytes() throws Exception {
        ByteArrayOutputStream captured = new ByteArrayOutputStream();
        PrintStream oldErr = System.err;
        System.setErr(new PrintStream(captured, true));
        byte[] garbage = {1, 2, 3, 4, 5};
        byte[] result;
        try {
            result = new Transformer(new Timeline(false), false, true).transform(null, "org/lwjgl/glfw/GLFW", null, null, garbage);
        } finally {
            System.setErr(oldErr);
        }
        check("transform: failure hands back the original bytes", result == garbage);
        String[] lines = captured.toString().trim().split("\\r?\\n");
        check("transform: failure prints exactly one warning", lines.length == 1 && lines[0].startsWith("[portal] warning: "),
                captured.toString());
    }

    // ---- the world that friends can join ----

    private static void worldClasses() throws Exception {
        Transformer transformer = new Transformer(new Timeline(false), false, true, true);
        String listener = "net/minecraft/server/network/ServerConnectionListener";
        String server = "net/minecraft/client/server/IntegratedServer";
        check("world: ordinary classes stay as they are", transformer.transform(null, "net/minecraft/server/MinecraftServer", null, null,
                classBytes("net/minecraft/server/MinecraftServer")) == null && transformer.transform(null, "com/example/Mine", null, null, classBytes(listener)) == null);
        check("world: nothing is touched when it is off", new Transformer(new Timeline(false), false, true).transform(null, listener, null, null, classBytes(listener)) == null);
        byte[] changedListener = transformer.transform(null, listener, null, null, classBytes(listener));
        byte[] changedServer = transformer.transform(null, server, null, null, classBytes(server));
        check("world: both classes are rewritten", changedListener != null && changedServer != null);
        if (changedListener == null || changedServer == null) return;
        check("world: a second pass changes nothing", transformer.transform(null, server, null, null, changedServer) == null
                && transformer.transform(null, listener, null, null, changedListener) == null);
        java.util.Map<String, Integer> listenerHooks = Shape.of(changedListener).hookFlags;
        check("world: the hooks each one needs", Shape.of(changedServer).hookFlags.keySet().toString().equals("[portal$world]")
                && listenerHooks.size() == 3 && listenerHooks.containsKey("portal$bind") && listenerHooks.containsKey("portal$bound")
                && listenerHooks.containsKey("portal$listen0"));
        // the LAN announcer: asks the agent first thing, and does what it did when nobody answers
        String announcer = "net/minecraft/client/server/LanServerPinger";
        byte[] changedAnnouncer = transformer.transform(null, announcer, null, null, classBytes(announcer));
        check("world: the announcer is rewritten", changedAnnouncer != null
                && Shape.of(changedAnnouncer).hookFlags.keySet().toString().equals("[portal$lan]"));
        check("world: the announcer stays as it is when worlds are off",
                new Transformer(new Timeline(false), false, true).transform(null, announcer, null, null, classBytes(announcer)) == null);
        if (changedAnnouncer != null) {
            Class<?> pinger = new Loader().define(announcer.replace('/', '.'), changedAnnouncer);
            Thread thread = (Thread) pinger.getConstructor().newInstance();
            thread.setDaemon(true);
            PrintStream oldOut = System.out;
            System.setOut(new PrintStream(new ByteArrayOutputStream(), true));
            try {
                thread.start();
                Thread.sleep(100);
            } finally {
                System.setOut(oldOut);
            }
            check("world: the announcer still works without the agent", pinger.getField("sent").getInt(thread) > 0 && thread.isAlive());
            thread.interrupt();
            thread.join(2000);
        }
        // without a bridge the hooks stay silent and the game does what it always did
        Loader loader = new Loader();
        loader.define("net.minecraft.server.MinecraftServer$Mode", classBytes("net/minecraft/server/MinecraftServer$Mode"));
        loader.define("net.minecraft.server.MinecraftServer", classBytes("net/minecraft/server/MinecraftServer"));
        Class<?> listens = loader.define(listener.replace('/', '.'), changedListener);
        Class<?> type = loader.define(server.replace('/', '.'), changedServer);
        for (boolean early : new boolean[] {true, false}) {
            Object made = type.getConstructor(boolean.class).newInstance(early);
            Method opener = World.opener(type);
            check("world: the way to open it is found", opener != null && opener.getName().equals("publishServer"));
            Object done = opener.invoke(made, null, false, 4711);
            Object at = type.getField("listener").get(made);
            check("world: behaviour is unchanged", Boolean.TRUE.equals(done) && listens.getField("port").getInt(at) == 4711
                    && listens.getField("address").get(at) == null);
        }
    }

    /**
     * The game's files up to 1.21.11: their stack map frames leave out variables a method no longer needs, "this" too. A
     * hook that reads one at the end makes the JVM refuse the class, and no world opens (Portal 2.2.0 and 2.3.0 did).
     */
    private static void worldForgetsItself() throws Exception {
        Transformer transformer = new Transformer(new Timeline(false), false, true, true);
        String server = "net/minecraft/server/MinecraftServer";
        ClassWriter world = shrunk("xyz", server);
        MethodVisitor make = world.visitMethod(Opcodes.ACC_PUBLIC, "<init>", "(Z)V", null, null);
        make.visitCode();
        make.visitVarInsn(Opcodes.ALOAD, 0);
        make.visitMethodInsn(Opcodes.INVOKESPECIAL, server, "<init>", "()V", false);
        forgetfulEnd(make, 1);
        // so that the class is one the transformer looks at
        MethodVisitor listen = world.visitMethod(Opcodes.ACC_PUBLIC, "l", "(Ljava/net/InetAddress;I)V", null, null);
        listen.visitCode();
        forgetfulEnd(listen, 2);
        world.visitEnd();
        ClassWriter listener = shrunk("xyw", "java/lang/Object");
        make = listener.visitMethod(Opcodes.ACC_PUBLIC, "<init>", "()V", null, null);
        make.visitCode();
        make.visitVarInsn(Opcodes.ALOAD, 0);
        make.visitMethodInsn(Opcodes.INVOKESPECIAL, "java/lang/Object", "<init>", "()V", false);
        make.visitInsn(Opcodes.RETURN);
        make.visitMaxs(1, 1);
        make.visitEnd();
        listener.visitField(Opcodes.ACC_PUBLIC, "p", "I", null, null).visitEnd();
        listen = listener.visitMethod(Opcodes.ACC_PUBLIC | Opcodes.ACC_FINAL | Opcodes.ACC_SYNCHRONIZED, "a", "(Ljava/net/InetAddress;I)V", null,
                new String[] {"java/io/IOException"});
        listen.visitCode();
        listen.visitVarInsn(Opcodes.ALOAD, 0);
        listen.visitVarInsn(Opcodes.ILOAD, 2);
        listen.visitFieldInsn(Opcodes.PUTFIELD, "xyw", "p", "I");
        forgetfulEnd(listen, 2);
        listener.visitEnd();

        Loader loader = new Loader();
        loader.define("net.minecraft.server.MinecraftServer$Mode", classBytes(server + "$Mode"));
        loader.define("net.minecraft.server.MinecraftServer", classBytes(server));
        byte[] changedWorld = transformer.transform(null, "xyz", null, null, world.toByteArray());
        byte[] changedListener = transformer.transform(null, "xyw", null, null, listener.toByteArray());
        check("world: shrunk classes are rewritten", changedWorld != null && changedListener != null);
        if (changedWorld == null || changedListener == null) return;
        try {
            Class<?> made = loader.define("xyz", changedWorld);
            for (boolean way : new boolean[] {true, false}) made.getConstructor(boolean.class).newInstance(way);
            check("world: a world that forgets itself opens", true);
        } catch (Throwable t) {
            check("world: a world that forgets itself opens: " + t, false);
        }
        try {
            Class<?> type = loader.define("xyw", changedListener);
            Object made = type.getConstructor().newInstance();
            Method method = type.getMethod("a", java.net.InetAddress.class, int.class);
            method.invoke(made, null, 4711);
            check("world: a listener that forgets itself listens", type.getField("p").getInt(made) == 4711
                    && java.lang.reflect.Modifier.isFinal(method.getModifiers()) && method.getExceptionTypes().length == 1);
        } catch (Throwable t) {
            check("world: a listener that forgets itself listens: " + t, false);
        }
    }

    private static ClassWriter shrunk(String name, String superName) {
        ClassWriter writer = new ClassWriter(0);
        writer.visit(Opcodes.V1_8, Opcodes.ACC_PUBLIC | Opcodes.ACC_SUPER, name, null, superName, null);
        return writer;
    }

    /** if (var) nop; return; with a frame before the return that knows no variable at all. */
    private static void forgetfulEnd(MethodVisitor code, int var) {
        org.objectweb.asm.Label end = new org.objectweb.asm.Label();
        code.visitVarInsn(Opcodes.ILOAD, var);
        code.visitJumpInsn(Opcodes.IFEQ, end);
        code.visitInsn(Opcodes.NOP);
        code.visitLabel(end);
        code.visitFrame(Opcodes.F_NEW, 0, new Object[0], 0, new Object[0]);
        code.visitInsn(Opcodes.RETURN);
        code.visitMaxs(2, 3);
        code.visitEnd();
    }

    public enum Scope { OFF, LAN }
    public enum Mode { SURVIVAL }
    public static class Oldest { public String shareToLAN(Mode m, boolean c) { return ""; } public String other(String a, boolean b) { return a; } }
    public static class Usual { public boolean a(Mode m, boolean c, int p) { return true; } public boolean b(int x, boolean c, int p) { return true; } public void c(Mode m, boolean c, int p) { } }
    public static class Scoped extends Usual { public boolean open(Scope s, Mode m, boolean c, int p) { return true; } public boolean open(Scope s, int p) { return true; } }
    public static class Newest { public boolean open(Scope s, boolean c, int p) { return true; } public boolean open(Scope s, int p) { return true; } }
    private static void worldShapes() {
        check("world: 1.7.10 to 1.12.2", World.opener(Oldest.class).getName().equals("shareToLAN"));
        check("world: up to 26.1", World.opener(Usual.class).getName().equals("a"));
        check("world: 26.2", World.opener(Scoped.class).getParameterTypes().length == 4);
        check("world: from 26.3", World.opener(Newest.class).getParameterTypes().length == 3);
        check("world: nothing that fits", World.opener(String.class) == null);
    }

    /** Stands in for the class of the game that listens: the method the agent knows it by, and netty's list. */
    public static final class FakeListener {
        private final List<Object> channels = java.util.Collections.synchronizedList(new ArrayList<Object>());
        volatile java.net.ServerSocket socket;
        volatile FakeFuture future;

        public void listen(java.net.InetAddress address, int port) throws java.io.IOException {
            // as the rewritten method does: the address goes through the agent first
            java.net.InetAddress where = FakeWorld.bridge.bind(address, port);
            if (FakeWorld.deaf) {
                where = address;
            }
            FakeWorld.at = where;
            socket = new java.net.ServerSocket(port, 50, where);
            if (!FakeWorld.hidden) {
                future = new FakeFuture(socket);
                channels.add(future);
            }
            // and as it does when it returns
            FakeWorld.bridge.bound(this);
        }
    }

    /**
     * A listener as netty hands it out, future and channel in one. It really accepts: each connection goes
     * through its pipeline as a message, the way netty's server channel hands new connections to the game, and
     * what comes out at the end is what the game would have taken.
     */
    public static final class FakeFuture implements io.netty.channel.ChannelFuture, io.netty.channel.Channel, io.netty.channel.ChannelPipeline,
            io.netty.channel.ChannelHandlerContext {
        private final java.net.ServerSocket socket;
        private volatile io.netty.channel.ChannelHandler first;
        final List<FakeChild> taken = java.util.Collections.synchronizedList(new ArrayList<FakeChild>());

        FakeFuture(java.net.ServerSocket socket) {
            this.socket = socket;
            Thread accepting = new Thread("fake acceptor") {
                @Override public void run() {
                    accept();
                }
            };
            accepting.setDaemon(true);
            accepting.start();
        }

        private void accept() {
            while (!socket.isClosed()) {
                try {
                    FakeChild child = new FakeChild(socket.accept());
                    io.netty.channel.ChannelHandler handler = first;
                    if (handler instanceof io.netty.channel.ChannelInboundHandler) {
                        ((io.netty.channel.ChannelInboundHandler) handler).channelRead(this, child);
                    } else {
                        fireChannelRead(child);
                    }
                } catch (Exception e) {
                    return;
                }
            }
        }

        @Override public io.netty.channel.Channel channel() { return this; }
        @Override public boolean awaitUninterruptibly(long timeoutMillis) { return true; }
        @Override public java.net.SocketAddress localAddress() { return socket.getLocalSocketAddress(); }
        @Override public java.net.SocketAddress remoteAddress() { return null; }
        @Override public io.netty.channel.ChannelPipeline pipeline() { return this; }
        @Override public io.netty.channel.Channel.Unsafe unsafe() { return null; }
        @Override public boolean isOpen() { return !socket.isClosed(); }
        @Override public io.netty.channel.ChannelFuture close() {
            try {
                socket.close();
            } catch (java.io.IOException e) {
                // closed is closed
            }
            return this;
        }
        @Override public io.netty.channel.ChannelHandler get(String name) { return "portal-door".equals(name) ? first : null; }
        @Override public io.netty.channel.ChannelPipeline addFirst(String name, io.netty.channel.ChannelHandler handler) {
            first = handler;
            return this;
        }
        // the end of the pipeline: the game takes the connection
        @Override public io.netty.channel.ChannelHandlerContext fireChannelRead(Object msg) {
            taken.add((FakeChild) msg);
            return this;
        }
        @Override public io.netty.channel.ChannelHandlerContext fireChannelActive() { return this; }
        @Override public io.netty.channel.ChannelHandlerContext fireUserEventTriggered(Object evt) { return this; }
        @Override public io.netty.channel.ChannelHandlerContext fireExceptionCaught(Throwable cause) { return this; }

        /** Whether the game took a connection that comes from this port. */
        boolean took(int from, int waitMs) throws InterruptedException {
            for (int waited = 0; waited <= waitMs; waited += 20) {
                synchronized (taken) {
                    for (FakeChild child : taken) {
                        if (child.socket.getPort() == from) {
                            return true;
                        }
                    }
                }
                Thread.sleep(20);
            }
            return false;
        }
    }

    /** One accepted connection, as netty's channel for it. */
    public static final class FakeChild implements io.netty.channel.Channel, io.netty.channel.Channel.Unsafe {
        final java.net.Socket socket;

        FakeChild(java.net.Socket socket) {
            this.socket = socket;
        }

        @Override public java.net.SocketAddress localAddress() { return socket.getLocalSocketAddress(); }
        @Override public java.net.SocketAddress remoteAddress() { return socket.getRemoteSocketAddress(); }
        @Override public io.netty.channel.ChannelPipeline pipeline() { return null; }
        @Override public io.netty.channel.Channel.Unsafe unsafe() { return this; }
        @Override public boolean isOpen() { return !socket.isClosed(); }
        @Override public io.netty.channel.ChannelFuture close() {
            closeForcibly();
            return null;
        }
        @Override public void closeForcibly() {
            try {
                socket.close();
            } catch (java.io.IOException e) {
                // closed is closed
            }
        }
    }

    public static final class FakeWorld {
        static World bridge;
        static Object given;
        static java.net.InetAddress at;
        static volatile boolean asked;
        // The ways a game could get it wrong. late: it listens only after it said it would. deaf: it listens on
        // every address, whatever the agent told it. hidden: and keeps no list the agent could close it by.
        static boolean late;
        static boolean deaf;
        static boolean hidden;
        // the announcer the game starts after it listens: 0 none, 1 one the agent rewrote, 2 one it did not
        static int pinger;
        static volatile Thread pinging;
        // the game's announcer as it is without the agent's change
        static Class<?> loud;
        final FakeListener listener = new FakeListener();
        public Mode current() { return Mode.SURVIVAL; }
        public FakeListener connection() { return listener; }
        public boolean publish(Mode mode, boolean commands, final int port) {
            given = mode;
            asked = true;
            if (!late) {
                boolean listened = listen(port);
                if (pinger != 0) {
                    try {
                        pinging = pinger == 1 ? new QuietPinger() : (Thread) loud.getConstructor().newInstance();
                    } catch (Exception e) {
                        throw new IllegalStateException(e);
                    }
                    pinging.setDaemon(true);
                    pinging.start();
                }
                return listened && !commands;
            }
            Thread later = new Thread("late listener") {
                @Override public void run() {
                    try {
                        Thread.sleep(300);
                    } catch (InterruptedException e) {
                        return;
                    }
                    listen(port);
                }
            };
            later.setDaemon(true);
            later.start();
            return !commands;
        }
        boolean listen(int port) {
            try {
                listener.listen(null, port);
                return true;
            } catch (java.io.IOException e) {
                return false;
            }
        }
    }

    /** An announcer as the agent leaves it: it asks the agent first, and sends until it is stopped. */
    public static final class QuietPinger extends Thread {
        volatile int sent;

        QuietPinger() {
            super("LanServerPinger #2");
        }

        // what the rewrite adds, and what the agent tells a rewritten announcer by
        static void portal$lan(Object thread) {
            FakeWorld.bridge.announcer(thread);
        }

        @Override
        public void run() {
            portal$lan(this);
            while (!isInterrupted()) {
                sent++;
                try {
                    Thread.sleep(10);
                } catch (InterruptedException e) {
                    return;
                }
            }
        }
    }

    /** One game with the agent in it, and the launcher's end of the line. */
    private static final class Visit {
        final java.net.ServerSocket launcher;
        final java.net.Socket socket;
        final java.io.BufferedReader in;
        final java.io.OutputStream out;
        final World world;
        final FakeWorld game = new FakeWorld();
        final String hello;
        private final java.util.concurrent.CountDownLatch end = new java.util.concurrent.CountDownLatch(1);
        private final Method frame;
        private Thread server;

        Visit(boolean late, boolean deaf, boolean hidden) throws Exception {
            FakeWorld.late = late;
            FakeWorld.deaf = deaf;
            FakeWorld.hidden = hidden;
            FakeWorld.pinger = 0;
            FakeWorld.pinging = null;
            FakeWorld.at = null;
            FakeWorld.given = null;
            FakeWorld.asked = false;
            launcher = new java.net.ServerSocket(0, 1, java.net.InetAddress.getByName("127.0.0.1"));
            launcher.setSoTimeout(5000);
            world = new World("tok", launcher.getLocalPort());
            FakeWorld.bridge = world;
            Thread link = new Thread(world, "link");
            link.setDaemon(true);
            link.start();
            socket = launcher.accept();
            socket.setSoTimeout(8000);
            in = new java.io.BufferedReader(new java.io.InputStreamReader(socket.getInputStream(), "ISO-8859-1"));
            out = socket.getOutputStream();
            frame = World.class.getDeclaredMethod("frame");
            frame.setAccessible(true);
            hello = in.readLine();
        }

        void say(String line) throws Exception {
            out.write((line + "\n").getBytes("ISO-8859-1"));
            out.flush();
        }

        /** The world is made and its thread runs; the line that tells the launcher is the answer. */
        String enter() throws Exception {
            server = new Thread("Server thread") {
                @Override public void run() {
                    try {
                        end.await();
                    } catch (InterruptedException e) {
                        // done
                    }
                }
            };
            server.setDaemon(true);
            world.made(game);
            server.start();
            return in.readLine();
        }

        void frame() throws Exception {
            frame.invoke(world);
        }

        /** The launcher asks, frames go by until the game was asked, and the launcher's answer comes back. */
        String open() throws Exception {
            say("open");
            for (int i = 0; i < 200 && !FakeWorld.asked && !in.ready(); i++) {
                frame();
                Thread.sleep(10);
            }
            return in.readLine();
        }

        /** The world ends, and with it everything of this visit. The line that tells the launcher is the answer. */
        String leave() throws Exception {
            end.countDown();
            server.join(5000);
            String told = in.readLine();
            java.net.ServerSocket listening = game.listener.socket;
            if (listening != null) {
                listening.close();
            }
            socket.close();
            launcher.close();
            return told;
        }
    }

    /** Whether this PC reaches itself at an address other PCs could use; without one, nothing can be seen from outside. */
    private static boolean seesItself() throws Exception {
        java.net.ServerSocket everywhere = new java.net.ServerSocket(0);
        try {
            java.util.Enumeration<java.net.NetworkInterface> cards = java.net.NetworkInterface.getNetworkInterfaces();
            while (cards != null && cards.hasMoreElements()) {
                java.util.Enumeration<java.net.InetAddress> list = cards.nextElement().getInetAddresses();
                while (list.hasMoreElements()) {
                    java.net.InetAddress address = list.nextElement();
                    if (address.isLoopbackAddress() || address.isAnyLocalAddress() || address.isMulticastAddress()) {
                        continue;
                    }
                    java.net.Socket probe = new java.net.Socket();
                    try {
                        probe.connect(new java.net.InetSocketAddress(address, everywhere.getLocalPort()), 300);
                        return true;
                    } catch (java.io.IOException e) {
                        // the next one
                    } finally {
                        probe.close();
                    }
                }
            }
            return false;
        } finally {
            everywhere.close();
        }
    }

    /** The door in front of an open world, and hosting switched off and on again. */
    private static void door(Visit visit, int at) throws Exception {
        java.net.InetAddress here = java.net.InetAddress.getByName("127.0.0.1");
        FakeFuture listening = visit.game.listener.future;
        check("world: the door is up before anybody hears the port", listening != null && listening.get("portal-door") != null);
        if (listening == null) {
            return;
        }
        // somebody else on this PC who found the port
        java.net.Socket stranger = new java.net.Socket(here, at);
        stranger.setSoTimeout(3000);
        int got;
        try {
            got = stranger.getInputStream().read();
        } catch (java.net.SocketTimeoutException e) {
            got = -2;
        } catch (java.io.IOException e) {
            got = -1; // reset: closed as well
        }
        check("world: a connection the launcher did not announce is closed at the door",
                got == -1 && !listening.took(stranger.getLocalPort(), 100), String.valueOf(got));
        stranger.close();

        // the launcher's own, announced beforehand
        java.net.Socket mine = new java.net.Socket();
        mine.bind(new java.net.InetSocketAddress(here, 0));
        visit.say("allow " + mine.getLocalPort());
        check("world: the launcher's own is announced", ("allowed " + mine.getLocalPort()).equals(visit.in.readLine()));
        mine.connect(new java.net.InetSocketAddress(here, at), 3000);
        check("world: and let in", listening.took(mine.getLocalPort(), 3000));
        visit.say("allow nonsense");
        check("world: an announcement that makes no sense is refused", "refused 0".equals(visit.in.readLine()));

        // hosting switched off: the listener and everybody who came in through it
        visit.say("close");
        String closed = visit.in.readLine();
        mine.setSoTimeout(3000);
        int left;
        try {
            left = mine.getInputStream().read();
        } catch (java.net.SocketTimeoutException e) {
            left = -2;
        } catch (java.io.IOException e) {
            left = -1;
        }
        check("world: closes when asked, with the ones who came in", "closed".equals(closed) && !listening.isOpen() && left == -1,
                closed + " " + left);
        mine.close();
        visit.say("allow 4000");
        check("world: nobody is announced while it is closed", "refused 4000".equals(visit.in.readLine()));

        // and on again
        FakeWorld.asked = false;
        String again = visit.open();
        check("world: opens again after it was closed", again != null && again.matches("port [1-9][0-9]*")
                && visit.game.listener.future != listening && visit.game.listener.future.get("portal-door") != null, String.valueOf(again));
    }

    /** The launcher's key comes in a file that only its user can read: read once, and gone. */
    private static void keyFile() throws Exception {
        java.net.InetAddress here = java.net.InetAddress.getByName("127.0.0.1");
        java.io.File key = java.io.File.createTempFile("portal-world", ".key");
        java.io.FileOutputStream write = new java.io.FileOutputStream(key);
        write.write("0123456789abcdefXYZ\n".getBytes("ISO-8859-1"));
        write.close();
        java.net.ServerSocket launcher = new java.net.ServerSocket(0, 1, here);
        launcher.setSoTimeout(5000);
        Thread link = new Thread(new World(null, key.getPath(), launcher.getLocalPort()), "link");
        link.setDaemon(true);
        link.start();
        java.net.Socket socket = launcher.accept();
        socket.setSoTimeout(5000);
        String hello = new java.io.BufferedReader(new java.io.InputStreamReader(socket.getInputStream(), "ISO-8859-1")).readLine();
        check("world: the key is read from its file, and the file is gone", "hello 0123456789abcdefXYZ".equals(hello) && !key.exists(),
                String.valueOf(hello));
        socket.close();
        launcher.close();

        java.io.File bad = java.io.File.createTempFile("portal-world", ".key");
        write = new java.io.FileOutputStream(bad);
        write.write("short".getBytes("ISO-8859-1"));
        write.close();
        launcher = new java.net.ServerSocket(0, 1, here);
        launcher.setSoTimeout(1500);
        PrintStream oldOut = System.out;
        System.setOut(new PrintStream(new ByteArrayOutputStream(), true));
        boolean connected;
        try {
            link = new Thread(new World(null, bad.getPath(), launcher.getLocalPort()), "link");
            link.setDaemon(true);
            link.start();
            link.join(3000);
            try {
                launcher.accept().close();
                connected = true;
            } catch (java.net.SocketTimeoutException e) {
                connected = false;
            }
        } finally {
            System.setOut(oldOut);
            launcher.close();
        }
        check("world: a key that is not one is not used, and is gone as well", !connected && !bad.exists());
    }

    /** A whole visit: the launcher connects, hears about the world, opens it and hears that it ended. */
    private static void worldTalks() throws Exception {
        Visit visit = new Visit(false, false, false);
        check("world: says who it is", "hello tok".equals(visit.hello));
        visit.say("open");
        check("world: there is nothing to open in the menus", "failed no-world".equals(visit.in.readLine()));
        visit.say("could");
        check("world: with no world there is no way in", "cannot no-world".equals(visit.in.readLine()));
        check("world: is announced to the launcher", "world open".equals(visit.enter()));
        visit.say("could");
        check("world: says that it could be opened, and opens nothing for that", "can".equals(visit.in.readLine()) && !FakeWorld.asked);
        visit.frame();
        check("world: stays closed until the launcher asks", !FakeWorld.asked);
        String answer = visit.open();
        check("world: opens on this PC only, with its own game mode", answer != null && answer.matches("port [1-9][0-9]*")
                && FakeWorld.at != null && FakeWorld.at.isLoopbackAddress() && FakeWorld.given == Mode.SURVIVAL, String.valueOf(answer));
        visit.say("open");
        check("world: is opened once", String.valueOf(answer).equals(visit.in.readLine()));
        if (answer != null && answer.matches("port [1-9][0-9]*")) {
            door(visit, Integer.parseInt(answer.substring(5)));
        }
        check("world: its end is told", "world closed".equals(visit.leave()));

        // a mod can enter the next world while the one before is still being saved
        visit = new Visit(false, false, false);
        visit.enter();
        final java.util.concurrent.CountDownLatch saved = new java.util.concurrent.CountDownLatch(1);
        Thread next = new Thread("Server thread") {
            @Override public void run() {
                try {
                    saved.await();
                } catch (InterruptedException e) {
                    // done
                }
            }
        };
        next.setDaemon(true);
        visit.world.made(new FakeWorld());
        next.start();
        String first = visit.in.readLine();
        check("world: the one before ends when the next is entered", "world closed".equals(first), String.valueOf(first));
        check("world: and then the next one is told", "world closed".equals(first) && "world open".equals(visit.in.readLine()));
        saved.countDown();
        visit.leave();

        // the player opened it to the network with Open to LAN: left alone, and not used
        visit = new Visit(false, false, false);
        visit.enter();
        check("world: what a player opens themselves is left alone", visit.world.bind(null, 25565) == null);
        visit.world.bound(visit.game.listener);
        visit.say("could");
        check("world: one the player opened to the network is no way in, before anybody asks", "cannot lan-open".equals(visit.in.readLine()));
        answer = visit.open();
        check("world: one the player opened to the network is not used", "failed lan-open".equals(answer) && !FakeWorld.asked, String.valueOf(answer));
        visit.leave();

        // an announcer the agent rewrote stops before it says anything, one it did not makes the opening fail
        FakeWorld.loud = new Loader().define("net.minecraft.client.server.LanServerPinger", classBytes("net/minecraft/client/server/LanServerPinger"));
        visit = new Visit(false, false, false);
        FakeWorld.pinger = 1;
        visit.enter();
        answer = visit.open();
        Thread pinging = FakeWorld.pinging;
        check("world: the rewritten announcer says nothing", answer != null && answer.startsWith("port ") && pinging != null
                && ((QuietPinger) pinging).sent == 0, String.valueOf(answer));
        visit.leave();
        visit = new Visit(false, false, false);
        FakeWorld.pinger = 2;
        visit.enter();
        answer = visit.open();
        pinging = FakeWorld.pinging;
        if (pinging != null) {
            pinging.join(2000);
        }
        check("world: one that was not rewritten is stopped, and the world is not used", "failed announced".equals(answer)
                && pinging != null && !pinging.isAlive() && visit.game.listener.socket.isClosed(), String.valueOf(answer));
        FakeWorld.asked = false;
        visit.say("open");
        check("world: and that holds for the rest of the world", "failed announced".equals(visit.in.readLine()) && !FakeWorld.asked);
        visit.leave();

        keyFile();

        // this one starts to listen only after the call that asked for it has returned
        visit = new Visit(true, false, false);
        visit.enter();
        answer = visit.open();
        check("world: a game that listens late stays on this PC too", answer != null && answer.matches("port [1-9][0-9]*")
                && FakeWorld.at != null && FakeWorld.at.isLoopbackAddress(), String.valueOf(answer));
        visit.leave();

        visit = new Visit(false, true, false);
        visit.enter();
        answer = visit.open();
        check("world: one that listens on the network is closed again and not used", "failed not-local".equals(answer)
                && visit.game.listener.socket != null && visit.game.listener.socket.isClosed(), String.valueOf(answer));
        FakeWorld.asked = false;
        visit.say("open");
        check("world: and is not opened again in this world", "failed not-local".equals(visit.in.readLine()) && !FakeWorld.asked);
        visit.leave();

        boolean seen = seesItself();
        visit = new Visit(false, true, true);
        visit.enter();
        answer = visit.open();
        check("world: one that cannot be closed is not used either" + (seen ? "" : " (not tried: this PC has no network to be seen from)"),
                !seen || "failed exposed".equals(answer), String.valueOf(answer));
        visit.leave();
    }

    // ---- transformer, the two target classes ----

    private static void instrumentation(String className, int version, boolean frameHooks) throws Exception {
        String label = className.substring(className.lastIndexOf('/') + 1) + " v" + (version & 0xFFFF)
                + (frameHooks ? "" : " without frame hooks");
        byte[] original = retarget(classBytes(className), version);
        Transformer transformer = new Transformer(new Timeline(false), false, frameHooks);

        byte[] changed = transformer.transform(null, className, null, null, original);
        check("transform " + label + ": class is rewritten", changed != null && !Arrays.equals(changed, original));
        if (changed == null) {
            return;
        }

        boolean glfw = className.endsWith("GLFW");
        String createName = glfw ? "glfwCreateWindow" : "create";
        String frameName = glfw ? "glfwSwapBuffers" : "update";
        Shape shape = Shape.of(changed);
        Shape before = Shape.of(original);

        check("transform " + label + ": hook methods are private static synthetic",
                shape.hookFlags.get("portal$windowCreate") != null
                        && (shape.hookFlags.get("portal$windowCreate") & (Opcodes.ACC_PRIVATE | Opcodes.ACC_STATIC | Opcodes.ACC_SYNTHETIC))
                        == (Opcodes.ACC_PRIVATE | Opcodes.ACC_STATIC | Opcodes.ACC_SYNTHETIC)
                        && (shape.hookFlags.containsKey("portal$frame") == frameHooks));
        check("transform " + label + ": only the hooks were added",
                shape.methodCount == before.methodCount + (frameHooks ? 2 : 1) && shape.fieldCount == before.fieldCount);
        check("transform " + label + ": every create method starts with the hook call",
                shape.firstCallOf(createName, "portal$windowCreate") == before.countOf(createName) && before.countOf(createName) > 0);
        // Display.update() calls update(true), so only update(boolean) is hooked or a frame would count twice
        check("transform " + label + ": every frame method starts with the hook call or is untouched",
                frameHooks
                        ? shape.firstCallOf(frameName, "portal$frame") == (glfw ? before.countOf(frameName) : 1)
                        : shape.firstCallOf(frameName, "portal$frame") == 0);

        check("transform " + label + ": second pass changes nothing", transformer.transform(null, className, null, null, changed) == null);

        // load it with the verifier on and run it: the hook has no bridge here and must stay silent
        Class<?> loaded = new Loader().define(className.replace('/', '.'), changed);
        PrintStream oldOut = System.out;
        System.setOut(new PrintStream(new ByteArrayOutputStream(), true));
        try {
            Object result = null;
            if (glfw) {
                result = loaded.getMethod("glfwCreateWindow", int.class, int.class, CharSequence.class, long.class, long.class)
                        .invoke(null, 1, 1, "t", 0L, 0L);
                Method swap = loaded.getMethod("glfwSwapBuffers", long.class);
                swap.invoke(null, 1L);
                swap.invoke(null, 1L);
                check("transform " + label + ": behaviour is unchanged", Long.valueOf(42L).equals(result)
                        && Integer.valueOf(2).equals(loaded.getMethod("swaps").invoke(null)));
            } else {
                loaded.getMethod("create").invoke(null);
                loaded.getMethod("update").invoke(null);
                loaded.getMethod("update", boolean.class).invoke(null, true);
                check("transform " + label + ": behaviour is unchanged", true);
            }
        } catch (Throwable t) {
            check("transform " + label + ": behaviour is unchanged", false, t.toString());
        } finally {
            System.setOut(oldOut);
        }
    }

    /**
     * With worlds on, the reading of the window's events gets a hook of its own: glfwPollEvents, which Mojang's
     * OpenGL and Vulkan backends both call every frame, and Display.update(boolean) on LWJGL 2, after the frame hook.
     */
    private static void pollHooks(int version) throws Exception {
        Transformer transformer = new Transformer(new Timeline(false), false, true, true);
        byte[] glfw = transformer.transform(null, "org/lwjgl/glfw/GLFW", null, null, retarget(classBytes("org/lwjgl/glfw/GLFW"), version));
        byte[] display = transformer.transform(null, "org/lwjgl/opengl/Display", null, null,
                retarget(classBytes("org/lwjgl/opengl/Display"), version));
        String label = " v" + (version & 0xFFFF);
        check("poll" + label + ": both classes are rewritten", glfw != null && display != null);
        if (glfw == null || display == null) {
            return;
        }
        Shape g = Shape.of(glfw);
        Shape d = Shape.of(display);
        check("poll" + label + ": glfwPollEvents starts with the hook", g.hookFlags.containsKey("portal$poll")
                && g.firstCallOf("glfwPollEvents", "portal$poll") == 1 && g.firstCallOf("glfwSwapBuffers", "portal$frame") == 1);
        check("poll" + label + ": Display.update(boolean) has the frame hook first, then this one",
                d.hookFlags.containsKey("portal$poll") && d.hookFlags.containsKey("portal$frame") && d.firstCallOf("update", "portal$frame") == 1);
        check("poll" + label + ": nothing without worlds", !Shape.of(new Transformer(new Timeline(false), false, true)
                .transform(null, "org/lwjgl/glfw/GLFW", null, null, classBytes("org/lwjgl/glfw/GLFW"))).hookFlags.containsKey("portal$poll"));
        PrintStream oldOut = System.out;
        System.setOut(new PrintStream(new ByteArrayOutputStream(), true));
        try {
            Class<?> g2 = new Loader().define("org.lwjgl.glfw.GLFW", glfw);
            g2.getMethod("glfwPollEvents").invoke(null);
            Class<?> d2 = new Loader().define("org.lwjgl.opengl.Display", display);
            d2.getMethod("update", boolean.class).invoke(null, true);
            check("poll" + label + ": both still run without a bridge", true);
        } catch (Throwable t) {
            check("poll" + label + ": both still run without a bridge", false, t.toString());
        } finally {
            System.setOut(oldOut);
        }
    }

    /** The window of 26.3 and later. */
    private static void sdlHooks() throws Exception {
        Transformer transformer = new Transformer(new Timeline(false), false, true, true);
        byte[] video = transformer.transform(null, "org/lwjgl/sdl/SDLVideo", null, null, classBytes("org/lwjgl/sdl/SDLVideo"));
        byte[] events = transformer.transform(null, "org/lwjgl/sdl/SDLEvents", null, null, classBytes("org/lwjgl/sdl/SDLEvents"));
        check("sdl: both classes are rewritten", video != null && events != null);
        if (video == null || events == null) {
            return;
        }
        Shape v = Shape.of(video);
        Shape e = Shape.of(events);
        check("sdl: the window, the frame and the events each start with their hook", v.firstCallOf("SDL_CreateWindow", "portal$windowCreate") == 1
                && v.firstCallOf("SDL_GL_SwapWindow", "portal$frame") == 1 && e.firstCallOf("SDL_PollEvent", "portal$poll") == 1);
        check("sdl: nothing else", !v.hookFlags.containsKey("portal$poll") && !e.hookFlags.containsKey("portal$frame") && !e.hookFlags.containsKey("portal$windowCreate"));
        Class<?> loaded = new Loader().define("org.lwjgl.sdl.SDLEvents", events);
        check("sdl: it still runs without a bridge", Boolean.TRUE.equals(loaded.getMethod("SDL_PollEvent", Object.class).invoke(null, "event")));
    }

    /** Class bytes of the fake game class, with the class version and frames adapted. */
    private static byte[] retarget(byte[] bytes, final int version) {
        ClassReader reader = new ClassReader(bytes);
        ClassWriter writer = new ClassWriter(0);
        // classes before version 50 carry no stack map frames at all
        reader.accept(new ClassVisitor(Opcodes.ASM9, writer) {
            @Override
            public void visit(int v, int access, String name, String signature, String superName, String[] interfaces) {
                super.visit(version, access, name, signature, superName, interfaces);
            }
        }, version < Opcodes.V1_6 ? ClassReader.SKIP_FRAMES : 0);
        return writer.toByteArray();
    }

    private static byte[] glfwBytes() throws Exception {
        return classBytes("org/lwjgl/glfw/GLFW");
    }

    private static byte[] classBytes(String name) throws Exception {
        return Files.readAllBytes(new File(gameDir, name + ".class").toPath());
    }

    private static final class Loader extends ClassLoader {
        Loader() {
            super(UnitMain.class.getClassLoader());
        }

        Class<?> define(String name, byte[] bytes) {
            return defineClass(name, bytes, 0, bytes.length);
        }
    }

    /** What a class looks like from the outside, read with the unrelocated ASM. */
    private static final class Shape {
        int methodCount;
        int fieldCount;
        final java.util.Map<String, Integer> hookFlags = new java.util.HashMap<String, Integer>();
        // method name to the target of its first instruction, one entry per overload
        final List<String[]> firstCalls = new ArrayList<String[]>();

        static Shape of(byte[] bytes) {
            final Shape shape = new Shape();
            new ClassReader(bytes).accept(new ClassVisitor(Opcodes.ASM9) {
                private String owner;

                @Override
                public void visit(int version, int access, String name, String signature, String superName, String[] interfaces) {
                    owner = name;
                }

                @Override
                public org.objectweb.asm.FieldVisitor visitField(int access, String name, String descriptor, String signature, Object value) {
                    shape.fieldCount++;
                    return null;
                }

                @Override
                public MethodVisitor visitMethod(int access, final String name, String descriptor, String signature, String[] exceptions) {
                    shape.methodCount++;
                    if (name.startsWith("portal$")) {
                        shape.hookFlags.put(name, access);
                    }
                    final String[] entry = {name, null};
                    shape.firstCalls.add(entry);
                    return new MethodVisitor(Opcodes.ASM9) {
                        @Override
                        public void visitMethodInsn(int opcode, String o, String n, String d, boolean itf) {
                            if (entry[1] == null) {
                                entry[1] = opcode == Opcodes.INVOKESTATIC && o.equals(owner) ? n : "other";
                            }
                        }

                        @Override
                        public void visitInsn(int opcode) {
                            if (entry[1] == null) {
                                entry[1] = "insn";
                            }
                        }

                        @Override
                        public void visitFieldInsn(int opcode, String o, String n, String d) {
                            if (entry[1] == null) {
                                entry[1] = "field";
                            }
                        }

                        @Override
                        public void visitVarInsn(int opcode, int var) {
                            if (entry[1] == null) {
                                entry[1] = "var";
                            }
                        }

                        @Override
                        public void visitJumpInsn(int opcode, org.objectweb.asm.Label label) {
                            if (entry[1] == null) {
                                entry[1] = "jump";
                            }
                        }
                    };
                }
            }, ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
            return shape;
        }

        int countOf(String method) {
            int n = 0;
            for (String[] entry : firstCalls) {
                if (entry[0].equals(method)) {
                    n++;
                }
            }
            return n;
        }

        int firstCallOf(String method, String hook) {
            int n = 0;
            for (String[] entry : firstCalls) {
                if (entry[0].equals(method) && hook.equals(entry[1])) {
                    n++;
                }
            }
            return n;
        }
    }

    // ---- timeline events from class names ----

    private static void timelineEvents() throws Exception {
        byte[] none = new byte[] {0};
        final ClassLoader system = ClassLoader.getSystemClassLoader();
        final ClassLoader other = new ClassLoader(null) {
        };

        for (String title : new String[] {"net/minecraft/client/gui/screens/TitleScreen", "net/minecraft/class_442",
            "net/minecraft/client/gui/screen/MainMenuScreen", "net/minecraft/client/gui/GuiMainMenu"}) {
            check("timeline: title screen name " + title, run(system, none, title).contains("title-screen"));
        }
        for (String notTitle : new String[] {"net/minecraft/client/gui/screen/TitleScreen", "net/minecraft/class_443",
            "net/minecraft/client/gui/screens/TitleScreenX", "com/example/TitleScreen"}) {
            check("timeline: not a title screen name " + notTitle, !run(system, none, notTitle).contains("title-screen"));
        }

        check("timeline: vanilla main fires main-class and loader-ready",
                run(system, none, "net/minecraft/client/main/Main").equals(Arrays.asList("main-class", "loader-ready")));
        check("timeline: modded main classes fire main-class",
                run(system, none, "net/fabricmc/loader/impl/launch/knot/KnotClient").equals(Arrays.asList("main-class"))
                        && run(system, none, "org/quiltmc/loader/impl/launch/knot/KnotClient").equals(Arrays.asList("main-class"))
                        && run(system, none, "cpw/mods/bootstraplauncher/BootstrapLauncher").equals(Arrays.asList("main-class"))
                        && run(system, none, "net/minecraft/launchwrapper/Launch").equals(Arrays.asList("main-class")));

        Timeline timeline = new Timeline(true);
        Transformer transformer = new Transformer(timeline, true, true);
        List<String> seen = new ArrayList<String>();
        ByteArrayOutputStream captured = new ByteArrayOutputStream();
        PrintStream oldOut = System.out;
        System.setOut(new PrintStream(captured, true));
        try {
            transformer.transform(system, "net/fabricmc/loader/impl/launch/knot/KnotClient", null, null, none);
            transformer.transform(system, "net/minecraft/client/EarlyProbe", null, null, none);
            seen.add("after system-defined probe: " + timeline.fired(Timeline.LOADER_READY));
            transformer.transform(other, "net/minecraft/client/main/Main", null, null, none);
            seen.add("after game loader: " + timeline.fired(Timeline.LOADER_READY));
            transformer.transform(other, "net/minecraft/client/Minecraft", null, null, none);
            transformer.transform(system, "net/fabricmc/loader/impl/launch/knot/KnotClient", null, null, none);
        } finally {
            System.setOut(oldOut);
        }
        check("timeline: with a mod loader only a game loader makes loader-ready",
                seen.equals(Arrays.asList("after system-defined probe: false", "after game loader: true")), seen.toString());
        String[] lines = captured.toString().trim().split("\\r?\\n");
        boolean format = true;
        for (String line : lines) {
            format &= line.matches("\\[portal\\] [a-z-]+ \\d+");
        }
        check("timeline: markers are exactly [portal] name millis, once each", format && lines.length == 2
                && lines[0].startsWith("[portal] main-class ") && lines[1].startsWith("[portal] loader-ready "), captured.toString());
    }

    /** Event names printed when the transformer is shown one class. */
    private static List<String> run(ClassLoader loader, byte[] bytes, String name) {
        ByteArrayOutputStream captured = new ByteArrayOutputStream();
        PrintStream oldOut = System.out;
        System.setOut(new PrintStream(captured, true));
        try {
            new Transformer(new Timeline(true), true, true).transform(loader, name, null, null, bytes);
        } finally {
            System.setOut(oldOut);
        }
        List<String> events = new ArrayList<String>();
        for (String line : captured.toString().split("\\r?\\n")) {
            String[] parts = line.split(" ");
            if (parts.length == 3 && parts[0].equals("[portal]")) {
                events.add(parts[1]);
            }
        }
        return events;
    }

    private static void check(String name, boolean condition) {
        check(name, condition, "");
    }

    private static void check(String name, boolean condition, String detail) {
        if (condition) {
            passed++;
            System.out.println("PASS " + name);
        } else {
            failed++;
            System.out.println("FAIL " + name + (detail.isEmpty() ? "" : ": " + detail));
        }
    }
}
