// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client.multiplayer;

import net.minecraft.client.Minecraft;
import net.minecraft.network.protocol.Packet;

public abstract class ClientCommonPacketListenerImpl {
    public void send(Packet<?> packet) {
        Minecraft.getInstance().sent(packet);
    }
}
