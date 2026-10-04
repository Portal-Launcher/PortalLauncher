// SPDX-License-Identifier: GPL-3.0-only
package otheragent;

import java.lang.instrument.ClassFileTransformer;
import java.lang.instrument.Instrumentation;
import java.security.ProtectionDomain;
import java.util.concurrent.atomic.AtomicInteger;

/**
 * Another agent, as a user might add a profiler or a debugger. It records every class it is handed
 * and the size of the GLFW class as it arrived, so a test can see whether the Portal agent ran
 * before or after it and that both worked. With the argument "fixmajor" it also repairs a GLFW
 * class file whose version was deliberately set to 99, which lets a test make the Portal transformer
 * fail on a class that the JVM still accepts afterwards.
 */
public final class OtherAgent {
    private static final AtomicInteger classes = new AtomicInteger();
    private static volatile int glfwBytes = -1;

    private OtherAgent() {
    }

    public static void premain(String argument, Instrumentation instrumentation) {
        final boolean fixMajor = "fixmajor".equals(argument);
        instrumentation.addTransformer(new ClassFileTransformer() {
            @Override
            public byte[] transform(ClassLoader loader, String className, Class<?> redefined,
                                    ProtectionDomain domain, byte[] bytes) {
                classes.incrementAndGet();
                if ("org/lwjgl/glfw/GLFW".equals(className)) {
                    glfwBytes = bytes.length;
                    if (fixMajor && bytes[6] == 0 && bytes[7] == 99) {
                        byte[] fixed = bytes.clone();
                        fixed[7] = 52;
                        return fixed;
                    }
                }
                return null;
            }
        });
        Runtime.getRuntime().addShutdownHook(new Thread() {
            @Override
            public void run() {
                System.out.println("OTHER classes-seen=" + (classes.get() > 0) + " glfw-bytes=" + glfwBytes);
            }
        });
    }
}
