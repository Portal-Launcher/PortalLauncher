// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.stats;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.lang.instrument.Instrumentation;
import java.lang.invoke.MethodHandle;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.URL;
import java.time.Instant;
import java.util.Date;
import java.util.Map;
import java.util.Random;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.Executor;

/**
 * The agent's one thread. It waits for the game, then once a second looks at whether the game is connected to a
 * server, and when it is: asks the server for the player's statistics at the times in the README, copies what the
 * game holds, and writes the server's file.
 *
 * What it looks at it reads from the game's fields without stopping the game (a read of a reference, nothing more).
 * The two things that have to happen on the game's own thread are handed to it through the game's task queue, the
 * one the game uses itself ({@code Minecraft} is an {@link Executor}): copying the numbers (a copy of a few thousand
 * references, tens of microseconds, once a minute) and sending the request (one packet, every two hours). Everything
 * else (turning the numbers into text, the files) is done here.
 *
 * Any failure in the game, wherever it happens, switches the agent off for the rest of the session ({@link #off}) and
 * writes one line to {@code agent.log} in the agent's folder. A file that cannot be written just now is not one: it is
 * tried again. Nothing is ever printed to the game's output.
 */
final class Watch implements Runnable {
    // When the server is asked: see README.md, "What the agent sends". These are the only numbers that decide it.
    static final long FIRST_AFTER = 45_000, FIRST_SPREAD = 45_000; // 45 to 90 seconds after the player is in the world
    static final long EVERY = 2 * 3600_000L, JITTER = 10 * 60_000L; // then every 2 hours, give or take 10 minutes
    static final long NEVER_WITHIN = 30 * 60_000L; // and never twice in 30 minutes for the same server
    static final long COPY_EVERY = 60_000; // what the game holds is copied once a minute while in a world
    static final long COPY_AFTER_ASK = 5_000, COPY_AGAIN = 30_000; // and soon after an answer is due

    static final String STATS_SCREEN = "net/minecraft/client/gui/screens/achievement/StatsScreen";
    static final String COMMAND = "net/minecraft/network/protocol/game/ServerboundClientCommandPacket";

    /** The whole agent. Once true it stays true until the game ends. */
    static volatile boolean off;
    private static volatile String offWhy;

    private final Instrumentation inst;
    private final StatsAgent.Options options;
    private final Random random = new Random();
    final ConcurrentLinkedQueue<Copy> copies = new ConcurrentLinkedQueue<>();

    Game game;
    Object mc;
    Executor gameThread;
    Disk disk;
    private Session session; // the connection now
    private volatile Session last; // the newest session whose last copy is not written yet
    private String statsScreen;
    private long nextTry; // when files that could not be written are tried again; 0 when there are none

    /** The times of the schedule, all of them 1000 times shorter with the {@code quick} option (the checks use it). */
    private final long q, firstAfter, firstSpread, every, jitterMs, neverWithin, copyEvery, copyAfterAsk, copyAgainAfter;

    Watch(Instrumentation inst, StatsAgent.Options options) {
        this.inst = inst;
        this.options = options;
        q = options.quick ? 1000 : 1;
        firstAfter = FIRST_AFTER / q;
        firstSpread = FIRST_SPREAD / q;
        every = EVERY / q;
        jitterMs = JITTER / q;
        neverWithin = NEVER_WITHIN / q;
        copyEvery = COPY_EVERY / q;
        copyAfterAsk = COPY_AFTER_ASK / q;
        copyAgainAfter = COPY_AGAIN / q;
        Game.Initiated.againAfterNs = Game.Initiated.AGAIN_AFTER_NS / q;
    }

    /** One connection to one server: from the moment the game has it until it is gone. */
    static final class Session {
        final Object connection;
        String ignored; // why nothing is kept for this one, or null
        String kind, id, host, uuid;
        long inWorldSince, nextAsk, nextCopy, copyAt, copyAgain;
        boolean statsOpen, ended, done;
        volatile Object counter, advancements; // what was copied from last, for the copy after leaving
        String lastText;

        Session(Object connection) {
            this.connection = connection;
        }
    }

    /** What the game's thread copied: the statistics and advancement objects, as they were. */
    static final class Copy {
        final Session session;
        final long at;
        Object[] statKeys = new Object[0], advKeys = new Object[0], advValues = new Object[0];
        int[] statValues = new int[0];

        Copy(Session session, long at) {
            this.session = session;
            this.at = at;
        }
    }

    @Override
    public void run() {
        try {
            Thread render = waitForGame();
            if (render == null || !setUp(render))
                return;
            Runtime.getRuntime().addShutdownHook(new Thread(new Runnable() {
                @Override
                public void run() {
                    atExit();
                }
            }, "Portal stats, last copy"));
            while (!off) {
                synchronized (this) {
                    tick(System.currentTimeMillis());
                    drain();
                    if ("watch".equals(options.fail) && last != null)
                        throw new NoSuchFieldError("made on purpose by the check");
                }
                Thread.sleep(Math.max(5, 1000 / q));
            }
        } catch (InterruptedException e) {
            return;
        } catch (Throwable t) {
            fail("watch", t);
        } finally {
            if (off && offWhy != null && disk != null) {
                disk.log("off: " + offWhy);
                offWhy = null;
            }
        }
    }

    // Waiting for the game

    /**
     * Minecraft names its main thread "Render thread" right before it makes the game (every version from 1.14).
     * Seen twice, two seconds apart, the game's main class is loaded and its instance on the way.
     */
    private Thread waitForGame() throws InterruptedException {
        Thread seen = null;
        for (;;) {
            Thread now = thread("Render thread");
            if (now != null && now == seen)
                return now;
            seen = now;
            Thread.sleep(Math.max(5, 2000 / q));
        }
    }

    static Thread thread(String name) {
        ThreadGroup g = Thread.currentThread().getThreadGroup();
        while (g.getParent() != null)
            g = g.getParent();
        Thread[] all = new Thread[g.activeCount() + 16];
        int n = g.enumerate(all, true);
        for (int i = 0; i < n; i++) {
            if (name.equals(all[i].getName()))
                return all[i];
        }
        return null;
    }

    private boolean setUp(Thread render) throws Throwable {
        File dir = options.dir != null ? options.dir : new File(System.getProperty("user.dir", "."), ".portal/stats");
        disk = new Disk(dir);
        ClassLoader loader = render.getContextClassLoader();
        if (loader == null)
            loader = ClassLoader.getSystemClassLoader();
        String version = version(loader);
        if (version == null)
            version = version(ClassLoader.getSystemClassLoader());
        if (version == null)
            return stop("the game's version.json was not found");
        if (!playedFrom(version, PLAYED_FROM))
            return stop("Minecraft " + version + " is older than the versions played with the agent");
        InputStream table = Watch.class.getResourceAsStream("/portal-stats/names.txt");
        Names names = Names.read(table, version);
        if (names == null)
            return stop("Minecraft " + version + " is not one the agent knows");
        // The Minecraft class is loaded by now; give it a minute in case a loader is slow to get there.
        for (int i = 0; game == null && i < 30; i++) {
            game = Game.find(names, loader, inst);
            if (game == null && loader != ClassLoader.getSystemClassLoader())
                game = Game.find(names, ClassLoader.getSystemClassLoader(), inst);
            if (game == null)
                Thread.sleep(2000);
        }
        if (game == null)
            return stop("Minecraft " + version + " runs with names the agent does not know");
        // Under Forge and NeoForge only the versions played in the real-game check: which of the two it is, from a class
        // each has loaded by now in the game's own loader (nothing is loaded for it).
        ClassLoader own = game.minecraft.getClassLoader();
        if (modLauncher(own == null ? null : own.getClass().getName(), game.classNaming, game.memberNaming)) {
            String brand = own == null ? null
                : Game.loaded(own, NEOFORGE_MARK.replace('.', '/')) != null ? "neoforge"
                : Game.loaded(own, FORGE_MARK.replace('.', '/')) != null ? "forge" : null;
            if (!moddedPlayed(brand, version))
                return stop((brand == null ? "a modlauncher game" : brand) + " " + version + " is not checked yet");
        }
        for (int i = 0; mc == null && i < 60; i++) {
            mc = Game.call(game.handle("mc.instance"));
            if (mc == null)
                Thread.sleep(1000);
        }
        if (!(mc instanceof Executor))
            return stop("the game is not what the agent expects");
        gameThread = (Executor) mc;
        statsScreen = game.names.knows(STATS_SCREEN) ? game.runtimeName(STATS_SCREEN) : null;
        game.allowLoading(COMMAND, COMMAND + "$Action");
        // the agent's own classes the game's thread runs, loaded now rather than in the middle of a frame
        Class.forName(OnGame.class.getName(), true, Watch.class.getClassLoader());
        Class.forName(Copy.class.getName(), true, Watch.class.getClassLoader());
        if (options.dir == null && game.has("mc.gameDirectory")) {
            MethodHandle h = game.handle("mc.gameDirectory");
            Object d = h == null ? null : Game.call(h, mc);
            if (d instanceof File)
                disk = new Disk(new File((File) d, ".portal/stats"));
            else if (d instanceof java.nio.file.Path)
                disk = new Disk(new File(((java.nio.file.Path) d).toFile(), ".portal/stats"));
        }
        disk.readState();
        return true;
    }

    /** The id in the game's version.json, the file the game reads its own version from. */
    static String version(ClassLoader loader) {
        try {
            URL url = loader.getResource("version.json");
            if (url == null)
                return null;
            InputStream in = url.openStream();
            try {
                byte[] buf = new byte[64 * 1024];
                int n = 0;
                for (int r; n < buf.length && (r = in.read(buf, n, buf.length - n)) > 0;)
                    n += r;
                return versionId(new String(buf, 0, n, "UTF-8"));
            } finally {
                in.close();
            }
        } catch (Exception e) {
            return null;
        }
    }

    static String versionId(String json) {
        java.util.regex.Matcher m = java.util.regex.Pattern.compile("\"id\"\\s*:\\s*\"([^\"\\\\]{1,64})\"").matcher(json);
        return m.find() ? m.group(1) : null;
    }

    // Each second

    void tick(long now) throws Throwable {
        MethodHandle connected = game.handle("mc.connection"), playing = game.handle("mc.player");
        if (connected == null || playing == null)
            return; // the game has not loaded its connection classes yet: it has not been on a server
        Object connection = Game.call(connected, mc);
        if (session != null && session.connection != connection) {
            end(session);
            session = null;
        }
        if (connection == null)
            return;
        if (session == null) {
            session = begin(connection);
            if (session == null)
                return; // not decided yet: a class it needs is not loaded so far
            last = session.ignored == null ? session : last;
        }
        Session s = session;
        if (s.ignored != null)
            return;
        Object player = Game.call(playing, mc);
        if (player == null) {
            s.inWorldSince = 0;
            return;
        }
        if (s.inWorldSince == 0) {
            s.inWorldSince = now;
            if (s.nextAsk == 0)
                s.nextAsk = firstAsk(disk.lastAsked(s.id), now);
            s.nextCopy = now + copyAfterAsk;
        }

        // The player's own Statistics screen asks the server too: that answer is copied, and it counts as asking.
        if (statsScreen != null && game.has("mc.screen")) {
            MethodHandle h = game.handle("mc.screen");
            Object screen = h == null ? null : Game.call(h, mc);
            boolean open = screen != null && screen.getClass().getName().equals(statsScreen);
            if (open && !s.statsOpen) {
                try {
                    disk.asked(s.id, now);
                } catch (IOException e) {
                    s.nextAsk = now + every + jitter(); // not on disk, so remembered here
                }
                s.copyAt = now + 3000 / q;
            } else if (!open && s.statsOpen) {
                s.copyAt = now;
            }
            s.statsOpen = open;
        }

        if (options.requests && now >= s.nextAsk)
            ask(s, now);

        boolean copy = now >= s.nextCopy;
        if (s.copyAt > 0 && now >= s.copyAt) {
            copy = true;
            s.copyAt = 0;
        }
        if (s.copyAgain > 0 && now >= s.copyAgain) {
            copy = true;
            s.copyAgain = 0;
        }
        if (copy && copyReady()) {
            s.nextCopy = now + copyEvery;
            post(s, false);
        }
    }

    /** When to ask first in this session: 45 to 90 s in, or once 30 minutes have passed since this server was asked. */
    long firstAsk(long lastAsked, long now) {
        if (lastAsked > now + (86400_000L / q))
            lastAsked = 0; // a clock that jumped back a day or more: what was written is no guide
        long soonest = now + firstAfter;
        if (lastAsked > 0 && now - lastAsked < neverWithin)
            soonest = Math.max(soonest, lastAsked + neverWithin);
        return soonest + (long) (random.nextDouble() * firstSpread);
    }

    /** The player asked at {@code last}: the next is 2 hours after that, and never sooner than a first ask. */
    long after(long last, long now) {
        return Math.max(last + every + jitter(), now + firstAfter);
    }

    long jitter() {
        return (long) ((random.nextDouble() * 2 - 1) * jitterMs);
    }

    private void ask(Session s, long now) throws Throwable {
        long last = disk.lastAsked(s.id);
        if (last > 0 && now - last < neverWithin && last <= now + (86400_000L / q)) {
            s.nextAsk = after(last, now);
            return;
        }
        if (game.handle("command.new") == null || game.handle("action.requestStats") == null
            || game.handle(game.either("listener.send", "common.send")) == null)
            return; // not loaded yet; next second
        // Written down before it is sent: while this cannot be kept, nothing is sent.
        try {
            disk.asked(s.id, now);
        } catch (IOException e) {
            s.nextAsk = now + copyEvery;
            return;
        }
        s.nextAsk = now + every + jitter();
        s.copyAt = now + copyAfterAsk;
        s.copyAgain = now + copyAgainAfter;
        post(s, true);
    }

    private boolean copyReady() throws Throwable {
        return game.handle("player.stats") != null && game.handle("counter.stats") != null
            && game.handle("listener.advancements") != null && game.handle("advancements.progress") != null;
    }

    /** A new connection: is it one to keep? Null while that cannot be told yet. */
    private Session begin(Object connection) throws Throwable {
        Session s = new Session(connection);
        MethodHandle local = game.handle(require(game.either("mc.isLocalServer", "mc.hasSingleplayerServer")));
        if (local == null)
            return null;
        if (Boolean.TRUE.equals(Game.call(local, mc))) {
            s.ignored = "this PC's own world"; // the world's files are the launcher's to read
            return s;
        }
        MethodHandle current = game.handle("mc.currentServer");
        if (current == null)
            return null;
        Object server = Game.call(current, mc);
        // A game started with --server (before 1.20, how a launcher joins a server on start) has no entry for it
        String typed = server == null ? startedWith(System.getProperty("sun.java.command")) : null;
        if (server == null && typed == null) {
            s.ignored = "no server entry";
            return s;
        }
        // From 1.20.2 the entry says it is a Realm (and a Realm always has one); before, the game says it
        boolean realm = false;
        if (game.has("server.isRealm")) {
            MethodHandle h = game.handle("server.isRealm");
            if (h == null && server != null)
                return null;
            realm = server != null && Boolean.TRUE.equals(Game.call(h, server));
        } else {
            MethodHandle h = game.handle(require(game.either("mc.isConnectedToRealms")));
            if (h == null)
                return null;
            realm = Boolean.TRUE.equals(Game.call(h, mc));
        }
        if (realm) {
            // A Realm's address changes from one start of it to the next, and its own id is not kept by the game where
            // the agent could read it. Nothing is kept rather than counting one Realm as many.
            s.ignored = "a Realm";
            return s;
        }
        if (server != null && game.has("server.isLan")) {
            MethodHandle h = game.handle("server.isLan");
            if (h == null)
                return null;
            if (Boolean.TRUE.equals(Game.call(h, server))) {
                s.ignored = "a world opened to the local network";
                return s;
            }
        }
        MethodHandle ip = game.handle("server.ip");
        MethodHandle net = game.handle(require(game.either("listener.connection", "common.connection")));
        MethodHandle remote = game.handle("connection.remote");
        MethodHandle user = game.handle("mc.user");
        MethodHandle uuid = game.handle(require(game.either("user.uuid", "user.profileId")));
        if (ip == null || net == null || remote == null || user == null || uuid == null)
            return null;
        Object address = Game.call(remote, Game.call(net, connection));
        InetAddress to = address instanceof InetSocketAddress ? ((InetSocketAddress) address).getAddress() : null;
        Place place = Place.server(server == null ? typed : (String) Game.call(ip, server), to);
        if (place == null) {
            s.ignored = "a connection to this PC";
            return s;
        }
        String id = dashed(String.valueOf(Game.call(uuid, Game.call(user, mc))));
        if (id == null) {
            s.ignored = "no player id";
            return s;
        }
        s.kind = "server";
        s.id = place.id;
        s.host = place.host;
        s.uuid = id;
        return s;
    }

    private static String require(String key) throws Game.Mismatch {
        if (key == null)
            throw new Game.Mismatch("a name the agent needs is not in the table for this version");
        return key;
    }

    /** The server the game was started with, from its command line ({@code --server host --port 25566}), or null. */
    static String startedWith(String command) {
        if (command == null)
            return null;
        String host = null, port = null;
        String[] words = command.trim().split("\\s+");
        for (int i = 0; i + 1 < words.length; i++) {
            if (words[i].equals("--server"))
                host = words[i + 1];
            else if (words[i].equals("--port"))
                port = words[i + 1];
        }
        if (host == null || host.startsWith("--"))
            return null;
        return port == null || !port.matches("[0-9]{1,5}") ? host : host + ":" + port;
    }

    /**
     * The first Minecraft the agent goes into. The table has names from 1.14.4 on, but a version older than the oldest
     * played in the real-game check (.github/workflows/stats-agent.yml) gets nothing until one of its era is played.
     */
    static final String PLAYED_FROM = "1.19";

    /** Whether release {@code version} is {@code from} or newer; false for anything that is not a plain release id. */
    static boolean playedFrom(String version, String from) {
        String[] x = version.split("\\."), y = from.split("\\.");
        try {
            for (int i = 0; i < Math.max(x.length, y.length); i++) {
                int p = i < x.length ? Integer.parseInt(x[i]) : 0, q = i < y.length ? Integer.parseInt(y[i]) : 0;
                if (p != q)
                    return p > q;
            }
        } catch (NumberFormatException e) {
            return false;
        }
        return true;
    }

    /**
     * The Forge and NeoForge versions played in the real-game check (.github/workflows/stats-agent.yml), as
     * "forge 1.20.1". The agent also goes into the others from {@link #PLAYED_FROM} on whose names the table has from
     * the published mappings (Forge's SRG from MCPConfig, Mojang's): every member is still looked up exactly, and the
     * first that is not found stands the agent down.
     */
    static final String[] PLAYED_MODDED = { "forge 1.20.1", "neoforge 1.21.1" };

    /** The classes each loader has loaded long before a player is in a world, in the game's own loader. */
    static final String FORGE_MARK = "net.minecraftforge.common.MinecraftForge", NEOFORGE_MARK = "net.neoforged.neoforge.common.NeoForge";

    /**
     * Whether the game runs under modlauncher (Forge's and NeoForge's loader): SRG names, or the game's classes in a
     * loader of modlauncher's (cpw.mods), Forge's or NeoForge's.
     */
    static boolean modLauncher(String loaderClass, int classNaming, int memberNaming) {
        if (classNaming == Names.SRG || memberNaming == Names.SRG)
            return true;
        return loaderClass != null && (loaderClass.startsWith("cpw.mods.") || loaderClass.startsWith("net.minecraftforge.")
            || loaderClass.startsWith("net.neoforged."));
    }

    /**
     * Whether a game under modlauncher is one the agent goes into: {@code brand} "forge" or "neoforge" (null when
     * neither mark is loaded: stood down), on a version from {@link #PLAYED_FROM} on (the table has its names, or the
     * agent stands down before this).
     */
    static boolean moddedPlayed(String brand, String version) {
        if (brand == null || version == null)
            return false;
        for (String p : PLAYED_MODDED) {
            if (p.equals(brand + " " + version))
                return true;
        }
        return playedFrom(version, PLAYED_FROM);
    }

    /** 069a79f444e94726a5befca90e38aaf5 and 069A79F4-44E9-... both become 069a79f4-44e9-4726-a5be-fca90e38aaf5. */
    static String dashed(String s) {
        String plain = s.replace("-", "").toLowerCase(java.util.Locale.ROOT);
        if (!plain.matches("[0-9a-f]{32}"))
            return null;
        return plain.substring(0, 8) + "-" + plain.substring(8, 12) + "-" + plain.substring(12, 16) + "-" + plain.substring(16, 20)
            + "-" + plain.substring(20);
    }

    private void end(Session s) {
        s.ended = true;
        if (s.ignored == null && !off) {
            // what changed in the last moments (an advancement just before leaving), from the objects held
            try {
                post(s, false);
            } catch (Throwable t) {
                // the game is closing; the exit hook has it
            }
        }
    }

    /**
     * Hands a task to the game's thread. Every handle it uses is looked up and linked here first, on the agent's
     * thread, so the game's thread only calls them: the first copy costs it what every other one does.
     */
    private void post(Session s, boolean ask) throws Exception {
        for (String key : ask ? ASK_USES : COPY_USES)
            game.handle(key);
        if (ask)
            game.handle(game.either("listener.send", "common.send"));
        gameThread.execute(new OnGame(this, s, ask));
    }

    static final String[] COPY_USES = { "mc.player", "mc.connection", "player.stats", "listener.advancements", "counter.stats",
        "advancements.progress" };
    static final String[] ASK_USES = { "mc.player", "mc.connection", "action.requestStats", "command.new" };

    // On the game's thread

    /** One of the two things done on the game's thread. It cannot throw into the game. */
    static final class OnGame implements Runnable {
        private final Watch watch;
        private final Session session;
        private final boolean ask;

        OnGame(Watch watch, Session session, boolean ask) {
            this.watch = watch;
            this.session = session;
            this.ask = ask;
        }

        @Override
        public void run() {
            if (off)
                return;
            try {
                if ("game".equals(watch.options.fail))
                    throw new NoSuchMethodError("made on purpose by the check");
                if (ask)
                    watch.request(session);
                else
                    watch.copies.add(watch.copy(session, true));
            } catch (Throwable t) {
                failLater(ask ? "sending the request" : "copying", t);
            }
        }
    }

    /** Sends the request the Statistics screen sends, if the game is still on that connection with a player. */
    void request(Session s) throws Throwable {
        if (Game.call(game.handle("mc.connection"), mc) != s.connection || Game.call(game.handle("mc.player"), mc) == null)
            return;
        Object action = Game.call(game.handle("action.requestStats"));
        Object packet = Game.call(game.handle("command.new"), action);
        Game.call(game.handle(game.either("listener.send", "common.send")), s.connection, packet);
    }

    /**
     * Copies the statistics and the advancement progress the game holds: references and numbers only. On the game's
     * thread when {@code live} (where the game changes them, so the copy is whole), else from the exit hook.
     */
    Copy copy(Session s, boolean live) throws Throwable {
        Copy c = new Copy(s, System.currentTimeMillis());
        Object counter = s.counter, advancements = s.advancements;
        if (live && !s.ended) {
            Object player = Game.call(game.handle("mc.player"), mc);
            if (player != null) {
                Object now = Game.call(game.handle("player.stats"), player);
                if (now != null)
                    counter = now;
            }
            if (Game.call(game.handle("mc.connection"), mc) == s.connection) {
                Object now = Game.call(game.handle("listener.advancements"), s.connection);
                if (now != null)
                    advancements = now;
            }
        }
        if (counter != null) {
            Map<?, ?> m = (Map<?, ?>) Game.call(game.handle("counter.stats"), counter);
            int n = m.size(), i = 0;
            Object[] keys = new Object[n];
            int[] values = new int[n];
            for (Map.Entry<?, ?> e : m.entrySet()) {
                if (i == n)
                    break;
                Object v = e.getValue();
                keys[i] = e.getKey();
                values[i++] = v instanceof Integer ? ((Integer) v).intValue() : 0;
            }
            c.statKeys = i == n ? keys : java.util.Arrays.copyOf(keys, i);
            c.statValues = i == n ? values : java.util.Arrays.copyOf(values, i);
        }
        if (advancements != null) {
            Map<?, ?> m = (Map<?, ?>) Game.call(game.handle("advancements.progress"), advancements);
            int n = m.size(), i = 0;
            Object[] keys = new Object[n], values = new Object[n];
            for (Map.Entry<?, ?> e : m.entrySet()) {
                if (i == n)
                    break;
                keys[i] = e.getKey();
                values[i++] = e.getValue();
            }
            c.advKeys = i == n ? keys : java.util.Arrays.copyOf(keys, i);
            c.advValues = i == n ? values : java.util.Arrays.copyOf(values, i);
        }
        s.counter = counter;
        s.advancements = advancements;
        return c;
    }

    // Back on the agent's thread

    /** Turns what was copied into files. */
    void drain() throws Throwable {
        for (Copy c; (c = copies.poll()) != null;)
            write(c);
        long now = System.currentTimeMillis();
        if (nextTry > 0 && (now >= nextTry || nextTry > now + copyAgainAfter)) // or the clock was set back
            nextTry = disk.again() ? 0 : now + copyAgainAfter;
    }

    void write(Copy c) throws Throwable {
        Session s = c.session;
        if (s.ended)
            s.done = true;
        Record r = new Record(s.kind, s.uuid, s.host, c.at);
        MethodHandle name = c.statKeys.length > 0 ? game.handle("criteria.name") : null;
        if (c.statKeys.length > 0 && name == null)
            return; // cannot be: a statistic is there, so its class is loaded. Not now, then.
        for (int i = 0; i < c.statKeys.length; i++)
            r.stat((String) Game.call(name, c.statKeys[i]), c.statValues[i]);
        if (r.isEmpty())
            return; // nothing from the server yet (it says nothing until asked): the file there stays as it is
        if (c.advKeys.length > 0) {
            MethodHandle id = game.handle(require(game.either("holder.id", "advancement.id")));
            MethodHandle done = game.handle("progress.isDone");
            MethodHandle criteria = game.handle("progress.criteria");
            if (id == null || done == null || criteria == null)
                return;
            MethodHandle obtained = null;
            for (int i = 0; i < c.advKeys.length; i++) {
                if (!Boolean.TRUE.equals(Game.call(done, c.advValues[i])))
                    continue;
                long at = 0;
                for (Object p : ((Map<?, ?>) Game.call(criteria, c.advValues[i])).values()) {
                    if (obtained == null)
                        obtained = game.handle("criterion.obtained");
                    Object t = obtained == null ? null : Game.call(obtained, p);
                    long ms = t instanceof Date ? ((Date) t).getTime() : t instanceof Instant ? ((Instant) t).toEpochMilli() : 0;
                    at = Math.max(at, ms);
                }
                r.advancement(String.valueOf(Game.call(id, c.advKeys[i])), at);
            }
        }
        String same = r.json(false);
        if (same.equals(s.lastText))
            return;
        String text = r.json(true);
        if (text.length() > Record.BYTES_AT_MOST / 2 && text.getBytes("UTF-8").length > Record.BYTES_AT_MOST)
            return; // more than the launcher reads; kept the last one that fit
        if (!disk.keep(s.kind + "-" + s.id + ".json", text) && nextTry == 0)
            nextTry = System.currentTimeMillis() + copyAgainAfter;
        s.lastText = same;
    }

    /** The game is closing: what was left over, and one last copy of a session that had none since it ended. */
    void atExit() {
        try {
            synchronized (this) {
                if (off)
                    return;
                drain();
                Session s = last;
                if (s != null && !s.done && s.counter != null)
                    write(copy(s, false));
                disk.again();
            }
        } catch (Throwable t) {
            // the game is going; nothing to switch off any more
        }
    }

    // Stopping

    private boolean stop(String why) {
        off = true;
        offWhy = why;
        return false;
    }

    static void failLater(String where, Throwable t) {
        if (!off)
            offWhy = where + ": " + describe(t);
        off = true;
    }

    void fail(String where, Throwable t) {
        failLater(where, t);
    }

    static String describe(Throwable t) {
        String m = t.getMessage();
        String s = t.getClass().getName() + (m == null ? "" : ": " + m);
        return s.length() > 300 ? s.substring(0, 300) : s;
    }
}
