// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client.multiplayer;

public class ServerData {
    public String ip;
    private final boolean lan;

    public ServerData(String ip, boolean lan) {
        this.ip = ip;
        this.lan = lan;
    }

    public boolean isRealm() {
        return false;
    }

    public boolean isLan() {
        return lan;
    }
}
