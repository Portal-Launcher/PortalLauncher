// SPDX-License-Identifier: GPL-3.0-only
package org.lwjgl.opengl;

/** Stand-in for the LWJGL 2 Display class used by Minecraft 1.12.2 and older. */
public final class Display {
    private static int spin;
    private static int updates;

    private Display() {
    }

    public static void create() throws Exception {
        create("default pixel format");
    }

    public static void create(String pixelFormat) throws Exception {
        System.out.println("GAME window-created");
    }

    public static void update() {
        update(true);
    }

    public static void update(boolean processMessages) {
        while (spin > 0) {
            spin--;
        }
        updates++;
        if (updates == 1) {
            System.out.println("GAME first-update");
        }
    }
}
