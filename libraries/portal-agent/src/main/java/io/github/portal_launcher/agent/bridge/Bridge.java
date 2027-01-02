// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.bridge;

import java.io.IOException;
import java.net.InetAddress;
import java.net.SocketAddress;
import java.util.function.BiFunction;
import java.util.function.Consumer;

/**
 * The one class that injected bytecode calls into. It is packed into its own tiny jar and
 * appended to the bootstrap class path, so every class loader can resolve it, including
 * loaders that cannot see the agent. It may only use java.base types.
 */
public final class Bridge {
    private static volatile Runnable windowCreateHook;
    private static volatile Runnable frameHook;
    private static volatile Runnable meterHook;
    private static volatile Consumer<Object> worldHook;
    private static volatile BiFunction<InetAddress, Integer, InetAddress> bindHook;
    private static volatile Consumer<Object> boundHook;
    private static volatile Consumer<Object> announcerHook;
    private static volatile Runnable pollHook;

    // Plain fields on purpose: after the first call these are the whole cost of a hooked
    // method, one static read. A stale read only means the hook runs once more.
    private static boolean windowCreateDone;
    private static boolean frameDone;

    private Bridge() {
    }

    /** What the game asks of this PC while it is in the launcher's sandbox. */
    public interface Box {
        /** Something could not be opened. */
        void denied(String path);

        /** The full name of a file, null when it has to be looked for the usual way. */
        String realPath(String path);

        /** Where to connect to instead. */
        SocketAddress connect(SocketAddress address) throws IOException;

        /** A program is about to be started. Null when it may try. */
        Process start(ProcessBuilder builder);

        /** True when the launcher was asked to open it. */
        boolean open(String what);
    }

    private static volatile Box box;

    public static void installBox(Box inside) {
        box = inside;
    }

    public static void denied(String path) {
        Box to = box;
        if (to != null && path != null) {
            to.denied(path);
        }
    }

    public static String realPath(String path) {
        Box to = box;
        return to != null ? to.realPath(path) : null;
    }

    public static SocketAddress connect(SocketAddress address) throws IOException {
        Box to = box;
        return to != null ? to.connect(address) : address;
    }

    public static Process start(ProcessBuilder builder) {
        Box to = box;
        return to != null ? to.start(builder) : null;
    }

    public static boolean open(Object what) {
        Box to = box;
        return to != null && what != null && to.open(what.toString());
    }

    public static void install(Runnable windowCreate, Runnable frame) {
        install(windowCreate, frame, null);
    }

    /** The meter hook, when there is one, runs on every swap, the frame hook only on the first. */
    public static void install(Runnable windowCreate, Runnable frame, Runnable meter) {
        windowCreateHook = windowCreate;
        frameHook = frame;
        meterHook = meter;
    }

    /**
     * The world's hooks: the world was made, the game is about to listen and has just listened, the game's LAN
     * announcer is starting, and the window's events are being read (every frame, on the thread that draws).
     */
    public static void installWorld(Consumer<Object> world, BiFunction<InetAddress, Integer, InetAddress> bind, Consumer<Object> bound,
                                    Consumer<Object> announcer, Runnable poll) {
        worldHook = world;
        bindHook = bind;
        boundHook = bound;
        announcerHook = announcer;
        pollHook = poll;
    }

    /** The singleplayer world was made. */
    public static void world(Object server) {
        Consumer<Object> hook = worldHook;
        if (hook != null) {
            hook.accept(server);
        }
    }

    /** The game is about to listen for players. Returns the address it listens on. */
    public static InetAddress bind(InetAddress address, int port) {
        BiFunction<InetAddress, Integer, InetAddress> hook = bindHook;
        return hook != null ? hook.apply(address, port) : address;
    }

    /** The game listens now; the object is the one that listens. */
    public static void bound(Object listener) {
        Consumer<Object> hook = boundHook;
        if (hook != null) {
            hook.accept(listener);
        }
    }

    /** The game's LAN announcer thread is about to announce; the object is that thread. */
    public static void announcer(Object thread) {
        Consumer<Object> hook = announcerHook;
        if (hook != null) {
            hook.accept(thread);
        }
    }

    /**
     * Entry of glfwPollEvents, SDL_PollEvent or Display.update(boolean). Unlike the buffer swap, both of Minecraft's backends
     * read the window's events, OpenGL and Vulkan alike, every frame and on the thread that draws.
     */
    public static void poll() {
        Runnable hook = pollHook;
        if (hook != null) {
            hook.run();
        }
    }

    /** Entry of glfwCreateWindow, SDL_CreateWindow or Display.create. May block while the launcher gate is closed. */
    public static void windowCreate() {
        if (windowCreateDone) {
            return;
        }
        Runnable hook = windowCreateHook;
        if (hook != null) {
            hook.run();
        }
        windowCreateDone = true;
    }

    /** Entry of glfwSwapBuffers, SDL_GL_SwapWindow or Display.update. */
    public static void frame() {
        Runnable meter = meterHook;
        if (meter != null) {
            meter.run();
        }
        if (frameDone) {
            return;
        }
        frameDone = true;
        Runnable hook = frameHook;
        if (hook != null) {
            hook.run();
        }
    }
}
