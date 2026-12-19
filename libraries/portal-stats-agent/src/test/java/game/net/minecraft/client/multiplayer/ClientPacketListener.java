// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client.multiplayer;

import net.minecraft.network.Connection;

public class ClientPacketListener extends ClientCommonPacketListenerImpl {
    private final Connection connection;
    private final ClientAdvancements advancements = new ClientAdvancements();

    public ClientPacketListener(Connection connection) {
        this.connection = connection;
    }

    public ClientAdvancements getAdvancements() {
        return advancements;
    }

    public Connection getConnection() {
        return connection;
    }
}
