// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.bridge;

import java.net.InetAddress;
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

    // Plain fields on purpose: after the first call these are the whole cost of a hooked
    // method, one static read. A stale read only means the hook runs once more.
    private static boolean windowCreateDone;
    private static boolean frameDone;

    private Bridge() {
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

    public static void installWorld(Consumer<Object> world, BiFunction<InetAddress, Integer, InetAddress> bind) {
        worldHook = world;
        bindHook = bind;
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

    /** Entry of glfwCreateWindow or Display.create. May block while the launcher gate is closed. */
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

    /** Entry of glfwSwapBuffers or Display.update. */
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
