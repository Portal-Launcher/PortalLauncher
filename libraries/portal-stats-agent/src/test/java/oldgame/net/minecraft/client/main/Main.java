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
        if (!Boolean.getBoolean("fake.late"))
            net.minecraftforge.common.MinecraftForge.touch();
        Minecraft mc = new Minecraft(new File(args[0]));
        if (Boolean.getBoolean("fake.late")) {
            Thread.sleep(150); // the agent has found the game by now
            net.minecraftforge.common.MinecraftForge.touch();
        }
        mc.direct = args.length > 2 && args[2].equals("--server");
        mc.run(args[1]);
        System.exit(0);
    }
}
