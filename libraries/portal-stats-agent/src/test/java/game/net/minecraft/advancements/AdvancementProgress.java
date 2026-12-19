// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.advancements;

import java.util.LinkedHashMap;
import java.util.Map;

public class AdvancementProgress {
    private final Map<String, CriterionProgress> criteria = new LinkedHashMap<>();

    public AdvancementProgress criterion(String name, CriterionProgress progress) {
        criteria.put(name, progress);
        return this;
    }

    public boolean isDone() {
        for (CriterionProgress p : criteria.values()) {
            if (p.getObtained() == null)
                return false;
        }
        return !criteria.isEmpty();
    }
}
