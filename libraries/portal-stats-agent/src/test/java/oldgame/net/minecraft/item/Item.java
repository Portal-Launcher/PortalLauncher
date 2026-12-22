// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.item;

import net.minecraft.util.RegistryNamespaced;

public class Item {
    public static final RegistryNamespaced field_150901_e = new RegistryNamespaced();

    public static void set(int id, String name) {
        Object item = new Object();
        field_150901_e.byId.put(id, item);
        field_150901_e.names.put(item, name);
    }
}
