// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.NetworkInterface;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.Charset;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Enumeration;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Lets the launcher open the singleplayer world that is being played, so a friend can come in.
 *
 * Nothing is open until the launcher says so, which it does when a friend was let in. The world then
 * opens the way Minecraft's own "Open to LAN" does it, with two differences: it listens on 127.0.0.1
 * only, so nobody on the same network can reach it, and it is not announced on that network. The
 * launcher carries the friend's connection to that port.
 *
 * The launcher hears "port N" only after a look at what really listens: the game took the address it was
 * given for that port, the port answers on 127.0.0.1, and it answers at no other address of this PC. A
 * listener that is wider than that is closed again where that can be done, and the launcher hears
 * "failed" either way.
 *
 * No class or method names are used, because they differ between versions and loaders. The world is the
 * subclass of MinecraftServer that the client makes, and the method that opens it is recognised by its
 * shape, which is the same one in every version from 1.7.10 to 26.4 (see NOTES.md).
 *
 * Lines to the launcher: "hello TOKEN", "world open", "port N", "failed REASON", "world closed".
 * Line from the launcher: "open".
 *
 * The reasons: "no-world", "not-opened" (the game did not open it), "not-checked" (the look at the
 * listener went wrong), "not-local" (it listened beyond this PC and was closed again) and "exposed" (it
 * listens beyond this PC and could not be closed; it stays that way until the world is left).
 */
public final class World implements Runnable {
    private static final Charset ASCII = Charset.forName("ISO-8859-1");
    private static final String SERVER = "net.minecraft.server.MinecraftServer";
    private static final String SERVER_THREAD = "Server thread";
    private static final String ANNOUNCER = "LanServerPinger";
    // how long the game has to start listening after it was asked to, and one address to answer
    private static final int LISTEN_WAIT_MS = 3000;
    private static final int PROBE_MS = 300;

    private final String token;
    private final int launcherPort;

    private volatile boolean wanted;
    private volatile Object server;
    private volatile Thread owner;
    // the port this world listens on, whoever opened it; 0 while it is closed, and until Portal's own
    // opening has been looked at
    private volatile int port;
    // from Portal's call until the look at the result is done: whatever starts to listen then is Portal's
    private volatile boolean opening;
    // the port Portal told the game to use, for as long as this world lasts; 0 where the game picks its own
    private volatile int chosen;
    // the port of the listener that bind() put on 127.0.0.1; 0 when it did not
    private volatile int kept;
    private Thread lastServerThread;   // guarded by this
    private OutputStream out;          // guarded by this
    private String state = "";         // guarded by this, sent again when the launcher connects late

    public World(String token, int launcherPort) {
        this.token = token;
        this.launcherPort = launcherPort;
    }

    void start() {
        Thread thread = new Thread(this, "portal-world");
        thread.setDaemon(true);
        thread.start();
    }

    @Override
    public void run() {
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
                if (line.trim().equals("open")) {
                    if (server == null) {
                        send("failed no-world");
                    } else if (port > 0) {
                        send("port " + port);
                    } else {
                        wanted = true;
                    }
                }
                // anything else is ignored so the launcher can grow the protocol
            }
        } catch (IOException e) {
            // the launcher is gone; a world that is open stays as it is, and can be reached from this PC only
        }
        synchronized (this) {
            out = null;
        }
    }

    /** The end of the world's constructor, on the thread that also draws the frames. */
    public void made(Object world) {
        synchronized (this) {
            server = world;
            owner = Thread.currentThread();
            port = 0;
            chosen = 0;
            kept = 0;
            wanted = false;
        }
        Thread watcher = new Thread("portal-world-watch") {
            @Override
            public void run() {
                watch();
            }
        };
        watcher.setDaemon(true);
        watcher.start();
    }

    /** Waits for the world to start and then for its end, without polling in between. */
    private void watch() {
        try {
            Thread thread = null;
            for (int i = 0; i < 600 && thread == null; i++) {
                thread = serverThread();
                if (thread == null) {
                    Thread.sleep(200);
                }
            }
            if (thread == null) {
                return;
            }
            announce("world open");
            thread.join();
            synchronized (this) {
                if (lastServerThread != thread) {
                    return;
                }
            }
            synchronized (this) {
                server = null;
                port = 0;
                chosen = 0;
                kept = 0;
                wanted = false;
            }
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
        if (!opening && (chosen <= 0 || at != chosen)) {
            port = at;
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

    /** Every frame. One read of a field unless the launcher asked for the world to be opened. */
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
        if (port > 0) {
            // it was opened while the question waited
            send("port " + port);
            return;
        }
        final Set<Thread> before = new HashSet<Thread>(java.util.Arrays.asList(threads()));
        kept = 0;
        opening = true;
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
        }
        quiet(before);
        // The answer waits for a look at what listens now. That takes a moment, which is not the game's to spend.
        try {
            Thread check = new Thread("portal-world-check") {
                @Override
                public void run() {
                    answer(world, before);
                }
            };
            check.setDaemon(true);
            check.start();
        } catch (Throwable t) {
            opening = false;
            send("failed not-checked");
        }
    }

    /** Tells the launcher where the world listens, and only when that is on this PC and nowhere else. */
    private void answer(Object world, Set<Thread> before) {
        String problem = "not-checked";
        int at = 0;
        try {
            // every version that was looked at listens before the call returns; one that does it a little later gets the time
            for (int waited = 0; waited < LISTEN_WAIT_MS && kept <= 0 && server == world; waited += 50) {
                Thread.sleep(50);
            }
            at = kept > 0 ? kept : chosen;
            problem = problemWith(world, at);
        } catch (Throwable t) {
            Console.warn("the world's listener could not be looked at, so it is not used: " + t);
        }
        quiet(before);
        synchronized (this) {
            boolean current = server == world;
            if (current && problem == null) {
                port = at;
            }
            opening = false;
            if (current) {
                send(problem == null ? "port " + at : "failed " + problem);
            }
        }
    }

    /** Null when the world listens at this port on 127.0.0.1 and nowhere else; the reason for "failed" otherwise. */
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
        if (kept <= 0 || at <= 0 || !answers(loopback(), at)) {
            return "not-opened";
        }
        return null;
    }

    /** The thread that announces the world on the local network, where there is nothing to find. */
    private static void quiet(Set<Thread> before) {
        for (Thread thread : threads()) {
            if (thread != null && !before.contains(thread) && thread.getName().startsWith(ANNOUNCER)) {
                thread.interrupt();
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
            for (Class<?> c = listener.getClass(); c != null && c != Object.class; c = c.getSuperclass()) {
                Field[] fields;
                try {
                    fields = c.getDeclaredFields();
                } catch (Throwable t) {
                    continue;
                }
                for (Field field : fields) {
                    if (Modifier.isStatic(field.getModifiers()) || !Collection.class.isAssignableFrom(field.getType())) {
                        continue;
                    }
                    Object[] items;
                    try {
                        field.setAccessible(true);
                        Object held = field.get(listener);
                        if (held == null) {
                            continue;
                        }
                        items = ((Collection<?>) held).toArray();
                    } catch (Throwable t) {
                        continue; // not ours to read here
                    }
                    for (Object item : items) {
                        try {
                            found |= item != null && closeIfWide(item);
                        } catch (Throwable t) {
                            // not a listener, or one that cannot be asked
                        }
                    }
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
        ClassLoader loader = item.getClass().getClassLoader();
        Class<?> future = Class.forName("io.netty.channel.ChannelFuture", false, loader);
        if (!future.isInstance(item)) {
            return false;
        }
        Class<?> type = Class.forName("io.netty.channel.Channel", false, loader);
        Object channel = future.getMethod("channel").invoke(item);
        Object address = type.getMethod("localAddress").invoke(channel);
        // the player's own connection to the world is in the same list, and has no address of this kind
        if (!(address instanceof InetSocketAddress)) {
            return false;
        }
        InetAddress where = ((InetSocketAddress) address).getAddress();
        if (where != null && where.isLoopbackAddress()) {
            return false;
        }
        Object closing = type.getMethod("close").invoke(channel);
        try {
            future.getMethod("awaitUninterruptibly", long.class).invoke(closing, Long.valueOf(2000));
        } catch (Throwable t) {
            // it closes without being waited for
        }
        return true;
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
