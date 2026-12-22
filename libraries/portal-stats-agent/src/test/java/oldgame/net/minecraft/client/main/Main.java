// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client.main;

import java.io.File;
import net.minecraft.client.Minecraft;

/** The stand-in's entry, as 1.7.10's: it names its thread "Client thread" and makes the game. */
public final class Main {
    public static void main(String[] args) throws Exception {
        Thread.currentThread().setName("Client thread");
        net.minecraftforge.common.MinecraftForge.touch();
        Minecraft mc = new Minecraft(new File(args[0]));
        mc.run(args[1]);
        System.exit(0);
    }
}
