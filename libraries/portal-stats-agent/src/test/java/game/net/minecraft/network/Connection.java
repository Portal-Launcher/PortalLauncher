// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.network;

import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.SocketAddress;

public class Connection {
    private final SocketAddress remote;

    public Connection(String address, int port) throws Exception {
        remote = new InetSocketAddress(InetAddress.getByName(address), port);
    }

    public SocketAddress getRemoteAddress() {
        return remote;
    }
}
