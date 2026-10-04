// SPDX-License-Identifier: GPL-3.0-only
package modularfake;

import java.lang.module.Configuration;
import java.lang.module.ModuleFinder;
import java.lang.reflect.Method;
import java.nio.file.Paths;
import java.util.List;
import java.util.Set;

/**
 * Loads the fake GLFW as an explicit named module in its own layer, behind its own class loader
 * with the bootstrap loader as parent. This is the shape of a modular LWJGL under a mod loader:
 * the class is in a module that does not read the agent bridge unless the agent adds the edge.
 */
public final class ModularRunner {
    private ModularRunner() {
    }

    public static void main(String[] args) throws Exception {
        ModuleFinder finder = ModuleFinder.of(Paths.get(System.getProperty("fake.module.dir")));
        Configuration configuration = ModuleLayer.boot().configuration()
                .resolve(finder, ModuleFinder.of(), Set.of("org.lwjgl.glfw"));
        ModuleLayer.Controller controller =
                ModuleLayer.defineModulesWithOneLoader(configuration, List.of(ModuleLayer.boot()), null);
        ModuleLayer layer = controller.layer();

        if (Boolean.getBoolean("fake.module.reads")) {
            // A loader that wires readability by hand gives the module a read list of its own, and the
            // JVM then only lets it call classes of the modules on that list.
            controller.addReads(layer.findModule("org.lwjgl.glfw").get(), ModuleLayer.boot().findModule("java.logging").get());
        }

        Class<?> glfw = layer.findLoader("org.lwjgl.glfw").loadClass("org.lwjgl.glfw.GLFW");
        System.out.println("GAME module-named=" + glfw.getModule().isNamed() + " name=" + glfw.getModule().getName());

        glfw.getMethod("glfwInit").invoke(null);
        Method create = glfw.getMethod("glfwCreateWindow", int.class, int.class, CharSequence.class, long.class, long.class);
        create.invoke(null, 854, 480, "Minecraft", 0L, 0L);
        Method swap = glfw.getMethod("glfwSwapBuffers", long.class);
        for (int i = 0; i < 3; i++) {
            swap.invoke(null, 42L);
        }
        System.out.println("GAME done");
    }
}
