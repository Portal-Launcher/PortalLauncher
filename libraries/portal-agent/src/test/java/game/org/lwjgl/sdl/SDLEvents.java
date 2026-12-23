// SPDX-License-Identifier: GPL-3.0-only
package org.lwjgl.sdl;

/** The part of LWJGL's SDL events that Minecraft uses from 26.3 on, without a window. */
public final class SDLEvents {
    private SDLEvents() {
    }

    public static void SDL_PumpEvents() {
    }

    public static boolean SDL_PollEvent(Object event) {
        return event != null;
    }
}
