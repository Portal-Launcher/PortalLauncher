// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 1.7.10 as Forge runs it, with exactly the members the stats agent
// looks up (SRG name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client;

import com.google.common.util.concurrent.ListenableFuture;
import java.io.File;
import java.io.FileOutputStream;
import java.util.concurrent.ConcurrentLinkedQueue;
import net.minecraft.client.entity.EntityClientPlayerMP;
import net.minecraft.client.gui.GuiScreen;
import net.minecraft.client.multiplayer.ServerData;
import net.minecraft.client.network.NetHandlerPlayClient;
import net.minecraft.item.Item;
import net.minecraft.network.NetworkManager;
import net.minecraft.network.Packet;
import net.minecraft.network.play.client.C16PacketClientStatus;
import net.minecraft.stats.StatBase;
import net.minecraft.stats.StatFileWriter;
import net.minecraft.util.Session;

/**
 * Plays two visits: one to a server with numbers of its own for modded items, one to another server that gives the same
 * number to another item. Forge puts the numbers back when the player leaves, before the agent's last copy.
 */
public class Minecraft {
    private static Minecraft instance;

    public EntityClientPlayerMP field_71439_g;
    public GuiScreen field_71462_r;
    public final File field_71412_D;
    private NetHandlerPlayClient handler;
    private ServerData server;
    private final Session session = new Session();
    private final ConcurrentLinkedQueue<Runnable> tasks = new ConcurrentLinkedQueue<>();
    private final Thread thread = Thread.currentThread();
    private int requests, offThread, taskThrew;
    private volatile long answerAt;
    /** Started with --server: one visit to that server, with no entry for it and so the entry's class never loaded. */
    public boolean direct;

    public Minecraft(File dir) {
        instance = this;
        field_71412_D = dir;
    }

    public static Minecraft func_71410_x() {
        return instance;
    }

    /** As in the real one: no player, no connection to speak of. */
    public NetHandlerPlayClient func_147114_u() {
        return field_71439_g == null ? null : handler;
    }

    public boolean func_71387_A() {
        return false;
    }

    public ServerData func_147104_D() {
        return server;
    }

    public Session func_110432_I() {
        return session;
    }

    public ListenableFuture<Object> func_152344_a(Runnable task) {
        if (Thread.currentThread() == thread)
            task.run();
        else
            tasks.add(task);
        return null;
    }

    public void sent(Packet packet) {
        if (Thread.currentThread() != thread)
            offThread++;
        if (packet instanceof C16PacketClientStatus && ((C16PacketClientStatus) packet).state == C16PacketClientStatus.EnumState.REQUEST_STATS) {
            requests++;
            answerAt = System.currentTimeMillis() + 20;
        }
    }

    private void answer(boolean second) {
        StatFileWriter s = field_71439_g.func_146107_m();
        s.set(new StatBase("stat.jump"), 7);
        s.set(new StatBase("stat.mineBlock.1"), 12);
        s.set(new StatBase("stat.mineBlock.4000"), second ? 5 : 3);
        s.set(new StatBase("stat.useItem.4001"), 9); // a number nobody has a name for
        s.set(new StatBase("stat.killEntity.CaveSpider"), 2);
        s.set(new StatBase("achievement.openInventory"), 1);
    }

    private void numbers(String modded) {
        Item.field_150901_e.byId.clear();
        Item.field_150901_e.names.clear();
        Item.set(1, "minecraft:stone");
        if (modded != null)
            Item.set(4000, modded);
    }

    private void join(String typed, String address) throws Exception {
        if (!direct)
            server = new ServerData(typed);
        handler = new NetHandlerPlayClient(new NetworkManager(address, 25565));
        field_71439_g = new EntityClientPlayerMP();
    }

    private void leave() {
        field_71439_g = null;
        handler = null;
        server = null;
        numbers("mod:the_pc_s_own");
    }

    /** Whether the class of a server's entry is loaded, as the JVM says it: a name asked for here would load it. */
    private String entryLoaded() {
        if (!direct)
            return "";
        try {
            java.lang.reflect.Method m = ClassLoader.class.getDeclaredMethod("findLoadedClass", String.class);
            m.setAccessible(true);
            return " entryLoaded=" + (m.invoke(Minecraft.class.getClassLoader(), "net.minecraft.client.multiplayer.ServerData") != null);
        } catch (Exception | LinkageError e) {
            return " entryLoaded=?";
        }
    }

    public void run(String report) throws Exception {
        long start = System.currentTimeMillis();
        int step = 0;
        numbers("mod:the_pc_s_own");
        for (;;) {
            for (Runnable r; (r = tasks.poll()) != null;) {
                try {
                    r.run();
                } catch (Throwable t) {
                    taskThrew++;
                }
            }
            if (answerAt > 0 && System.currentTimeMillis() >= answerAt && field_71439_g != null) {
                answerAt = 0;
                answer(step >= 3);
            }
            long t = System.currentTimeMillis() - start;
            if (step == 0 && t >= 300) {
                numbers("thaumcraft:blockCustomOre");
                join("play.example.com", "93.184.216.34");
                step++;
            } else if (step == 1 && t >= 1200) {
                leave();
                step++;
            } else if (step == 2 && direct && t >= 1500) {
                break;
            } else if (step == 2 && t >= 1500) {
                numbers("ic2:blockOreCopper");
                join("other.example.com", "93.184.216.35");
                step++;
            } else if (step == 3 && t >= 2400) {
                break;
            }
            Thread.sleep(1);
        }
        FileOutputStream out = new FileOutputStream(report);
        out.write(("requests=" + requests + " offThread=" + offThread + " taskThrew=" + taskThrew + entryLoaded() + "\n").getBytes("UTF-8"));
        out.close();
    }
}
