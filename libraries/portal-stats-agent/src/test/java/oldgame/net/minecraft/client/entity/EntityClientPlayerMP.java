// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client.entity;

import net.minecraft.stats.StatFileWriter;

public class EntityClientPlayerMP {
    private final StatFileWriter stats = new StatFileWriter();

    public StatFileWriter func_146107_m() {
        return stats;
    }
}
