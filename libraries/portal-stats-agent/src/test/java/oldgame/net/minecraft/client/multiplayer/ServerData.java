// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client.multiplayer;

public class ServerData {
    public String field_78845_b;

    public ServerData(String ip) {
        field_78845_b = ip;
    }

    public boolean func_152585_d() {
        return false;
    }
}
