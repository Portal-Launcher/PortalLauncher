// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.util;

public class TupleIntJsonSerializable {
    public int value;

    public int func_151189_a() {
        return value;
    }
}
