// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.lang.instrument.Instrumentation;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.lang.reflect.Proxy;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.NetworkInterface;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.Charset;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collection;
import java.util.Collections;
import java.util.Enumeration;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Lets the launcher open the singleplayer world that is being played, so a friend can come in.
 *
 * Nothing is open until the launcher says so, which it does when a friend was let in. The world then
 * opens the way Minecraft's own "Open to LAN" does it, with three differences:
 *
 * - It listens on 127.0.0.1 only, so nobody on the same network can reach it.
 * - The game's LAN announcer says nothing. Its class is rewritten to ask the agent before it starts, and
 *   a thread that the game made during Portal's call is stopped before it sends its first packet. An
 *   announcer that was not rewritten is stopped too, but it may have spoken already, so the opening fails
 *   ("announced") and is closed again.
 * - A door stands in front of the listener: a handler first in netty's pipeline that lets a connection in
 *   only when the launcher said beforehand which port on this PC it would come from ("allow N"), and only
 *   once. Another user of this PC, a program that forwards to the port, or a mod that publishes the port
 *   somewhere is closed at the door. The game never sees them.
 *
 * The launcher hears "port N" only after a look at what really listens: the game took the address it was
 * given for that port, the port answers on 127.0.0.1, it answers at no other address of this PC, and the
 * door is in place. A listener that is wider than that is closed again where that can be done, and the
 * launcher hears "failed" either way. "close" closes Portal's listener and the connections that came in
 * through it, as hosting being switched off asks for; the world's end closes everything with it.
 *
 * No class or method names are used, because they differ between versions and loaders. The world is the
 * subclass of MinecraftServer that the client makes, and the method that opens it is recognised by its
 * shape, which is the same one in every version from 1.7.10 to 26.4 (see NOTES.md). Of netty, which keeps
 * its names in every version, the agent uses the public interfaces only.
 *
 * The token the agent says hello with is not on the command line: the launcher writes it to a file only its
 * user can read, and the agent reads that file once and deletes it.
 *
 * Lines to the launcher: "hello TOKEN", "world open", "port N", "failed REASON", "allowed N", "refused N",
 * "can", "cannot REASON", "closed", "world closed". Lines from the launcher: "could", "open", "allow N", "close".
 *
 * The reasons: "no-world", "not-opened" (the game did not open it), "not-checked" (the look at the
 * listener went wrong), "not-local" (it listened beyond this PC and was closed again), "exposed" (it
 * listens beyond this PC and could not be closed; it stays that way until the world is left),
 * "lan-open" (the player opened it to the network with Open to LAN, which Portal does not use),
 * "announced" (an announcer that the agent could not keep quiet started) and "no-door" (the door could
 * not be put in front of the listener, so it was closed again). The last four, and "exposed", hold for
 * the rest of the world: it is not opened again until it is left.
 */
public final class World implements Runnable {
    private static final Charset ASCII = Charset.forName("ISO-8859-1");
    private static final String SERVER = "net.minecraft.server.MinecraftServer";
    private static final String SERVER_THREAD = "Server thread";
    private static final String DOOR = "portal-door";
    // how long the game has to start listening after it was asked to, and one address to answer
    private static final int LISTEN_WAIT_MS = 3000;
    private static final int PROBE_MS = 300;
    // the most connections the launcher may have announced and not made yet
    private static final int MOST_ALLOWED = 64;

    // True on the thread of Portal's call into the game, and so on every thread the game makes during it:
    // that is how the announcer the call starts knows it is Portal's, whatever thread runs it.
    private static final InheritableThreadLocal<Boolean> PORTAL_CALL = new InheritableThreadLocal<Boolean>();
    // The listen call under way on this thread: its port, and 1 when it is Portal's.
    private static final ThreadLocal<int[]> LISTENING = new ThreadLocal<int[]>();
    // the packages of the game that were opened to the agent already, or did not need to be
    private static final Set<String> OPENED = Collections.synchronizedSet(new HashSet<String>());
    private static volatile Instrumentation instrumentation;

    private final String givenToken;
    private final String keyFile;
    private final int launcherPort;

    private volatile boolean wanted;
    private volatile Object server;
    private volatile Thread owner;
    // Portal's listener, once it was looked at and has its door; 0 when there is none
    private volatile int port;
    // from Portal's call until the look at the result is done: whatever starts to listen then is Portal's
    private volatile boolean opening;
    // the port Portal told the game to use, for as long as this world lasts; 0 where the game picks its own
    private volatile int chosen;
    // the port of the listener that bind() put on 127.0.0.1; 0 when it did not
    private volatile int kept;
    // what the player opened with Open to LAN, on every address; Portal does not use it
    private volatile int lanPort;
    // a failure that holds until the world is left
    private volatile String broken;
    // the door could not be put up when the game listened
    private volatile String doorProblem;
    // goes up with every close and every world: an opening of an earlier round is closed, not used
    private volatile int round;
    private volatile boolean warnedAtDoor;
    private final Set<Integer> allowed = Collections.synchronizedSet(new HashSet<Integer>());
    private final List<Object> admitted = Collections.synchronizedList(new ArrayList<Object>());
    private Thread lastServerThread;   // guarded by this
    private OutputStream out;          // guarded by this
    private String state = "";         // guarded by this, sent again when the launcher connects late

    /** For the tests: the token itself. */
    public World(String token, int launcherPort) {
        this(token, null, launcherPort);
    }

    /** The launcher's way: the token is in keyFile, which is read once and deleted. */
    public World(String token, String keyFile, int launcherPort) {
        this.givenToken = token;
        this.keyFile = keyFile;
        this.launcherPort = launcherPort;
    }

    void start() {
        Thread thread = new Thread(this, "portal-world");
        thread.setDaemon(true);
        thread.start();
    }

    @Override
    public void run() {
        String token = givenToken != null ? givenToken : readKey(keyFile);
        if (token == null) {
            Console.warn("the launcher's key for this game could not be read, so friends cannot be let into its world");
            return;
        }
        try {
            Socket socket = new Socket();
            socket.connect(new InetSocketAddress(loopback(), launcherPort), 3000);
            socket.setTcpNoDelay(true);
            synchronized (this) {
                out = socket.getOutputStream();
                send("hello " + token);
                if (!state.isEmpty()) {
                    send(state);
                }
            }
            BufferedReader in = new BufferedReader(new InputStreamReader(socket.getInputStream(), ASCII));
            String line;
            while ((line = in.readLine()) != null) {
                heard(line.trim());
            }
        } catch (IOException e) {
            // the launcher is gone
        }
        synchronized (this) {
            out = null;
        }
        // Nobody can come in through a launcher that is gone, so nothing of Portal's stays open.
        closeNow(false);
    }

    private void heard(String line) {
        if (line.equals("open")) {
            if (server == null) {
                send("failed no-world");
            } else if (broken != null) {
                send("failed " + broken);
            } else if (port > 0) {
                send("port " + port);
            } else {
                wanted = true;
            }
        } else if (line.equals("could")) {
            String problem = wouldFail();
            send(problem == null ? "can" : "cannot " + problem);
        } else if (line.startsWith("allow ")) {
            allow(line.substring(6).trim());
        } else if (line.equals("close")) {
            closeNow(true);
        }
        // anything else is ignored so the launcher can grow the protocol
    }

    /**
     * Whether "open" has no chance, looked at without asking the game for anything: nothing is opened, called or
     * changed. Null when there is nothing against it, which includes everything that can only be seen by trying.
     */
    private String wouldFail() {
        Object world = server;
        if (world == null) {
            return "no-world";
        }
        if (broken != null) {
            return broken;
        }
        if (port > 0) {
            return null;
        }
        if (lanPort > 0) {
            return "lan-open";
        }
        try {
            Class.forName("io.netty.channel.Channel", false, world.getClass().getClassLoader());
            return opener(world.getClass()) != null && hasListener(world.getClass()) ? null : "no-way";
        } catch (ClassNotFoundException e) {
            return "no-way";
        } catch (Throwable t) {
            // could not be looked at: the opening says what is what
            return null;
        }
    }

    /** Whether the world hands out something listeners() would find, going by types alone. */
    private static boolean hasListener(Class<?> world) {
        for (Method method : world.getMethods()) {
            Class<?> type = method.getReturnType();
            if (method.getParameterTypes().length == 0 && !Modifier.isStatic(method.getModifiers()) && isObject(type) && !type.isInterface()
                    && !type.isEnum() && listens(type)) {
                return true;
            }
        }
        return false;
    }

    /** The launcher is about to connect from this port on 127.0.0.1. Only then does the door open, and once. */
    /** The same for a friend who comes through the sandbox's way: the agent itself connects, from this port in here. */
    boolean expect(int from, int to) {
        if (from <= 0 || port <= 0 || port != to || server == null || allowed.size() >= MOST_ALLOWED) {
            return false;
        }
        allowed.add(Integer.valueOf(from));
        return true;
    }

    private void allow(String text) {
        int from;
        try {
            from = Integer.parseInt(text);
        } catch (NumberFormatException e) {
            from = 0;
        }
        if (from <= 0 || from > 65535) {
            send("refused 0");
            return;
        }
        if (port <= 0 || server == null || allowed.size() >= MOST_ALLOWED) {
            send("refused " + from);
            return;
        }
        allowed.add(Integer.valueOf(from));
        send("allowed " + from);
    }

    /** Closes Portal's listener and everybody who came in through it. Also stops an opening that is under way. */
    private void closeNow(boolean tell) {
        final Object world;
        final int at;
        synchronized (this) {
            round++;
            wanted = false;
            world = server;
            at = port;
            port = 0;
        }
        allowed.clear();
        closeAdmitted();
        if (world != null && at > 0) {
            closePortal(world, at);
        }
        if (tell) {
            send("closed");
        }
    }

    /**
     * In the world's constructor, right after MinecraftServer's, on the thread that also draws the frames. The world is
     * not whole yet: it is only kept here, and first used in frame(), which that same thread comes to later.
     */
    public void made(final Object world) {
        final boolean another;
        synchronized (this) {
            // A mod can enter a world while the one before is still being saved.
            another = server != null && server != world;
            server = world;
            owner = Thread.currentThread();
            port = 0;
            chosen = 0;
            kept = 0;
            lanPort = 0;
            broken = null;
            doorProblem = null;
            wanted = false;
            round++;
        }
        allowed.clear();
        if (another) {
            // who was let into that one is not let into this one
            closeAdmitted();
            announce("world closed");
        }
        admitted.clear();
        Thread watcher = new Thread("portal-world-watch") {
            @Override
            public void run() {
                watch(world);
            }
        };
        watcher.setDaemon(true);
        watcher.start();
    }

    /** Waits for the world to start and then for its end, without polling in between. */
    private void watch(Object world) {
        try {
            Thread thread = null;
            for (int i = 0; i < 600 && thread == null && server == world; i++) {
                thread = serverThread();
                if (thread == null) {
                    Thread.sleep(200);
                }
            }
            if (thread == null || server != world) {
                return;
            }
            announce("world open");
            thread.join();
            synchronized (this) {
                // a world that came after this one is not this one's to end
                if (lastServerThread != thread || server != world) {
                    return;
                }
                server = null;
                port = 0;
                chosen = 0;
                kept = 0;
                lanPort = 0;
                broken = null;
                doorProblem = null;
                wanted = false;
                round++;
            }
            allowed.clear();
            admitted.clear();
            announce("world closed");
        } catch (InterruptedException e) {
            // the game is going away
        }
    }

    private synchronized Thread serverThread() {
        for (Thread thread : threads()) {
            if (thread != null && thread != lastServerThread && thread.isAlive() && SERVER_THREAD.equals(thread.getName())) {
                lastServerThread = thread;
                return thread;
            }
        }
        return null;
    }

    private static Thread[] threads() {
        ThreadGroup group = Thread.currentThread().getThreadGroup();
        while (group.getParent() != null) {
            group = group.getParent();
        }
        Thread[] list = new Thread[group.activeCount() + 64];
        group.enumerate(list, true);
        return list;
    }

    /**
     * The game is about to listen on a port. What Portal opened stays on this PC: it is known by the port
     * Portal chose, however late the game gets to it, and where the game picks the port itself by Portal's
     * call still being looked at. What a player opens themselves is left alone.
     */
    public InetAddress bind(InetAddress address, int at) {
        boolean portals = opening || (chosen > 0 && at == chosen);
        LISTENING.set(new int[] {at, portals ? 1 : 0});
        if (!portals) {
            return address;
        }
        InetAddress here;
        try {
            here = loopback();
        } catch (IOException e) {
            throw new IllegalStateException(e);
        }
        kept = at;
        return here;
    }

    /**
     * The game listens now, on the thread that asked it to. For Portal's listener the door goes up at once,
     * before the game's call has even returned and before anybody has been told the port. A player's own
     * Open to LAN is only noted.
     */
    public void bound(Object listener) {
        int[] call = LISTENING.get();
        LISTENING.remove();
        if (call == null) {
            return;
        }
        if (call[1] == 0) {
            lanPort = call[0];
            return;
        }
        // one that is not in the listener's list yet gets its door when the answer is looked at
        if (putDoor(Collections.singletonList(listener), call[0]) < 0) {
            doorProblem = "no-door";
        }
    }

    /**
     * The start of the LAN announcer's run(), on its own thread. One that the game made during Portal's call
     * stops before it says anything: it is interrupted, which ends the game's loop before its first packet,
     * and its socket is closed in case a version's loop does not look. The player's own stays as it is.
     */
    public void announcer(Object thread) {
        if (thread == Thread.currentThread() && Boolean.TRUE.equals(PORTAL_CALL.get())) {
            silence((Thread) thread);
        }
    }

    /** Every frame, when the game reads the window's events. One read of a field unless the launcher asked for the world to be opened. */
    void frame() {
        if (!wanted || opening || Thread.currentThread() != owner) {
            return;
        }
        wanted = false;
        final Object world = server;
        if (world == null) {
            send("failed no-world");
            return;
        }
        if (broken != null) {
            send("failed " + broken);
            return;
        }
        if (port > 0) {
            // it was opened while the question waited
            send("port " + port);
            return;
        }
        if (lanPort > 0) {
            // Opening it again would give the player's own guests other rules, and the launcher only uses a world on this PC.
            send("failed lan-open");
            return;
        }
        final int myRound = round;
        final Set<Thread> before = new HashSet<Thread>(Arrays.asList(threads()));
        kept = 0;
        doorProblem = null;
        opening = true;
        PORTAL_CALL.set(Boolean.TRUE);
        try {
            open(world);
        } catch (NoSuchMethodException e) {
            // the game was not asked for anything, so there is nothing to wait for or to look at
            opening = false;
            Console.warn("the world could not be opened for friends: " + e);
            send("failed not-opened");
            return;
        } catch (Throwable t) {
            Throwable cause = t instanceof InvocationTargetException && t.getCause() != null ? t.getCause() : t;
            // the port is open once the game asked for it, even when something after that went wrong
            if (kept <= 0) {
                Console.warn("the world could not be opened for friends: " + cause);
            }
        } finally {
            PORTAL_CALL.remove();
        }
        final boolean quiet = quiet(before);
        // The answer waits for a look at what listens now. That takes a moment, which is not the game's to spend.
        try {
            Thread check = new Thread("portal-world-check") {
                @Override
                public void run() {
                    answer(world, before, myRound, quiet);
                }
            };
            check.setDaemon(true);
            check.start();
        } catch (Throwable t) {
            opening = false;
            int at = kept;
            if (at > 0) {
                closePortal(world, at);
            }
            send("failed not-checked");
        }
    }

    /** Tells the launcher where the world listens, and only when that is on this PC, nowhere else, and behind the door. */
    private void answer(Object world, Set<Thread> before, int myRound, boolean quietSoFar) {
        String problem = "not-checked";
        int at = 0;
        try {
            // every version that was looked at listens before the call returns; one that does it a little later gets the time
            for (int waited = 0; waited < LISTEN_WAIT_MS && kept <= 0 && server == world && round == myRound; waited += 50) {
                Thread.sleep(50);
            }
            at = kept > 0 ? kept : chosen;
            if (quiet(before) && quietSoFar) {
                problem = problemWith(world, at);
            } else {
                Console.warn("the game started to announce the world on the local network in a way the agent could not keep quiet; it was "
                        + "stopped, and the world is not used for friends");
                problem = "announced";
            }
        } catch (Throwable t) {
            Console.warn("the world's listener could not be looked at, so it is not used: " + t);
        }
        boolean use;
        synchronized (this) {
            boolean current = server == world && round == myRound;
            use = current && problem == null;
            if (use) {
                port = at;
            } else if (current && remembered(problem)) {
                broken = problem;
            }
            opening = false;
            if (current) {
                send(use ? "port " + at : "failed " + problem);
            }
        }
        // what Portal opened and does not use is closed again
        if (!use && at > 0 && server == world) {
            closePortal(world, at);
        }
    }

    private static boolean remembered(String problem) {
        return "exposed".equals(problem) || "not-local".equals(problem) || "announced".equals(problem) || "no-door".equals(problem);
    }

    /** Null when the world listens at this port on 127.0.0.1, nowhere else, and behind the door; the reason for "failed" otherwise. */
    private String problemWith(Object world, int at) throws IOException {
        // first what the game itself holds, because that can be closed
        boolean wide = closeWide(world);
        // then what another PC would see; this is the answer that counts
        if (at > 0 && reachable(at)) {
            Console.warn("the world can be reached from the network on port " + at + " and could not be closed; leave the world to close it");
            return "exposed";
        }
        if (wide) {
            Console.warn("the world started to listen on the network instead of on this PC only; that was closed again");
            return "not-local";
        }
        if (kept <= 0 || at <= 0) {
            return "not-opened";
        }
        // the door went up when the game listened, if the game listened through the call the agent knows; else now
        int door = doorProblem != null ? -1 : putDoor(listeners(world), at);
        // the door closes this one at once; that it got as far as the door is what counts
        boolean answering = answers(loopback(), at);
        if (door == 0 && !answering) {
            return "not-opened";
        }
        if (door <= 0) {
            Console.warn("the world's listener could not be given a door that lets in only the launcher's own connections; it was closed again");
            return "no-door";
        }
        return answering ? null : "not-opened";
    }

    // ---- the door

    /**
     * Puts the door in front of every listener of these that is on 127.0.0.1 at this port, and then closes
     * whatever came in before it stood there (nobody has been told the port yet, so nobody may have).
     * 1 when that worked (a door already there counts), 0 when there is no such listener in them, -1 when
     * there is or may be one and the door could not be put up or what came in before could not be looked at.
     */
    private int putDoor(List<Object> owners, int at) {
        boolean found = false;
        for (Object owner : owners) {
            List<Object> items = itemsOf(owner, true);
            if (items == null) {
                return -1;
            }
            boolean here = false;
            for (Object item : items) {
                Object channel = serverChannel(item);
                if (channel == null || !loopbackAt(channel, at)) {
                    continue;
                }
                if (!hasDoor(channel) && !addDoor(channel)) {
                    return -1;
                }
                here = true;
            }
            if (here && !sweep(items)) {
                return -1;
            }
            found |= here;
        }
        return found ? 1 : 0;
    }

    private boolean addDoor(Object channel) {
        try {
            Class<?> channelType = netty(channel, "Channel");
            Class<?> pipelineType = netty(channel, "ChannelPipeline");
            Class<?> handlerType = netty(channel, "ChannelHandler");
            Class<?> inbound = netty(channel, "ChannelInboundHandler");
            Class<?> context = netty(channel, "ChannelHandlerContext");
            Object pipeline = method(channelType, "pipeline").invoke(channel);
            Object door = Proxy.newProxyInstance(inbound.getClassLoader(), new Class<?>[] {inbound}, new Door(channelType, context));
            method(pipelineType, "addFirst", String.class, handlerType).invoke(pipeline, DOOR, door);
            return hasDoor(channel);
        } catch (Throwable t) {
            Console.warn("the door could not be put in front of the world's listener: " + t);
            return false;
        }
    }

    private static boolean hasDoor(Object channel) {
        try {
            Object pipeline = method(netty(channel, "Channel"), "pipeline").invoke(channel);
            return method(netty(channel, "ChannelPipeline"), "get", String.class).invoke(pipeline, DOOR) != null;
        } catch (Throwable t) {
            return false;
        }
    }

    /**
     * Closes the connections from the network that the game holds and the door did not let in. False when the
     * game's lists could not be read: then nobody can say that no stranger got in before the door.
     */
    private boolean sweep(List<Object> items) {
        for (Object item : items) {
            if (item == null || serverChannel(item) != null) {
                continue;
            }
            Class<?> channelType;
            try {
                channelType = netty(item, "Channel");
            } catch (Throwable t) {
                continue; // not something of netty's world
            }
            for (Class<?> c = item.getClass(); c != null && c != Object.class; c = c.getSuperclass()) {
                Field[] fields;
                try {
                    fields = fieldsOf(c);
                } catch (Throwable t) {
                    return false;
                }
                for (Field field : fields) {
                    if (Modifier.isStatic(field.getModifiers()) || !channelType.isAssignableFrom(field.getType())) {
                        continue;
                    }
                    try {
                        field.setAccessible(true);
                        Object child = field.get(item);
                        if (child != null && fromNetwork(channelType, child) && !admitted.contains(child)) {
                            method(channelType, "close").invoke(child);
                        }
                    } catch (Throwable t) {
                        return false;
                    }
                }
            }
        }
        return true;
    }

    /** Lets in what the launcher announced, once, and closes everything else at once. */
    private boolean admit(Class<?> channelType, Object child) {
        try {
            Object remote = method(channelType, "remoteAddress").invoke(child);
            if (remote instanceof InetSocketAddress) {
                InetSocketAddress from = (InetSocketAddress) remote;
                if (from.getAddress() != null && from.getAddress().isLoopbackAddress() && allowed.remove(Integer.valueOf(from.getPort()))) {
                    keep(channelType, child);
                    return true;
                }
            }
        } catch (Throwable t) {
            // turned away below
        }
        refuse(channelType, child);
        if (!warnedAtDoor) {
            warnedAtDoor = true;
            Console.warn("a connection to the world that did not come from the launcher was closed at the door");
        }
        return false;
    }

    private void keep(Class<?> channelType, Object child) {
        synchronized (admitted) {
            if (admitted.size() >= 32) {
                for (Object one : new ArrayList<Object>(admitted)) {
                    try {
                        if (!Boolean.TRUE.equals(method(channelType, "isOpen").invoke(one))) {
                            admitted.remove(one);
                        }
                    } catch (Throwable t) {
                        admitted.remove(one);
                    }
                }
            }
            admitted.add(child);
        }
    }

    /** A connection that is not registered yet: netty's own acceptor closes one like this, forcibly. */
    private static void refuse(Class<?> channelType, Object child) {
        try {
            Object unsafe = method(channelType, "unsafe").invoke(child);
            Class<?> unsafeType = Class.forName("io.netty.channel.Channel$Unsafe", false, channelType.getClassLoader());
            method(unsafeType, "closeForcibly").invoke(unsafe);
            return;
        } catch (Throwable t) {
            // the ordinary way, then
        }
        try {
            method(channelType, "close").invoke(child);
        } catch (Throwable t) {
            // nothing more can be done from here
        }
    }

    private void closeAdmitted() {
        List<Object> all;
        synchronized (admitted) {
            all = new ArrayList<Object>(admitted);
            admitted.clear();
        }
        for (Object child : all) {
            try {
                method(netty(child, "Channel"), "close").invoke(child);
            } catch (Throwable t) {
                // closed already, or not to be reached
            }
        }
    }

    /** Closes Portal's listener at this port. The game still believes it is open; a later "open" asks it again. */
    private void closePortal(Object world, int at) {
        for (Object listener : listeners(world)) {
            List<Object> items = itemsOf(listener, false);
            for (Object item : items) {
                try {
                    Object channel = serverChannel(item);
                    if (channel != null && loopbackAt(channel, at)) {
                        closeAndWait(item, channel);
                    }
                } catch (Throwable t) {
                    // the next one
                }
            }
        }
    }

    /**
     * The handler the door is: first in the listener's pipeline, where every new connection passes through as
     * a message before the game's acceptor takes it. Everything else goes on as if the door were not there.
     */
    private final class Door implements InvocationHandler {
        private final Class<?> channelType;
        private final Class<?> contextType;

        Door(Class<?> channelType, Class<?> contextType) {
            this.channelType = channelType;
            this.contextType = contextType;
        }

        @Override
        public Object invoke(Object proxy, Method method, Object[] args) throws Throwable {
            String name = method.getName();
            if (method.getDeclaringClass() == Object.class) {
                if (name.equals("equals")) {
                    return Boolean.valueOf(args != null && args.length == 1 && proxy == args[0]);
                }
                if (name.equals("hashCode")) {
                    return Integer.valueOf(System.identityHashCode(proxy));
                }
                return DOOR;
            }
            if (args == null || args.length == 0 || name.equals("handlerAdded") || name.equals("handlerRemoved")) {
                return null;
            }
            if (name.equals("channelRead") && args.length == 2 && !admit(channelType, args[1])) {
                return null;
            }
            Class<?>[] types = method.getParameterTypes();
            Method fire;
            try {
                fire = contextType.getMethod("fire" + Character.toUpperCase(name.charAt(0)) + name.substring(1),
                        Arrays.copyOfRange(types, 1, types.length));
            } catch (NoSuchMethodException e) {
                return null;
            }
            try {
                fire.invoke(args[0], Arrays.copyOfRange(args, 1, args.length));
            } catch (InvocationTargetException e) {
                throw e.getCause() != null ? e.getCause() : e;
            }
            return null;
        }
    }

    // ---- what the game listens on

    /** What lets the agent read the game's fields where the game is a module of its own (Java 9 on). */
    static void readWith(Instrumentation instrumentation) {
        World.instrumentation = instrumentation;
    }

    /**
     * Where the game's classes are in a named module that does not open this package, their fields cannot be
     * read from outside it. The agent asks the JVM to open that one package to the agent only. On Java 8 there
     * are no modules, and where this does not work the reading that follows fails, and says so.
     */
    private static void openPackageOf(Class<?> type) {
        Instrumentation with = instrumentation;
        String name = type.getName();
        int dot = name.lastIndexOf('.');
        if (with == null || dot < 0 || !OPENED.add(name.substring(0, dot) + "@" + System.identityHashCode(type.getClassLoader()))) {
            return;
        }
        String pkg = name.substring(0, dot);
        try {
            Method getModule = Class.class.getMethod("getModule");
            Object theirs = getModule.invoke(type);
            Object mine = getModule.invoke(World.class);
            Class<?> module = getModule.getReturnType();
            if (Boolean.TRUE.equals(module.getMethod("isOpen", String.class, module).invoke(theirs, pkg, mine))) {
                return;
            }
            for (Method method : Instrumentation.class.getMethods()) {
                if (method.getName().equals("redefineModule") && method.getParameterTypes().length == 6) {
                    method.invoke(with, theirs, Collections.emptySet(), Collections.emptyMap(),
                            Collections.singletonMap(pkg, Collections.singleton(mine)), Collections.emptySet(), Collections.emptyMap());
                    return;
                }
            }
        } catch (Throwable t) {
            // Java 8, or a module that cannot be changed
        }
    }

    private static Field[] fieldsOf(Class<?> type) {
        openPackageOf(type);
        return type.getDeclaredFields();
    }

    private static Class<?> netty(Object of, String name) throws ClassNotFoundException {
        return Class.forName("io.netty.channel." + name, false, of.getClass().getClassLoader());
    }

    /**
     * One of netty's methods. The first netty 4 (Minecraft 1.7.10) declares some of a channel's in an interface that is
     * not public, and calling those needs to be asked for.
     */
    private static Method method(Class<?> of, String name, Class<?>... takes) throws NoSuchMethodException {
        Method found = of.getMethod(name, takes);
        if (!java.lang.reflect.Modifier.isPublic(found.getDeclaringClass().getModifiers())) {
            found.setAccessible(true);
        }
        return found;
    }

    /** The channel of one of netty's listeners as the game keeps them (a ChannelFuture), null for anything else. */
    private static Object serverChannel(Object item) {
        try {
            Class<?> future = netty(item, "ChannelFuture");
            return future.isInstance(item) ? method(future, "channel").invoke(item) : null;
        } catch (Throwable t) {
            return null;
        }
    }

    private static boolean loopbackAt(Object channel, int at) {
        try {
            Object address = method(netty(channel, "Channel"), "localAddress").invoke(channel);
            if (!(address instanceof InetSocketAddress)) {
                return false;
            }
            InetSocketAddress local = (InetSocketAddress) address;
            return local.getPort() == at && local.getAddress() != null && local.getAddress().isLoopbackAddress();
        } catch (Throwable t) {
            return false;
        }
    }

    private static boolean fromNetwork(Class<?> channelType, Object child) {
        try {
            // the player's own connection to the world is in the same list, and has no address of this kind
            return method(channelType, "remoteAddress").invoke(child) instanceof InetSocketAddress;
        } catch (Throwable t) {
            return true;
        }
    }

    /**
     * What a listener holds in its collections: netty's listeners and the game's connections. With strict,
     * null when one of them could not be read.
     */
    private static List<Object> itemsOf(Object listener, boolean strict) {
        List<Object> items = new ArrayList<Object>();
        for (Class<?> c = listener.getClass(); c != null && c != Object.class; c = c.getSuperclass()) {
            Field[] fields;
            try {
                fields = fieldsOf(c);
            } catch (Throwable t) {
                if (strict) {
                    return null;
                }
                continue;
            }
            for (Field field : fields) {
                if (Modifier.isStatic(field.getModifiers()) || !Collection.class.isAssignableFrom(field.getType())) {
                    continue;
                }
                try {
                    field.setAccessible(true);
                    Object held = field.get(listener);
                    if (held != null) {
                        Object[] all;
                        // the game's lists are synchronized ones, and it adds to them while this reads
                        synchronized (held) {
                            all = ((Collection<?>) held).toArray();
                        }
                        items.addAll(Arrays.asList(all));
                    }
                } catch (Throwable t) {
                    if (strict) {
                        return null;
                    }
                }
            }
        }
        return items;
    }

    /** The thread that announces the world on the local network: says whether every new one is one the agent rewrote. */
    private static boolean quiet(Set<Thread> before) {
        boolean quiet = true;
        for (Thread thread : threads()) {
            if (thread == null || before.contains(thread) || !thread.getName().startsWith(Transformer.ANNOUNCER)) {
                continue;
            }
            // a rewritten one stops itself before it says anything; this is for one that was not, and costs the other nothing
            silence(thread);
            if (!rewritten(thread)) {
                quiet = false;
            }
        }
        return quiet;
    }

    private static boolean rewritten(Thread thread) {
        for (Class<?> c = thread.getClass(); c != null && c != Thread.class; c = c.getSuperclass()) {
            try {
                c.getDeclaredMethod(Transformer.HOOK_ANNOUNCER, Object.class);
                return true;
            } catch (Throwable t) {
                // the class above, then
            }
        }
        return false;
    }

    private static void silence(Thread thread) {
        thread.interrupt();
        for (Class<?> c = thread.getClass(); c != null && c != Thread.class; c = c.getSuperclass()) {
            Field[] fields;
            try {
                fields = fieldsOf(c);
            } catch (Throwable t) {
                continue;
            }
            for (Field field : fields) {
                if (Modifier.isStatic(field.getModifiers()) || !DatagramSocket.class.isAssignableFrom(field.getType())) {
                    continue;
                }
                try {
                    field.setAccessible(true);
                    Object socket = field.get(thread);
                    if (socket != null) {
                        ((DatagramSocket) socket).close();
                    }
                } catch (Throwable t) {
                    // the interrupt is the main thing
                }
            }
        }
    }

    /**
     * Closes what the game listens on beyond this PC, and says whether there was any. The listeners are
     * netty's, and netty's names are the same in every version, so they are read by name: whatever the
     * world hands out that has the listening method, its collections, and in them every ChannelFuture.
     * Where the game's classes cannot be read like this nothing is found, and the look from outside decides.
     */
    private static boolean closeWide(Object world) {
        boolean found = false;
        for (Object listener : listeners(world)) {
            for (Object item : itemsOf(listener, false)) {
                try {
                    found |= item != null && closeIfWide(item);
                } catch (Throwable t) {
                    // not a listener, or one that cannot be asked
                }
            }
        }
        return found;
    }

    /** What the world hands out, without arguments, that has a method to listen at an address and a port. */
    private static List<Object> listeners(Object world) {
        List<Object> out = new ArrayList<Object>();
        Set<Class<?>> looked = new HashSet<Class<?>>();
        Set<Class<?>> fitting = new HashSet<Class<?>>();
        Method[] methods;
        try {
            methods = world.getClass().getMethods();
        } catch (Throwable t) {
            return out;
        }
        for (Method method : methods) {
            Class<?> type = method.getReturnType();
            if (method.getParameterTypes().length != 0 || Modifier.isStatic(method.getModifiers()) || !isObject(type) || type.isInterface()
                    || type.isEnum()) {
                continue;
            }
            if (looked.add(type) && listens(type)) {
                fitting.add(type);
            }
            if (!fitting.contains(type)) {
                continue;
            }
            try {
                Object value = method.invoke(world);
                if (value != null && !out.contains(value)) {
                    out.add(value);
                }
            } catch (Throwable t) {
                // the next one
            }
        }
        return out;
    }

    private static boolean listens(Class<?> type) {
        try {
            for (Method method : type.getDeclaredMethods()) {
                Class<?>[] p = method.getParameterTypes();
                if (p.length == 2 && p[0] == InetAddress.class && p[1] == int.class && method.getReturnType() == void.class) {
                    return true;
                }
            }
        } catch (Throwable t) {
            // a class that cannot be looked at is not it
        }
        return false;
    }

    /** One of netty's listeners: closed, and true, when it listens at an address that is not this PC alone. */
    private static boolean closeIfWide(Object item) throws Exception {
        Object channel = serverChannel(item);
        if (channel == null) {
            return false;
        }
        Object address = method(netty(channel, "Channel"), "localAddress").invoke(channel);
        // the player's own connection to the world is in the same list, and has no address of this kind
        if (!(address instanceof InetSocketAddress)) {
            return false;
        }
        InetAddress where = ((InetSocketAddress) address).getAddress();
        if (where != null && where.isLoopbackAddress()) {
            return false;
        }
        closeAndWait(item, channel);
        return true;
    }

    private static void closeAndWait(Object item, Object channel) throws Exception {
        Object closing = method(netty(channel, "Channel"), "close").invoke(channel);
        try {
            method(netty(item, "ChannelFuture"), "awaitUninterruptibly", long.class).invoke(closing, Long.valueOf(2000));
        } catch (Throwable t) {
            // it closes without being waited for
        }
    }

    /** Whether the port answers at an address of this PC that another PC could use. */
    private static boolean reachable(final int at) {
        List<InetAddress> addresses = new ArrayList<InetAddress>();
        try {
            Enumeration<NetworkInterface> cards = NetworkInterface.getNetworkInterfaces();
            while (cards != null && cards.hasMoreElements() && addresses.size() < 32) {
                Enumeration<InetAddress> list = cards.nextElement().getInetAddresses();
                while (list.hasMoreElements()) {
                    InetAddress address = list.nextElement();
                    if (!address.isLoopbackAddress() && !address.isAnyLocalAddress() && !address.isMulticastAddress()) {
                        addresses.add(address);
                    }
                }
            }
        } catch (Throwable t) {
            // no list of addresses, nothing to try
        }
        final AtomicBoolean found = new AtomicBoolean();
        List<Thread> tries = new ArrayList<Thread>();
        // all at once: where nothing listens, Windows takes the whole time to say so
        for (final InetAddress address : addresses) {
            Thread one = new Thread("portal-world-probe") {
                @Override
                public void run() {
                    if (answers(address, at)) {
                        found.set(true);
                    }
                }
            };
            one.setDaemon(true);
            one.start();
            tries.add(one);
        }
        long until = System.nanoTime() + (PROBE_MS + 300) * 1000000L;
        for (Thread one : tries) {
            long left = (until - System.nanoTime()) / 1000000L;
            if (left <= 0) {
                break;
            }
            try {
                one.join(left);
            } catch (InterruptedException e) {
                break;
            }
        }
        return found.get();
    }

    private static boolean answers(InetAddress address, int at) {
        Socket socket = new Socket();
        try {
            socket.connect(new InetSocketAddress(address, at), PROBE_MS);
            return true;
        } catch (Exception e) {
            return false;
        } finally {
            try {
                socket.close();
            } catch (IOException e) {
                // closed is closed
            }
        }
    }

    private void open(Object world) throws Exception {
        Method method = opener(world.getClass());
        if (method == null) {
            throw new NoSuchMethodException("no way to open a world in " + world.getClass().getName());
        }
        Class<?>[] types = method.getParameterTypes();
        Object[] arguments = new Object[types.length];
        for (int i = 0; i < types.length; i++) {
            if (types[i] == boolean.class) {
                arguments[i] = Boolean.FALSE; // commands stay with the owner
            } else if (types[i] == int.class) {
                chosen = freePort();
                arguments[i] = Integer.valueOf(chosen);
            } else {
                Object lan = lanScope(types[i]);
                arguments[i] = lan != null ? lan : currentValue(world, types[i]);
            }
        }
        method.invoke(world, arguments);
    }

    /**
     * (GameType, boolean) in the oldest versions, (GameType, boolean, int) up to 26.1,
     * (Scope, GameType, boolean, int) in 26.2 and (Scope, boolean, int) from 26.3 on.
     */
    public static Method opener(Class<?> type) {
        Method best = null;
        int bestScore = 0;
        for (Class<?> c = type; c != null && !c.getName().equals(SERVER); c = c.getSuperclass()) {
            for (Method method : c.getDeclaredMethods()) {
                int modifiers = method.getModifiers();
                if (!Modifier.isPublic(modifiers) || Modifier.isStatic(modifiers) || Modifier.isAbstract(modifiers) || method.isSynthetic()) {
                    continue;
                }
                int score = score(method);
                if (score > bestScore) {
                    best = method;
                    bestScore = score;
                }
            }
        }
        return best;
    }

    private static int score(Method method) {
        Class<?>[] p = method.getParameterTypes();
        Class<?> result = method.getReturnType();
        int n = p.length;
        if (n == 2 && result == String.class && isObject(p[0]) && p[1] == boolean.class) {
            return 1;
        }
        if (result != boolean.class || n < 3 || p[n - 1] != int.class || p[n - 2] != boolean.class) {
            return 0;
        }
        if (n == 3 && isObject(p[0])) {
            return lanScope(p[0]) != null ? 3 : 2;
        }
        return n == 4 && lanScope(p[0]) != null && isObject(p[1]) ? 4 : 0;
    }

    private static boolean isObject(Class<?> type) {
        return !type.isPrimitive() && !type.isArray() && !type.getName().startsWith("java.");
    }

    private static Object lanScope(Class<?> type) {
        Object[] values = type.getEnumConstants();
        if (values != null) {
            for (Object value : values) {
                if (((Enum<?>) value).name().equals("LAN")) {
                    return value;
                }
            }
        }
        return null;
    }

    /** The world's own game mode, read from whichever getter gives one; null lets the game choose the same. */
    private static Object currentValue(Object world, Class<?> type) {
        for (Method method : world.getClass().getMethods()) {
            if (method.getReturnType() == type && method.getParameterTypes().length == 0 && !Modifier.isStatic(method.getModifiers())) {
                try {
                    Object value = method.invoke(world);
                    if (value != null) {
                        return value;
                    }
                } catch (Exception e) {
                    // the next one
                }
            }
        }
        return null;
    }

    private static int freePort() throws IOException {
        ServerSocket probe = new ServerSocket(0, 1, loopback());
        try {
            return probe.getLocalPort();
        } finally {
            probe.close();
        }
    }

    private static InetAddress loopback() throws IOException {
        return InetAddress.getByAddress(new byte[] {127, 0, 0, 1});
    }

    /** The launcher's key: read once, then gone from the disk whatever was in it. Null when there is none to use. */
    private static String readKey(String path) {
        if (path == null) {
            return null;
        }
        File file = new File(path);
        try {
            byte[] bytes = new byte[256];
            int n = 0;
            InputStream in = new FileInputStream(file);
            try {
                int got;
                while (n < bytes.length && (got = in.read(bytes, n, bytes.length - n)) > 0) {
                    n += got;
                }
            } finally {
                in.close();
            }
            String key = new String(bytes, 0, n, ASCII).trim();
            return plainKey(key) ? key : null;
        } catch (IOException e) {
            return null;
        } finally {
            if (!file.delete() && file.exists()) {
                Console.warn("the launcher's key file could not be removed after it was read");
            }
        }
    }

    private static boolean plainKey(String key) {
        if (key.length() < 16 || key.length() > 128) {
            return false;
        }
        for (int i = 0; i < key.length(); i++) {
            char c = key.charAt(i);
            if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z')) {
                return false;
            }
        }
        return true;
    }

    private synchronized void announce(String line) {
        state = line.equals("world closed") ? "" : line;
        send(line);
    }

    private synchronized void send(String line) {
        if (out == null) {
            return;
        }
        try {
            out.write((line + "\n").getBytes(ASCII));
            out.flush();
        } catch (IOException e) {
            out = null;
        }
    }
}
