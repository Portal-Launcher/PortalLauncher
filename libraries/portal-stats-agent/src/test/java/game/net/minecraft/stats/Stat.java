// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.stats;

import net.minecraft.world.scores.criteria.ObjectiveCriteria;

/** The game names a statistic "minecraft.mined:minecraft.stone": both ids with the colon written as a dot. */
public final class Stat extends ObjectiveCriteria {
    public Stat(String type, String value) {
        super(type.replace(":", ".") + ":" + value.replace(":", "."));
    }
}
