// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.io.File;
import java.lang.instrument.Instrumentation;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

/** Keeps a recent gameplay frame and saves it when the player leaves the world. */
final class SessionCover implements Runnable {
    private final Instrumentation instrumentation;
    private final Path target;
    // Same rule as Players: only the thread premain ran on (the game's render thread) may touch
    // game classes, never a mod loader's loading-screen thread.
    private final Thread gameThread = Thread.currentThread();
    private Class<?> clientClass;
    private Class<?> screenshotClass;
    private AutoCloseable image;
    private long next;
    private boolean playing;
    private boolean unavailable;

    SessionCover(Instrumentation instrumentation, Path target) {
        this.instrumentation = instrumentation;
        this.target = target;
        Runtime.getRuntime().addShutdownHook(new Thread(new Runnable() {
            @Override public void run() { save(false); }
        }, "portal-cover-exit"));
    }

    private static Object call(Object target, String... names) throws Exception {
        Class<?> type = target instanceof Class<?> ? (Class<?>) target : target.getClass();
        for (String name : names) {
            try {
                return type.getMethod(name).invoke(target instanceof Class<?> ? null : target);
            } catch (NoSuchMethodException ignored) { }
        }
        throw new NoSuchMethodException(type.getName());
    }

    private static Object field(Object target, String... names) throws Exception {
        for (String name : names) {
            try {
                Field value = target.getClass().getField(name);
                return value.get(target);
            } catch (NoSuchFieldException ignored) { }
        }
        throw new NoSuchFieldException(target.getClass().getName());
    }

    @Override public void run() {
        if (unavailable || Thread.currentThread() != gameThread) return;
        try {
            if (clientClass == null || screenshotClass == null) {
                long now = System.nanoTime();
                if (now < next) return;
                next = now + 5_000_000_000L;
                for (Class<?> type : instrumentation.getAllLoadedClasses()) {
                    String name = type.getName();
                    if (name.equals("net.minecraft.client.Minecraft") || name.equals("net.minecraft.client.MinecraftClient") || name.equals("net.minecraft.class_310")) clientClass = type;
                    if (name.equals("net.minecraft.client.Screenshot") || name.equals("net.minecraft.client.ScreenshotRecorder") || name.equals("net.minecraft.class_318")) screenshotClass = type;
                }
                if (clientClass != null && screenshotClass == null) {
                    for (String name : new String[] {"net.minecraft.client.Screenshot", "net.minecraft.client.ScreenshotRecorder", "net.minecraft.class_318"}) {
                        try { screenshotClass = Class.forName(name, false, clientClass.getClassLoader()); break; }
                        catch (ClassNotFoundException ignored) { }
                    }
                }
                if (clientClass == null || screenshotClass == null) return;
                next = 0;
            }
            Object client = call(clientClass, "getInstance", "method_1551", "getMinecraft", "func_71410_x");
            boolean inWorld = field(client, "level", "world", "field_1687") != null;
            if (!inWorld) {
                if (playing) save(true);
                playing = false;
                next = 0;
                return;
            }
            playing = true;
            // Preserve the gameplay frame when a menu is opened before disconnecting.
            if (field(client, "screen", "currentScreen", "field_1755") != null) return;
            long now = System.nanoTime();
            if (now < next) return;
            next = now + 5_000_000_000L;
            Object framebuffer = call(client, "getMainRenderTarget", "getFramebuffer", "method_1522");
            for (Method method : screenshotClass.getMethods()) {
                Class<?>[] args = method.getParameterTypes();
                if (Modifier.isStatic(method.getModifiers()) && args.length == 1 && args[0].isInstance(framebuffer) && AutoCloseable.class.isAssignableFrom(method.getReturnType())) {
                    AutoCloseable fresh = (AutoCloseable) method.invoke(null, framebuffer);
                    synchronized (this) {
                        if (image != null) image.close();
                        image = fresh;
                    }
                    return;
                }
            }
            unavailable = true;
        } catch (Throwable ignored) {
            unavailable = true;
            // A mapping or graphics failure leaves the game running normally.
        }
    }

    private void save(boolean background) {
        final AutoCloseable captured;
        synchronized (this) {
            captured = image;
            image = null;
        }
        if (captured == null) return;
        Runnable write = new Runnable() {
            @Override public void run() {
                Path temporary = null;
                try {
                    Files.createDirectories(target.getParent());
                    temporary = Files.createTempFile(target.getParent(), "session-", ".png");
                    for (Method method : captured.getClass().getMethods()) {
                        Class<?>[] args = method.getParameterTypes();
                        if (!Modifier.isStatic(method.getModifiers()) && method.getReturnType() == void.class && args.length == 1 && (args[0] == Path.class || args[0] == File.class)) {
                            method.invoke(captured, args[0] == Path.class ? temporary : temporary.toFile());
                            Files.move(temporary, target, StandardCopyOption.REPLACE_EXISTING);
                            return;
                        }
                    }
                } catch (Throwable ignored) {
                    // Keep the previous cover if writing fails.
                } finally {
                    try { captured.close(); } catch (Exception ignored) { }
                    if (temporary != null) try { Files.deleteIfExists(temporary); } catch (Exception ignored) { }
                }
            }
        };
        if (background) {
            Thread worker = new Thread(write, "portal-session-cover");
            worker.setDaemon(false);
            worker.start();
        } else {
            write.run();
        }
    }
}
