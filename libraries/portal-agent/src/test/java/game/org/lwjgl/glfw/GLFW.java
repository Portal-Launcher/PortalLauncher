// SPDX-License-Identifier: GPL-3.0-only
package org.lwjgl.glfw;

import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;

/** Stand-in for LWJGL's GLFW: same class and method names, nothing real behind them. */
public final class GLFW {
    private static int spin;
    private static int swaps;

    private GLFW() {
    }

    public static boolean glfwInit() {
        return true;
    }

    // like the real one, this overload ends up in the ByteBuffer one
    public static long glfwCreateWindow(int width, int height, CharSequence title, long monitor, long share) {
        return glfwCreateWindow(width, height, ByteBuffer.wrap(title.toString().getBytes(StandardCharsets.UTF_8)),
                monitor, share);
    }

    public static long glfwCreateWindow(int width, int height, ByteBuffer title, long monitor, long share) {
        System.out.println("GAME window-created");
        return 42L;
    }

    // The loop makes the very first instruction a branch target, so the method starts with a
    // stack map frame. A call inserted at the entry must not end up inside that loop.
    public static void glfwSwapBuffers(long window) {
        while (spin > 0) {
            spin--;
        }
        swaps++;
        if (swaps == 1) {
            System.out.println("GAME first-swap");
        }
    }

    public static void glfwPollEvents() {
    }

    public static int swaps() {
        return swaps;
    }
}
