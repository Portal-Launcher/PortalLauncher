// SPDX-License-Identifier: GPL-3.0-only
package net.minecraft.client.main;

import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

import net.minecraft.client.Minecraft;

/**
 * The fake game. What it does is chosen with system properties:
 * fake.api=glfw|lwjgl2, fake.frames, fake.swapSleepMillis (pause after every swap),
 * fake.loadMillis (pretend loading time before the window),
 * fake.title (class loaded as the title screen), fake.expect=hooked|plain.
 * Every line it prints starts with "GAME " so tests can tell it from the agent's markers.
 */
public final class Main {
    private Main() {
    }

    public static void main(String[] args) throws Exception {
        String api = System.getProperty("fake.api", "glfw");
        int frames = Integer.getInteger("fake.frames", 3);
        long loadMillis = Long.getLong("fake.loadMillis", 0L);
        long swapSleep = Long.getLong("fake.swapSleepMillis", 0L);
        String title = System.getProperty("fake.title", "net.minecraft.client.gui.screens.TitleScreen");

        System.out.println("GAME main loader=" + Main.class.getClassLoader().getClass().getSimpleName());
        new Minecraft();
        System.out.println("GAME bridge-on-bootstrap=" + bridgeOnBootstrap());
        System.out.println("GAME hooks=" + hookMethods(api.equals("lwjgl2") ? "org.lwjgl.opengl.Display" : "org.lwjgl.glfw.GLFW"));

        if (loadMillis > 0) {
            Thread.sleep(loadMillis);
        }

        if (api.equals("lwjgl2")) {
            org.lwjgl.opengl.Display.create();
            for (int i = 0; i < frames; i++) {
                org.lwjgl.opengl.Display.update();
                pause(swapSleep);
            }
        } else {
            org.lwjgl.glfw.GLFW.glfwInit();
            long window = org.lwjgl.glfw.GLFW.glfwCreateWindow(854, 480, "Minecraft", 0L, 0L);
            for (int i = 0; i < frames; i++) {
                org.lwjgl.glfw.GLFW.glfwSwapBuffers(window);
                pause(swapSleep);
            }
        }

        Class.forName(title);
        System.out.println("GAME mixin=" + System.getProperty("fake.mixin.applied"));
        System.out.println("GAME done");
    }

    private static void pause(long millis) throws InterruptedException {
        if (millis > 0) {
            Thread.sleep(millis);
        }
    }

    private static boolean bridgeOnBootstrap() {
        try {
            Class.forName("io.github.portal_launcher.agent.bridge.Bridge", false, null);
            return true;
        } catch (ClassNotFoundException e) {
            return false;
        }
    }

    /** Names of the methods the agent added to the class, empty when it was not touched. */
    private static String hookMethods(String className) throws Exception {
        List<String> names = new ArrayList<String>();
        for (Method method : Class.forName(className).getDeclaredMethods()) {
            if (method.getName().startsWith("portal$")) {
                names.add(method.getName());
            }
        }
        Collections.sort(names);
        return names.toString();
    }
}
