// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client.multiplayer;

import java.util.HashMap;
import java.util.Map;
import net.minecraft.advancements.AdvancementHolder;
import net.minecraft.advancements.AdvancementProgress;

public class ClientAdvancements {
    private final Map<AdvancementHolder, AdvancementProgress> progress = new HashMap<>();

    public void update(AdvancementHolder holder, AdvancementProgress p) {
        progress.put(holder, p);
    }
}
