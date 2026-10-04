// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.build;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Enumeration;
import java.util.Map;
import java.util.TreeMap;
import java.util.jar.JarEntry;
import java.util.jar.JarFile;
import java.util.stream.Stream;

import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.commons.ClassRemapper;
import org.objectweb.asm.commons.Remapper;

/**
 * Build step, not part of the agent jar. Copies ASM into a relocated package and rewrites the
 * agent's own classes to use it, so the agent never collides with the ASM that a mod loader ships.
 * The bridge classes are set aside untouched, they go into their own jar.
 *
 * Usage: Shade ASM_JAR CLASSES OUT_DIR BRIDGE_OUT_DIR
 * CLASSES is the agent's compiled classes, either a folder or a jar (CMake builds a jar).
 */
public final class Shade {
    private static final String FROM = "org/objectweb/asm/";
    private static final String TO = "io/github/portal_launcher/agent/shaded/asm/";
    private static final String BRIDGE = "io/github/portal_launcher/agent/bridge/";

    private Shade() {
    }

    public static void main(String[] args) throws Exception {
        if (args.length != 4) {
            System.err.println("usage: Shade ASM_JAR CLASSES OUT_DIR BRIDGE_OUT_DIR");
            System.exit(2);
        }
        File asmJar = new File(args[0]);
        File classesSource = new File(args[1]);
        Path out = new File(args[2]).toPath();
        Path bridgeOut = new File(args[3]).toPath();

        Remapper remapper = new Remapper(Opcodes.ASM9) {
            @Override
            public String map(String internalName) {
                return internalName.startsWith(FROM) ? TO + internalName.substring(FROM.length()) : internalName;
            }
        };

        int asmClasses = 0;
        try (JarFile jar = new JarFile(asmJar)) {
            Enumeration<JarEntry> entries = jar.entries();
            while (entries.hasMoreElements()) {
                JarEntry entry = entries.nextElement();
                String name = entry.getName();
                // module-info and the manifest are not wanted in the relocated copy
                if (!name.startsWith(FROM) || !name.endsWith(".class")) {
                    continue;
                }
                try (InputStream in = jar.getInputStream(entry)) {
                    write(out, remapper.map(name.substring(0, name.length() - 6)) + ".class", remap(in.readAllBytes(), remapper));
                }
                asmClasses++;
            }
        }

        int agentClasses = 0;
        int bridgeClasses = 0;
        Map<String, byte[]> compiled = classesOf(classesSource);
        for (Map.Entry<String, byte[]> entry : compiled.entrySet()) {
            String name = entry.getKey();
            if (name.startsWith(BRIDGE)) {
                write(bridgeOut, name, entry.getValue());
                bridgeClasses++;
            } else {
                write(out, name, remap(entry.getValue(), remapper));
                agentClasses++;
            }
        }

        // nothing may still name the original package, or the relocation did not work
        int leftovers = 0;
        try (Stream<Path> walk = Files.walk(out)) {
            for (Path file : (Iterable<Path>) walk.filter(p -> p.toString().endsWith(".class"))::iterator) {
                if (contains(Files.readAllBytes(file), "org/objectweb/asm")) {
                    System.err.println("still references org/objectweb/asm: " + file);
                    leftovers++;
                }
            }
        }
        if (leftovers > 0 || bridgeClasses == 0) {
            System.err.println("shading failed: leftovers=" + leftovers + " bridgeClasses=" + bridgeClasses);
            System.exit(1);
        }
        System.out.println("shaded " + asmClasses + " ASM classes, " + agentClasses + " agent classes, "
                + bridgeClasses + " bridge class(es)");
    }

    /** Class file name (with slashes) to bytes, from a folder or from a jar. */
    private static Map<String, byte[]> classesOf(File source) throws IOException {
        Map<String, byte[]> classes = new TreeMap<>();
        if (source.isDirectory()) {
            Path root = source.toPath();
            try (Stream<Path> walk = Files.walk(root)) {
                for (Path file : (Iterable<Path>) walk.filter(p -> p.toString().endsWith(".class"))::iterator) {
                    classes.put(root.relativize(file).toString().replace(File.separatorChar, '/'), Files.readAllBytes(file));
                }
            }
        } else {
            try (JarFile jar = new JarFile(source)) {
                Enumeration<JarEntry> entries = jar.entries();
                while (entries.hasMoreElements()) {
                    JarEntry entry = entries.nextElement();
                    if (entry.getName().endsWith(".class")) {
                        try (InputStream in = jar.getInputStream(entry)) {
                            classes.put(entry.getName(), in.readAllBytes());
                        }
                    }
                }
            }
        }
        return classes;
    }

    private static byte[] remap(byte[] bytes, Remapper remapper) {
        ClassReader reader = new ClassReader(bytes);
        ClassWriter writer = new ClassWriter(0);
        // ASM tests class names against the literal "org/objectweb/asm/" in a few places (its
        // experimental-API check), a plain string that the remapper does not touch, so rewrite those too
        ClassVisitor stringFixer = new ClassVisitor(Opcodes.ASM9, new ClassRemapper(writer, remapper)) {
            @Override
            public MethodVisitor visitMethod(int access, String name, String descriptor, String signature,
                                             String[] exceptions) {
                MethodVisitor next = super.visitMethod(access, name, descriptor, signature, exceptions);
                if (next == null) {
                    return null;
                }
                return new MethodVisitor(Opcodes.ASM9, next) {
                    @Override
                    public void visitLdcInsn(Object value) {
                        if (value instanceof String && ((String) value).startsWith(FROM)) {
                            value = TO + ((String) value).substring(FROM.length());
                        }
                        super.visitLdcInsn(value);
                    }
                };
            }
        };
        reader.accept(stringFixer, 0);
        return writer.toByteArray();
    }

    private static void write(Path root, String relative, byte[] bytes) throws IOException {
        Path target = root.resolve(relative);
        Files.createDirectories(target.getParent());
        Files.write(target, bytes);
    }

    private static boolean contains(byte[] haystack, String needle) {
        byte[] n = needle.getBytes(java.nio.charset.StandardCharsets.ISO_8859_1);
        outer:
        for (int i = 0; i + n.length <= haystack.length; i++) {
            for (int j = 0; j < n.length; j++) {
                if (haystack[i + j] != n[j]) {
                    continue outer;
                }
            }
            return true;
        }
        return false;
    }
}
