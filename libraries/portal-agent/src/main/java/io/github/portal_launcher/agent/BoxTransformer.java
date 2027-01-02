// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.lang.instrument.ClassFileTransformer;
import java.lang.instrument.Instrumentation;
import java.security.ProtectionDomain;
import java.util.ArrayList;
import java.util.List;

import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Label;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/**
 * The few places of the JDK (and one of LWJGL) where a game in the sandbox needs a word with Box. Only installed in there: in every
 * other game the JDK stays as it is.
 */
final class BoxTransformer extends ClassVisitor implements Opcodes {
    private static final String BRIDGE = Transformer.BRIDGE;
    private static final String WINDOWS_PATH = "sun/nio/fs/WindowsPath";

    private final String type;
    private boolean changed;

    private BoxTransformer(ClassVisitor next, String type) {
        super(ASM9, next);
        this.type = type;
    }

    private static boolean wants(String name) {
        switch (name) {
            case "java/nio/file/AccessDeniedException":
            case "java/io/FileNotFoundException":
            case "java/io/WinNTFileSystem":
            case "java/lang/ProcessBuilder":
            case "java/net/Socket":
            case "sun/nio/ch/SocketChannelImpl":
            case "java/awt/Desktop":
            case "org/lwjgl/sdl/SDLMisc":
            case WINDOWS_PATH:
                return true;
            default:
                return false;
        }
    }

    static void install(Instrumentation instrumentation) {
        instrumentation.addTransformer(new ClassFileTransformer() {
            @Override
            public byte[] transform(ClassLoader loader, String name, Class<?> was, ProtectionDomain domain, byte[] bytes) {
                if (name == null || !wants(name)) {
                    return null;
                }
                try {
                    return change(name, bytes);
                } catch (Throwable t) {
                    Console.warn("the sandbox could not prepare " + name + ": " + t);
                    return null;
                }
            }
        }, true);
        List<Class<?>> there = new ArrayList<Class<?>>();
        for (Class<?> one : instrumentation.getAllLoadedClasses()) {
            if (!one.isArray() && wants(one.getName().replace('.', '/')) && instrumentation.isModifiableClass(one)) {
                there.add(one);
            }
        }
        for (Class<?> one : there) {
            try {
                instrumentation.retransformClasses(one);
            } catch (Throwable t) {
                Console.warn("the sandbox could not prepare " + one.getName() + ": " + t);
            }
        }
    }

    static byte[] change(String name, byte[] bytes) {
        ClassReader reader = new ClassReader(bytes);
        ClassWriter writer = new ClassWriter(reader, ClassWriter.COMPUTE_MAXS);
        BoxTransformer change = new BoxTransformer(writer, name);
        reader.accept(change, 0);
        return change.changed ? writer.toByteArray() : null;
    }

    @Override
    public MethodVisitor visitMethod(int access, String name, String descriptor, String signature, String[] exceptions) {
        MethodVisitor next = super.visitMethod(access, name, descriptor, signature, exceptions);
        if ((access & (ACC_ABSTRACT | ACC_NATIVE)) != 0) {
            return next;
        }
        if (type.endsWith("Exception")) {
            // both say first which file it was about
            return name.equals("<init>") && (type.startsWith("java/nio") || descriptor.equals("(Ljava/lang/String;Ljava/lang/String;)V")) ? denied(next) : next;
        }
        switch (type + '.' + name + descriptor) {
            case "java/lang/ProcessBuilder.start()Ljava/lang/Process;":
                return start(next);
            case "java/io/WinNTFileSystem.getNameMax(Ljava/lang/String;)I":
                return longestName(next);
            case "java/net/Socket.connect(Ljava/net/SocketAddress;I)V":
            case "sun/nio/ch/SocketChannelImpl.connect(Ljava/net/SocketAddress;)Z":
                return connect(next);
            case WINDOWS_PATH + ".toRealPath([Ljava/nio/file/LinkOption;)Lsun/nio/fs/WindowsPath;":
                return realPath(next);
            case "java/awt/Desktop.browse(Ljava/net/URI;)V":
            case "java/awt/Desktop.open(Ljava/io/File;)V":
                return open(next, 1, false);
            case "org/lwjgl/sdl/SDLMisc.SDL_OpenURL(Ljava/lang/CharSequence;)Z":
                return open(next, 0, true);
            default:
                return next;
        }
    }

    private MethodVisitor denied(MethodVisitor next) {
        changed = true;
        return new MethodVisitor(ASM9, next) {
            @Override
            public void visitInsn(int opcode) {
                if (opcode == RETURN) {
                    super.visitVarInsn(ALOAD, 1);
                    super.visitMethodInsn(INVOKESTATIC, BRIDGE, "denied", "(Ljava/lang/String;)V", false);
                }
                super.visitInsn(opcode);
            }
        };
    }

    /** Runs before the method's own code. */
    private abstract class First extends MethodVisitor {
        First(MethodVisitor next) {
            super(ASM9, next);
            changed = true;
        }

        @Override
        public void visitCode() {
            super.visitCode();
            first();
        }

        abstract void first();

        void bridge(String method, String descriptor) {
            super.visitMethodInsn(INVOKESTATIC, BRIDGE, method, descriptor, false);
        }

        /** Returns what is on the stack, or goes on when that is null. */
        void unlessNull(Runnable giveBack, String kind) {
            Label on = new Label();
            super.visitInsn(DUP);
            super.visitJumpInsn(IFNULL, on);
            giveBack.run();
            super.visitInsn(ARETURN);
            super.visitLabel(on);
            super.visitFrame(F_SAME1, 0, null, 1, new Object[] {kind});
            super.visitInsn(POP);
        }
    }

    private MethodVisitor start(MethodVisitor next) {
        return new First(next) {
            @Override
            void first() {
                visitVarInsn(ALOAD, 0);
                bridge("start", "(Ljava/lang/ProcessBuilder;)Ljava/lang/Process;");
                unlessNull(new Runnable() {
                    @Override
                    public void run() {
                    }
                }, "java/lang/Process");
            }
        };
    }

    private MethodVisitor connect(MethodVisitor next) {
        return new First(next) {
            @Override
            void first() {
                visitVarInsn(ALOAD, 1);
                bridge("connect", "(Ljava/net/SocketAddress;)Ljava/net/SocketAddress;");
                visitVarInsn(ASTORE, 1);
            }
        };
    }

    /** Java asks the drive how long a name may be, for every File.createTempFile, and the drive does not answer in here. */
    private MethodVisitor longestName(MethodVisitor code) {
        changed = true;
        code.visitCode();
        code.visitIntInsn(SIPUSH, 255);
        code.visitInsn(IRETURN);
        code.visitMaxs(1, 2);
        code.visitEnd();
        return null;
    }

    private MethodVisitor realPath(MethodVisitor next) {
        return new First(next) {
            @Override
            void first() {
                visitVarInsn(ALOAD, 0);
                visitMethodInsn(INVOKEVIRTUAL, WINDOWS_PATH, "toString", "()Ljava/lang/String;", false);
                bridge("realPath", "(Ljava/lang/String;)Ljava/lang/String;");
                unlessNull(new Runnable() {
                    @Override
                    public void run() {
                        visitVarInsn(ALOAD, 0);
                        visitMethodInsn(INVOKEVIRTUAL, WINDOWS_PATH, "getFileSystem", "()Ljava/nio/file/FileSystem;", false);
                        visitInsn(SWAP);
                        visitInsn(ICONST_0);
                        visitTypeInsn(ANEWARRAY, "java/lang/String");
                        visitMethodInsn(INVOKEVIRTUAL, "java/nio/file/FileSystem", "getPath",
                                "(Ljava/lang/String;[Ljava/lang/String;)Ljava/nio/file/Path;", false);
                        visitTypeInsn(CHECKCAST, WINDOWS_PATH);
                    }
                }, "java/lang/String");
            }
        };
    }

    private MethodVisitor open(MethodVisitor next, final int argument, final boolean says) {
        return new First(next) {
            @Override
            void first() {
                Label on = new Label();
                visitVarInsn(ALOAD, argument);
                bridge("open", "(Ljava/lang/Object;)Z");
                visitJumpInsn(IFEQ, on);
                if (says) {
                    visitInsn(ICONST_1);
                    visitInsn(IRETURN);
                } else {
                    visitInsn(RETURN);
                }
                visitLabel(on);
                visitFrame(F_SAME, 0, null, 0, null);
                visitInsn(NOP);
            }
        };
    }
}
