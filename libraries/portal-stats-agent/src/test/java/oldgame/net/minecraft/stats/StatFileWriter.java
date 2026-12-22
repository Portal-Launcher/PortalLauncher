// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.stats;

import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import net.minecraft.util.TupleIntJsonSerializable;

public class StatFileWriter {
    protected final Map<StatBase, TupleIntJsonSerializable> field_150875_a = new ConcurrentHashMap<>();

    public void set(StatBase stat, int value) {
        TupleIntJsonSerializable t = field_150875_a.get(stat);
        if (t == null)
            field_150875_a.put(stat, t = new TupleIntJsonSerializable());
        t.value = value;
    }
}
