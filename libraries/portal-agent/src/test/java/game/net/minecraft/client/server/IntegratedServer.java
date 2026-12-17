package net.minecraft.client.server;

import java.net.InetAddress;

import net.minecraft.server.MinecraftServer;
import net.minecraft.server.network.ServerConnectionListener;

public class IntegratedServer extends MinecraftServer {
    public final ServerConnectionListener listener = new ServerConnectionListener();
    public Mode opened;

    public IntegratedServer(boolean early) {
        if (early) {
            return;
        }
        opened = null;
    }

    public boolean publishServer(Mode mode, boolean commands, int port) {
        opened = mode;
        listener.startTcpServerListener((InetAddress) null, port);
        return !commands;
    }
}
