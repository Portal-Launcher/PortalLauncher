// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package it.unimi.dsi.fastutil.objects;

public interface Object2IntMap<K> extends java.util.Map<K, Integer> {
}
