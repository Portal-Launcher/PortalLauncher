// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.util;

import java.util.HashMap;
import java.util.Map;

public class RegistryNamespaced {
    public final Map<Integer, Object> byId = new HashMap<>();
    public final Map<Object, String> names = new HashMap<>();

    public Object func_148754_a(int id) {
        return byId.get(id);
    }

    public String func_148750_c(Object item) {
        return names.get(item);
    }
}
