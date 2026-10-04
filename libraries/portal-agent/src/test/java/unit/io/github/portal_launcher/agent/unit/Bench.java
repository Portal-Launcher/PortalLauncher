// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.unit;

import java.util.Arrays;

import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/**
 * Class loading throughput: defines a few thousand small generated classes, over and over, each
 * round in a fresh class loader, and prints the classes per second of every round. Run with and
 * without the agent attached, the difference is what every loaded class costs.
 *
 * Usage: Bench COUNT ROUNDS
 */
public final class Bench {
    private Bench() {
    }

    public static void main(String[] args) {
        int count = Integer.parseInt(args[0]);
        int rounds = Integer.parseInt(args[1]);
        String[] names = new String[count];
        byte[][] bytes = new byte[count][];
        for (int i = 0; i < count; i++) {
            names[i] = name(i);
            bytes[i] = generate(names[i].replace('.', '/'), i);
        }

        double[] perSecond = new double[rounds];
        for (int round = 0; round < rounds; round++) {
            Loader loader = new Loader();
            long start = System.nanoTime();
            for (int i = 0; i < count; i++) {
                loader.define(names[i], bytes[i]);
            }
            long elapsed = System.nanoTime() - start;
            perSecond[round] = count * 1e9 / elapsed;
        }
        // The first rounds pay for JIT warm-up and are not counted. The best of the rest is reported:
        // interference from other processes only ever makes a round slower, never faster.
        double[] steady = Arrays.copyOfRange(perSecond, Math.min(3, rounds - 1), rounds);
        Arrays.sort(steady);
        System.out.println("CPS " + (long) steady[steady.length - 1]);
    }

    // four name families, the way a modded game looks: intermediary names, mod classes, library
    // classes and classes next to the ones the agent looks at
    private static String name(int i) {
        switch (i % 4) {
            case 0:
                return "net.minecraft.class_" + i;
            case 1:
                return "com.example.mod.p" + (i % 50) + ".Thing" + i;
            case 2:
                return "org.lwjgl.other.Thing" + i;
            default:
                return "bench.p" + (i % 50) + ".C" + i;
        }
    }

    private static byte[] generate(String internalName, int seed) {
        ClassWriter cw = new ClassWriter(ClassWriter.COMPUTE_MAXS);
        cw.visit(Opcodes.V1_8, Opcodes.ACC_PUBLIC, internalName, null, "java/lang/Object", null);
        cw.visitField(Opcodes.ACC_PRIVATE, "value", "I", null, null).visitEnd();
        MethodVisitor init = cw.visitMethod(Opcodes.ACC_PUBLIC, "<init>", "()V", null, null);
        init.visitCode();
        init.visitVarInsn(Opcodes.ALOAD, 0);
        init.visitMethodInsn(Opcodes.INVOKESPECIAL, "java/lang/Object", "<init>", "()V", false);
        init.visitInsn(Opcodes.RETURN);
        init.visitMaxs(0, 0);
        init.visitEnd();
        for (int m = 0; m < 4; m++) {
            MethodVisitor mv = cw.visitMethod(Opcodes.ACC_PUBLIC, "m" + m, "(I)I", null, null);
            mv.visitCode();
            mv.visitVarInsn(Opcodes.ILOAD, 1);
            mv.visitLdcInsn(seed + m);
            mv.visitInsn(Opcodes.IADD);
            mv.visitInsn(Opcodes.IRETURN);
            mv.visitMaxs(0, 0);
            mv.visitEnd();
        }
        cw.visitEnd();
        return cw.toByteArray();
    }

    private static final class Loader extends ClassLoader {
        Loader() {
            super(Bench.class.getClassLoader());
        }

        void define(String name, byte[] bytes) {
            defineClass(name, bytes, 0, bytes.length);
        }
    }
}
