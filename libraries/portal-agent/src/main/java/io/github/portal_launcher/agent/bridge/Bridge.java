// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.bridge;

/**
 * The one class that injected bytecode calls into. It is packed into its own tiny jar and
 * appended to the bootstrap class path, so every class loader can resolve it, including
 * loaders that cannot see the agent. It may only use java.base types.
 */
public final class Bridge {
    private static volatile Runnable windowCreateHook;
    private static volatile Runnable frameHook;

    // Plain fields on purpose: after the first call these are the whole cost of a hooked
    // method, one static read. A stale read only means the hook runs once more.
    private static boolean windowCreateDone;
    private static boolean frameDone;

    private Bridge() {
    }

    public static void install(Runnable windowCreate, Runnable frame) {
        windowCreateHook = windowCreate;
        frameHook = frame;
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
