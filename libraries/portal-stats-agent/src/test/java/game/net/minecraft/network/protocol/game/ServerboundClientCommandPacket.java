// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.network.protocol.game;

import net.minecraft.network.protocol.Packet;

public final class ServerboundClientCommandPacket implements Packet<Object> {
    public final Action action;

    public ServerboundClientCommandPacket(Action action) {
        this.action = action;
    }

    public enum Action {
        PERFORM_RESPAWN, REQUEST_STATS
    }
}
