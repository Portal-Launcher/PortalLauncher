// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.network.play.client;

import net.minecraft.network.Packet;

public class C16PacketClientStatus extends Packet {
    public final EnumState state;

    public C16PacketClientStatus(EnumState state) {
        this.state = state;
    }

    public enum EnumState {
        PERFORM_RESPAWN, REQUEST_STATS, OPEN_INVENTORY_ACHIEVEMENT
    }
}
