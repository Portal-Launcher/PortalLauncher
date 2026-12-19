package net.minecraft.client.server;

/** Stands in for the game's LAN announcer: a thread that names itself after it and sends until it is interrupted. */
public class LanServerPinger extends Thread {
    public volatile int sent;

    public LanServerPinger() {
        super("LanServerPinger #1");
    }

    @Override
    public void run() {
        while (!isInterrupted()) {
            sent++;
            try {
                Thread.sleep(10);
            } catch (InterruptedException e) {
                return;
            }
        }
    }
}
