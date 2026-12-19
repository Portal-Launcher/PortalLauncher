// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for Minecraft 26.1's Minecraft class: the members the stats agent looks up, with the names and
// descriptors names.txt gives for 26.1, and a game loop that plays a script of server visits. The script, and what
// a real game does at each step, is in the comments of run().
package net.minecraft.client;

import java.io.File;
import java.io.FileOutputStream;
import java.time.Instant;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.Executor;
import net.minecraft.advancements.AdvancementHolder;
import net.minecraft.advancements.AdvancementProgress;
import net.minecraft.advancements.CriterionProgress;
import net.minecraft.client.gui.screens.Screen;
import net.minecraft.client.gui.screens.achievement.StatsScreen;
import net.minecraft.client.multiplayer.ClientPacketListener;
import net.minecraft.client.multiplayer.ServerData;
import net.minecraft.client.player.LocalPlayer;
import net.minecraft.network.Connection;
import net.minecraft.network.protocol.Packet;
import net.minecraft.network.protocol.game.ServerboundClientCommandPacket;
import net.minecraft.resources.Identifier;
import net.minecraft.stats.Stat;

public class Minecraft implements Executor {
    private static Minecraft instance;

    public LocalPlayer player;
    public Screen screen;
    public final File gameDirectory;
    private ClientPacketListener connection;
    private ServerData server;
    private final User user = new User();
    private final ConcurrentLinkedQueue<Runnable> tasks = new ConcurrentLinkedQueue<>();
    private final Thread thread = Thread.currentThread();

    private final java.util.List<Long> taskNanos = new java.util.ArrayList<>();
    private int requests, screenRequests, offThread, tasksRun, taskThrew;
    private final ConcurrentLinkedQueue<long[]> replies = new ConcurrentLinkedQueue<>();

    public Minecraft(File gameDirectory) {
        instance = this;
        this.gameDirectory = gameDirectory;
    }

    public static Minecraft getInstance() {
        return instance;
    }

    public ClientPacketListener getConnection() {
        return connection;
    }

    public boolean isLocalServer() {
        return false;
    }

    public boolean hasSingleplayerServer() {
        return false;
    }

    public ServerData getCurrentServer() {
        return server;
    }

    public User getUser() {
        return user;
    }

    @Override
    public void execute(Runnable task) {
        tasks.add(task);
    }

    /** The server's side of the request: it answers a moment later, and the game takes the answer on its thread. */
    public void sent(Packet<?> packet) {
        if (Thread.currentThread() != thread)
            offThread++;
        if (packet instanceof ServerboundClientCommandPacket
            && ((ServerboundClientCommandPacket) packet).action == ServerboundClientCommandPacket.Action.REQUEST_STATS) {
            requests++;
            replies.add(new long[] { System.currentTimeMillis() + 20 });
        }
    }

    private void answer() {
        int asked = requests + screenRequests;
        if (Boolean.getBoolean("fake.big")) { // a player of years: 3000 statistics
            for (int i = 0; i < 3000; i++)
                player.statsForTheGame().setValue(new Stat("minecraft:mined", "minecraft:block_" + i), i + asked);
        }
        player.statsForTheGame().setValue(new Stat("minecraft:custom", "minecraft:jump"), 7 * asked);
        player.statsForTheGame().setValue(new Stat("minecraft:mined", "minecraft:stone"), 12);
        player.statsForTheGame().setValue(new Stat("minecraft:custom", "create:wrench_uses"), 3);
    }

    private void join(String typed, String address, boolean lan) throws Exception {
        connection = new ClientPacketListener(new Connection(address, 25565));
        server = new ServerData(typed, lan);
        player = new LocalPlayer();
        Instant day = Instant.parse("2026-01-01T10:00:00Z");
        connection.getAdvancements().update(new AdvancementHolder(new Identifier("minecraft", "story/root")),
            new AdvancementProgress().criterion("crafting_table", new CriterionProgress(day)));
        connection.getAdvancements().update(new AdvancementHolder(new Identifier("minecraft", "recipes/misc/torch")),
            new AdvancementProgress().criterion("has", new CriterionProgress(day)));
        connection.getAdvancements().update(new AdvancementHolder(new Identifier("minecraft", "story/mine_stone")),
            new AdvancementProgress().criterion("get_stone", new CriterionProgress(null)));
        if (Boolean.getBoolean("fake.big")) { // and 1000 advancements, modded ones among them
            for (int i = 0; i < 1000; i++)
                connection.getAdvancements().update(new AdvancementHolder(new Identifier("somemod", "quest_" + i)),
                    new AdvancementProgress().criterion("a", new CriterionProgress(day.plusSeconds(i))).criterion("b", new CriterionProgress(day)));
        }
    }

    private void leave() {
        connection = null;
        server = null;
        player = null;
        screen = null;
    }

    public void run(String report) throws Exception {
        long start = System.currentTimeMillis();
        int step = 0;
        for (;;) {
            for (Runnable r; (r = tasks.poll()) != null;) {
                tasksRun++;
                long began = System.nanoTime();
                try {
                    r.run();
                } catch (Throwable t) {
                    taskThrew++;
                }
                taskNanos.add(System.nanoTime() - began);
            }
            for (long[] due; (due = replies.peek()) != null && due[0] <= System.currentTimeMillis();) {
                replies.poll();
                if (player != null)
                    answer();
            }
            long t = System.currentTimeMillis() - start;
            if (step == 0 && t >= 300) { // a public server, by name: asked 45 to 90 (quick: ms) after joining
                join("Play.Example.COM.", "93.184.216.34", false);
                step++;
            } else if (step == 1 && t >= 1000) { // the player opens the Statistics screen: the game asks itself
                screen = new StatsScreen();
                screenRequests++;
                replies.add(new long[] { System.currentTimeMillis() + 20 });
                step++;
            } else if (step == 2 && t >= 1300) {
                screen = null;
                step++;
            } else if (step == 3 && t >= 1500) {
                leave();
                step++;
            } else if (step == 4 && t >= 1700) { // back within 30 (quick: 1.8 s): not asked again
                join("play.example.com:25565", "93.184.216.34", false);
                step++;
            } else if (step == 5 && t >= 2600) {
                leave();
                step++;
            } else if (step == 6 && t >= 2700) { // a friend's world through Portal: 127.0.0.1, nothing kept
                join("127.0.0.1:50123", "127.0.0.1", false);
                step++;
            } else if (step == 7 && t >= 3000) {
                leave();
                step++;
            } else if (step == 8 && t >= 3100) { // a world opened to the local network: nothing kept
                join("192.168.1.20:55555", "192.168.1.20", true);
                step++;
            } else if (step == 9 && t >= 3300) {
                leave();
                step++;
            } else if (step == 10 && t >= 3400) { // the first server again, 2.4 s after it was last asked: asked
                join("play.example.com", "93.184.216.34", false);
                step++;
            } else if (step == 11 && t >= 4000) { // an advancement done while playing
                connection.getAdvancements().update(new AdvancementHolder(new Identifier("minecraft", "story/mine_stone")),
                    new AdvancementProgress().criterion("get_stone", new CriterionProgress(Instant.parse("2026-01-02T10:00:00Z"))));
                step++;
            } else if (step == 12 && t >= 4300) {
                break; // the game closes while still on the server
            }
            Thread.sleep(1);
        }
        java.util.Collections.sort(taskNanos);
        long median = taskNanos.isEmpty() ? 0 : taskNanos.get(taskNanos.size() / 2), max = taskNanos.isEmpty() ? 0 : taskNanos.get(taskNanos.size() - 1);
        long cpu = -1, alloc = -1;
        java.lang.management.ThreadMXBean mx = java.lang.management.ManagementFactory.getThreadMXBean();
        for (Thread th : Thread.getAllStackTraces().keySet()) {
            if (th.getName().equals("Portal stats")) {
                cpu = mx.getThreadCpuTime(th.getId());
                try {
                    alloc = (Long) Class.forName("com.sun.management.ThreadMXBean").getMethod("getThreadAllocatedBytes", long.class).invoke(mx, th.getId());
                } catch (Throwable e) {
                    // not on every Java
                }
            }
        }
        FileOutputStream out = new FileOutputStream(report);
        out.write(("requests=" + requests + " screenRequests=" + screenRequests + " offThread=" + offThread + " tasks=" + tasksRun
            + " taskThrew=" + taskThrew + " taskMedianUs=" + median / 1000 + " taskMaxUs=" + max / 1000 + " agentCpuMs=" + cpu / 1000000
            + " agentAllocKB=" + alloc / 1024 + "\n").getBytes("UTF-8"));
        out.close();
    }
}
