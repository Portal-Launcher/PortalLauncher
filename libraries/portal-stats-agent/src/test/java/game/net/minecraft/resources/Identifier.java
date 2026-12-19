// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.resources;

public final class Identifier {
    private final String namespace, path;

    public Identifier(String namespace, String path) {
        this.namespace = namespace;
        this.path = path;
    }

    @Override
    public String toString() {
        return namespace + ":" + path;
    }
}
