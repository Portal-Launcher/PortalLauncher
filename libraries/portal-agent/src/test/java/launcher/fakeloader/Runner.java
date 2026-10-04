// SPDX-License-Identifier: GPL-3.0-only
package fakeloader;

import java.io.File;
import java.lang.reflect.InvocationTargetException;

import net.minecraft.client.EarlyProbe;

/**
 * What a mod loader does, reduced to its shape: it sits on the app class path, builds its own
 * class loader for the game and starts the game's main class in it.
 *
 * fake.game.dir      directory with the fake game classes (not on the class path)
 * fake.parent        system | null | blocking, who the game loader delegates to
 * fake.mixin=true    rewrite GLFW before it is defined, the way Mixin does before the JVM sees the bytes
 */
public final class Runner {
    private Runner() {
    }

    public static void run(String[] args) throws Exception {
        // a net.minecraft.client class that the app loader defines while a mod loader is active
        EarlyProbe.touch();

        File gameDir = new File(System.getProperty("fake.game.dir"));
        String mode = System.getProperty("fake.parent", "system");
        ClassLoader parent = mode.equals("system") ? ClassLoader.getSystemClassLoader() : null;
        GameLoader loader = new GameLoader(gameDir.toURI().toURL(), parent, mode.equals("blocking"),
                Boolean.getBoolean("fake.mixin"));
        Class<?> main = loader.loadClass("net.minecraft.client.main.Main");
        try {
            main.getMethod("main", String[].class).invoke(null, (Object) args);
        } catch (InvocationTargetException e) {
            if (e.getCause() instanceof Exception) {
                throw (Exception) e.getCause();
            }
            throw e;
        }
    }
}
