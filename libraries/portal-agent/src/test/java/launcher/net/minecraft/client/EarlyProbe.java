// SPDX-License-Identifier: GPL-3.0-only
package net.minecraft.client;

/** A net.minecraft.client class that lives on the app class path next to the fake loader. */
public final class EarlyProbe {
    private EarlyProbe() {
    }

    public static void touch() {
        System.out.println("GAME early-probe");
    }
}
