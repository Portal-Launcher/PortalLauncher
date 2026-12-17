// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.Charset;
import java.util.HashSet;
import java.util.Set;

/**
 * Lets the launcher open the singleplayer world that is being played, so a friend can come in.
 *
 * Nothing is open until the launcher says so, which it does when a friend was let in. The world then
 * opens the way Minecraft's own "Open to LAN" does it, with two differences: it listens on 127.0.0.1
 * only, so nobody on the same network can reach it, and it is not announced on that network. The
 * launcher carries the friend's connection to that port.
 *
 * No class or method names are used, because they differ between versions and loaders. The world is the
 * subclass of MinecraftServer that the client makes, and the method that opens it is recognised by its
 * shape, which is the same one in every version from 1.7.10 to 26.4 (see NOTES.md).
 *
 * Lines to the launcher: "hello TOKEN", "world open", "port N", "failed REASON", "world closed".
 * Line from the launcher: "open".
 */
public final class World implements Runnable {
    private static final Charset ASCII = Charset.forName("ISO-8859-1");
    private static final String SERVER = "net.minecraft.server.MinecraftServer";
    private static final String SERVER_THREAD = "Server thread";
    private static final String ANNOUNCER = "LanServerPinger";

    private final String token;
    private final int launcherPort;

    private volatile boolean wanted;
    private volatile Object server;
    private volatile Thread owner;
    // the port this world listens on, whoever opened it; 0 while it is closed
    private volatile int port;
    private volatile boolean opening;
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
        server = world;
        owner = Thread.currentThread();
        port = 0;
        wanted = false;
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
            server = null;
            port = 0;
            wanted = false;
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

    /** The game is about to listen on a port. Portal's own opening stays on this PC. */
    public InetAddress bind(InetAddress address, int at) {
        port = at;
        if (!opening) {
            return address;
        }
        try {
            return loopback();
        } catch (IOException e) {
            throw new IllegalStateException(e);
        }
    }

    /** Every frame. One read of a field unless the launcher asked for the world to be opened. */
    void frame() {
        if (!wanted || Thread.currentThread() != owner) {
            return;
        }
        wanted = false;
        Object world = server;
        if (world == null) {
            send("failed no-world");
            return;
        }
        try {
            open(world);
        } catch (Throwable t) {
            Throwable cause = t instanceof InvocationTargetException && t.getCause() != null ? t.getCause() : t;
            // the port is open once the game asked for it, even when something after that went wrong
            if (port <= 0) {
                Console.warn("the world could not be opened for friends: " + cause);
            }
        }
        send(port > 0 ? "port " + port : "failed not-opened");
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
                arguments[i] = freePort();
            } else {
                Object lan = lanScope(types[i]);
                arguments[i] = lan != null ? lan : currentValue(world, types[i]);
            }
        }
        Set<Thread> before = new HashSet<Thread>(java.util.Arrays.asList(threads()));
        opening = true;
        try {
            method.invoke(world, arguments);
        } finally {
            opening = false;
            for (Thread thread : threads()) {
                // announces the world on the local network, where there is nothing to find
                if (thread != null && !before.contains(thread) && thread.getName().startsWith(ANNOUNCER)) {
                    thread.interrupt();
                }
            }
        }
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
