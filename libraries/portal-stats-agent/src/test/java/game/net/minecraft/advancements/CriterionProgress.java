// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.advancements;

import java.time.Instant;

public class CriterionProgress {
    private final Instant obtained;

    public CriterionProgress(Instant obtained) {
        this.obtained = obtained;
    }

    public Instant getObtained() {
        return obtained;
    }
}
