// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.stats;

import it.unimi.dsi.fastutil.objects.Object2IntMap;
import it.unimi.dsi.fastutil.objects.Object2IntOpenHashMap;

public class StatsCounter {
    protected final Object2IntMap<Stat> stats = new Object2IntOpenHashMap<>();

    /** What the game does with each number of the server's answer, on its own thread. */
    public void setValue(Stat stat, int value) {
        stats.put(stat, value);
    }
}
