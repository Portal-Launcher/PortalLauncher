// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client.player;

import net.minecraft.stats.StatsCounter;

public class LocalPlayer {
    private final StatsCounter stats = new StatsCounter();

    public StatsCounter getStats() {
        if (Boolean.getBoolean("fake.throw"))
            throw new IllegalStateException("a game that throws");
        return stats;
    }

    /** What the stand-in game itself uses: it never throws, so a game that throws throws at the agent alone. */
    public StatsCounter statsForTheGame() {
        return stats;
    }
}
