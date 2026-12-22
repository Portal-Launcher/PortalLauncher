// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.stats;

public class StatBase {
    public final String field_75975_e;

    public StatBase(String id) {
        field_75975_e = id;
    }

    @Override
    public boolean equals(Object o) {
        return o instanceof StatBase && ((StatBase) o).field_75975_e.equals(field_75975_e);
    }

    @Override
    public int hashCode() {
        return field_75975_e.hashCode();
    }
}
