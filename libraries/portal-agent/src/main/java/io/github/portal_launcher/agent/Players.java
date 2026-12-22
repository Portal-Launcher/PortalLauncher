// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.lang.instrument.Instrumentation;
import java.lang.reflect.Method;
import java.util.Collection;
import java.util.UUID;
import java.util.HashMap;
import java.util.Map;

/** Reads the server player list on the render thread, at most once every five seconds. */
final class Players implements Runnable {
    private final Instrumentation instrumentation;
    // Built in premain, so this is the JVM main thread, which becomes the game's render thread.
    // Forge and NeoForge also swap buffers on their own loading-screen thread; reflecting on game
    // classes from there loads them under the wrong context loader and breaks Forge's event bus.
    private final Thread gameThread = Thread.currentThread();
    private Class<?> clientClass;
    private long next;
    private int searches;
    private final Map<UUID, String> names = new HashMap<UUID, String>();
    private final Map<UUID, Long> reported = new HashMap<UUID, Long>();

    Players(Instrumentation instrumentation) {
        this.instrumentation = instrumentation;
    }

    private static Object call(Object target, String... names) throws ReflectiveOperationException {
        Class<?> type = target instanceof Class<?> ? (Class<?>) target : target.getClass();
        for (String name : names) {
            try {
                Method method = type.getMethod(name);
                return method.invoke(target instanceof Class<?> ? null : target);
            } catch (NoSuchMethodException ignored) {
                // Try the next mapping.
            }
        }
        throw new NoSuchMethodException(type.getName());
    }

    @Override
    public void run() {
        if (Thread.currentThread() != gameThread) return;
        // Not found by any name so far: looking for it walks every loaded class, so that is not done all game long.
        if (clientClass == null && searches >= SessionCover.SEARCHES) return;
        long now = System.nanoTime();
        if (now < next) return;
        next = now + 5_000_000_000L;
        try {
            if (clientClass == null) {
                searches++;
                for (Class<?> type : instrumentation.getAllLoadedClasses()) {
                    String name = type.getName();
                    if (name.equals("net.minecraft.client.Minecraft") ||
                            name.equals("net.minecraft.client.MinecraftClient") || name.equals("net.minecraft.class_310")) {
                        clientClass = type;
                        break;
                    }
                }
            }
            if (clientClass == null) return;
            Object client = call(clientClass, "getInstance", "method_1551", "getMinecraft", "func_71410_x");
            Object connection = call(client, "getConnection", "getNetworkHandler", "method_1562", "getNetHandler", "func_147114_u");
            if (connection == null) return;
            Object players = call(connection, "getOnlinePlayers", "getPlayerList", "method_2880", "getPlayerInfoMap", "func_175106_d");
            if (!(players instanceof Collection<?>)) return;
            UUID self = null;
            try {
                Object session = call(client, "getUser", "getSession", "method_1548", "func_110432_I");
                Object id = call(session, "getProfileId", "getUuidOrNull", "getUuid", "method_44717", "method_1673", "getPlayerID", "func_148255_b");
                if (id instanceof UUID) self = (UUID) id;
                else if (id instanceof String) {
                    String text = (String) id;
                    if (text.matches("[0-9a-fA-F]{32}"))
                        text = text.substring(0, 8) + "-" + text.substring(8, 12) + "-" + text.substring(12, 16) + "-" + text.substring(16, 20) + "-" + text.substring(20);
                    self = UUID.fromString(text);
                }
            } catch (ReflectiveOperationException | IllegalArgumentException ignored) {
                return; // Never add the local player if their identity is unavailable.
            }
            if (self == null) return;
            int count = 0;
            for (Object player : (Collection<?>) players) {
                if (++count > 200) break;
                Object profile = call(player, "getProfile", "getGameProfile", "method_2966", "func_178845_a");
                Object id = call(profile, "getId", "id");
                Object name = call(profile, "getName", "name");
                if (id instanceof UUID && name instanceof String && !id.equals(self) &&
                        ((String) name).matches("[A-Za-z0-9_]{1,16}")) {
                    UUID uuid = (UUID) id;
                    Long previous = reported.get(uuid);
                    if (!name.equals(names.get(uuid)) || previous == null || now - previous >= 60_000_000_000L) {
                        Console.line("PORTAL_PLAYER " + id + " " + name);
                        names.put(uuid, (String) name);
                        reported.put(uuid, now);
                    }
                    if (names.size() > 1000) { names.clear(); reported.clear(); }
                }
            }
        } catch (Throwable ignored) {
            // Unsupported mappings leave detection unavailable and the game untouched.
        }
    }
}
