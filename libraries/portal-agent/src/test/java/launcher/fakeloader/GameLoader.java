// SPDX-License-Identifier: GPL-3.0-only
package fakeloader;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.net.URLClassLoader;

import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/**
 * A mod loader's class loader. Game classes (net.minecraft, org.lwjgl) are defined here and never
 * by the parent. With a null parent it cannot see the app class path, and so cannot see the agent.
 */
final class GameLoader extends URLClassLoader {
    private final boolean blockBridge;
    private final boolean mixin;

    GameLoader(URL gameDir, ClassLoader parent, boolean blockBridge, boolean mixin) {
        super(new URL[] {gameDir}, parent);
        this.blockBridge = blockBridge;
        this.mixin = mixin;
    }

    @Override
    protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
        synchronized (getClassLoadingLock(name)) {
            Class<?> loaded = findLoadedClass(name);
            if (loaded == null) {
                if (blockBridge && name.startsWith("io.github.portal_launcher.agent.bridge.")) {
                    // a loader that does not delegate this name anywhere
                    throw new ClassNotFoundException(name);
                }
                if (name.startsWith("net.minecraft.") || name.startsWith("org.lwjgl.")) {
                    loaded = findClass(name);
                } else {
                    return super.loadClass(name, resolve);
                }
            }
            if (resolve) {
                resolveClass(loaded);
            }
            return loaded;
        }
    }

    @Override
    protected Class<?> findClass(String name) throws ClassNotFoundException {
        URL url = findResource(name.replace('.', '/') + ".class");
        if (url == null) {
            throw new ClassNotFoundException(name);
        }
        byte[] bytes;
        try (InputStream in = url.openStream(); ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] buffer = new byte[8192];
            int n;
            while ((n = in.read(buffer)) > 0) {
                out.write(buffer, 0, n);
            }
            bytes = out.toByteArray();
        } catch (IOException e) {
            throw new ClassNotFoundException(name, e);
        }
        if (mixin && name.equals("org.lwjgl.glfw.GLFW")) {
            bytes = applyMixin(bytes);
        }
        return defineClass(name, bytes, 0, bytes.length);
    }

    /** Stand-in for Mixin: changes the bytes of glfwCreateWindow before defineClass, the agent sees the result. */
    private static byte[] applyMixin(byte[] bytes) {
        ClassReader reader = new ClassReader(bytes);
        ClassWriter writer = new ClassWriter(reader, ClassWriter.COMPUTE_MAXS);
        reader.accept(new ClassVisitor(Opcodes.ASM9, writer) {
            @Override
            public MethodVisitor visitMethod(int access, String name, String descriptor, String signature,
                                             String[] exceptions) {
                MethodVisitor next = super.visitMethod(access, name, descriptor, signature, exceptions);
                if (!name.equals("glfwCreateWindow") || !descriptor.contains("ByteBuffer")) {
                    return next;
                }
                return new MethodVisitor(Opcodes.ASM9, next) {
                    @Override
                    public void visitCode() {
                        super.visitCode();
                        visitLdcInsn("fake.mixin.applied");
                        visitLdcInsn("yes");
                        visitMethodInsn(Opcodes.INVOKESTATIC, "java/lang/System", "setProperty",
                                "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;", false);
                        visitInsn(Opcodes.POP);
                    }
                };
            }
        }, 0);
        return writer.toByteArray();
    }
}
