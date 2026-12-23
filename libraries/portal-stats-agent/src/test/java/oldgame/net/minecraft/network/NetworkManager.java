// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.network;

import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.SocketAddress;

public class NetworkManager {
    private final SocketAddress address;

    public NetworkManager(String ip, int port) throws Exception {
        address = new InetSocketAddress(InetAddress.getByName(ip), port);
    }

    public SocketAddress func_74430_c() {
        return address;
    }
}
