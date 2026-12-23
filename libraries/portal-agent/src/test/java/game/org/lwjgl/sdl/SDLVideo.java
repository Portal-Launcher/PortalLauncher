// SPDX-License-Identifier: GPL-3.0-only
package org.lwjgl.sdl;

/** The part of LWJGL's SDL window calls that Minecraft uses from 26.3 on, without a window. */
public final class SDLVideo {
    private SDLVideo() {
    }

    public static long SDL_CreateWindow(CharSequence title, int width, int height, long flags) {
        return title.length() + width + height + flags;
    }

    public static boolean SDL_GL_SwapWindow(long window) {
        return window != 0;
    }
}
