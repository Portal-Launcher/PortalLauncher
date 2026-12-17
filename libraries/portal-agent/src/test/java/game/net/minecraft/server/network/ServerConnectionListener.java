package net.minecraft.server.network;

import java.net.InetAddress;

public class ServerConnectionListener {
    public InetAddress address;
    public int port;

    public void startTcpServerListener(InetAddress address, int port) {
        synchronized (this) {
            this.address = address;
            this.port = port;
        }
    }
}
