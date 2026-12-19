// SPDX-License-Identifier: GPL-3.0-only
// The stand-in game's entry, as vanilla's: it names its thread "Render thread" and makes the game.
package net.minecraft.client.main;

import java.io.File;
import net.minecraft.client.Minecraft;

public final class Main {
    public static void main(String[] args) throws Exception {
        if (args.length > 0 && args[0].equals("--exit"))
            return; // for timing how long a JVM takes to start, with the agent and without
        Thread.currentThread().setName("Render thread");
        Minecraft mc = new Minecraft(new File(args[0]));
        mc.run(args[1]);
        System.exit(0);
    }
}
