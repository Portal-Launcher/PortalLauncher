// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client.network;

import net.minecraft.client.Minecraft;
import net.minecraft.network.NetworkManager;
import net.minecraft.network.Packet;

public class NetHandlerPlayClient {
    private final NetworkManager manager;

    public NetHandlerPlayClient(NetworkManager manager) {
        this.manager = manager;
    }

    public NetworkManager func_147298_b() {
        return manager;
    }

    public void func_147297_a(Packet packet) {
        Minecraft.func_71410_x().sent(packet);
    }
}
