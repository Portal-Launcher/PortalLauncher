// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.lang.instrument.ClassFileTransformer;
import java.security.ProtectionDomain;

// relocated to io.github.portal_launcher.agent.shaded.asm by the build, see build.cmd
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.Label;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/**
 * Watches class names for the timeline and adds a call at the entry of the window creation, buffer
 * swap and event polling methods. Only the two LWJGL classes are ever rewritten, and with worldHooks
 * the three classes of the game that make a singleplayer world, listen for players and announce an
 * open world on the local network. Every other class gets a name check, or a short search for one or
 * two texts, and null back. Any failure hands the original bytes back.
 */
public final class Transformer implements ClassFileTransformer {
    static final String BRIDGE = "io/github/portal_launcher/agent/bridge/Bridge";
    static final String GLFW = "org/lwjgl/glfw/GLFW";
    static final String DISPLAY = "org/lwjgl/opengl/Display";

    private static final String HOOK_PREFIX = "portal$";
    private static final String HOOK_CREATE = "portal$windowCreate";
    private static final String HOOK_FRAME = "portal$frame";
    private static final String HOOK_POLL = "portal$poll";
    private static final String HOOK_WORLD = "portal$world";
    private static final String HOOK_BIND = "portal$bind";
    private static final String HOOK_BOUND = "portal$bound";
    /** The name World looks for on an announcer's class to know that it was rewritten. */
    static final String HOOK_ANNOUNCER = "portal$lan";

    static final String SERVER = "net/minecraft/server/MinecraftServer";
    /** The method that listens for players, and the only text both classes of interest hold in every version. */
    static final String LISTEN = "(Ljava/net/InetAddress;I)V";
    private static final byte[] LISTEN_BYTES = LISTEN.getBytes(java.nio.charset.Charset.forName("ISO-8859-1"));
    private static final int[] LISTEN_SKIP = skips(LISTEN_BYTES);
    /**
     * The thread that tells the local network about an open world names itself with this word in every version
     * ("LanServerPinger #1"), obfuscated or not, so the text is in its class.
     */
    static final String ANNOUNCER = "LanServerPinger";
    private static final byte[] ANNOUNCER_BYTES = ANNOUNCER.getBytes(java.nio.charset.Charset.forName("ISO-8859-1"));
    private static final int[] ANNOUNCER_SKIP = skips(ANNOUNCER_BYTES);
    private static final String THREAD = "java/lang/Thread";

    // what a method of GLFW or Display gets, one bit each
    private static final int CREATE = 1;
    private static final int FRAME = 2;
    private static final int POLL = 4;

    // main classes of the game and of the loaders, see NOTES.md
    private static final String MC_MAIN = "net/minecraft/client/main/Main";
    private static final String LAUNCHWRAPPER = "net/minecraft/launchwrapper/Launch";
    private static final String FABRIC_KNOT = "net/fabricmc/loader/impl/launch/knot/KnotClient";
    private static final String QUILT_KNOT = "org/quiltmc/loader/impl/launch/knot/KnotClient";
    private static final String BOOTSTRAP_LAUNCHER = "cpw/mods/bootstraplauncher/BootstrapLauncher";

    // title screen class names, each one checked against public mappings, see NOTES.md
    private static final String TITLE_MOJANG = "net/minecraft/client/gui/screens/TitleScreen";
    private static final String TITLE_INTERMEDIARY = "net/minecraft/class_442";
    private static final String TITLE_MCP_1_14 = "net/minecraft/client/gui/screen/MainMenuScreen";
    private static final String TITLE_MCP_LEGACY = "net/minecraft/client/gui/GuiMainMenu";

    private static final String MC_CLIENT_PREFIX = "net/minecraft/client/";

    private final Timeline timeline;
    private final boolean observe;
    private final boolean frameHooks;
    private final boolean worldHooks;
    private final ClassLoader systemLoader;
    // true once a loader main (Knot, BootstrapLauncher, LaunchWrapper) was seen: the game is modded
    private volatile boolean modded;

    /**
     * @param timeline   receives the class-load events
     * @param observe    report main-class, loader-ready and title-screen from class names
     * @param frameHooks also hook glfwSwapBuffers and Display.update for first-frame
     */
    public Transformer(Timeline timeline, boolean observe, boolean frameHooks) {
        this(timeline, observe, frameHooks, false);
    }

    /** @param worldHooks also tell the bridge about the singleplayer world and the address it listens on */
    public Transformer(Timeline timeline, boolean observe, boolean frameHooks, boolean worldHooks) {
        this.worldHooks = worldHooks;
        this.timeline = timeline;
        this.observe = observe;
        this.frameHooks = frameHooks;
        this.systemLoader = ClassLoader.getSystemClassLoader();
    }

    @Override
    public byte[] transform(ClassLoader loader, String className, Class<?> classBeingRedefined,
                            ProtectionDomain protectionDomain, byte[] classfileBuffer) {
        return apply(loader, className, classfileBuffer);
    }

    /** The whole decision. Null means unchanged, the input array itself means something went wrong. */
    private byte[] apply(ClassLoader loader, String name, byte[] bytes) {
        if (name == null || name.isEmpty()) {
            return null;
        }
        try {
            if (observe) {
                try {
                    observe(loader, name);
                } catch (Throwable t) {
                    // a failed marker must not stop the hooks below
                }
            }
            int target = targetOf(name);
            if (target != 0) {
                return instrument(name, target, bytes);
            }
            if (!worldHooks || !maybeWorld(name)) {
                return null;
            }
            if (mentionsListen(bytes)) {
                return instrumentWorld(bytes);
            }
            return mentions(bytes, ANNOUNCER_BYTES, ANNOUNCER_SKIP) ? instrumentAnnouncer(bytes) : null;
        } catch (Throwable t) {
            Console.warn("could not instrument " + name + ", it is loaded unchanged: " + t);
            return bytes;
        }
    }

    /** The game's own classes: under net/minecraft, or without a package when nothing renamed them. */
    private static boolean maybeWorld(String name) {
        return (name.startsWith("net/minecraft/") || name.indexOf('/') < 0) && name.indexOf('$') < 0;
    }

    private static int[] skips(byte[] word) {
        int[] skip = new int[256];
        java.util.Arrays.fill(skip, word.length);
        for (int i = 0; i < word.length - 1; i++) {
            skip[word[i] & 0xFF] = word.length - 1 - i;
        }
        return skip;
    }

    /** Skips ahead by up to the length of the text, so a class costs far less than reading it. */
    static boolean mentionsListen(byte[] bytes) {
        return mentions(bytes, LISTEN_BYTES, LISTEN_SKIP);
    }

    private static boolean mentions(byte[] bytes, byte[] word, int[] skip) {
        int last = word.length - 1;
        for (int at = last; at < bytes.length; at += skip[bytes[at] & 0xFF]) {
            int i = last;
            while (bytes[at - last + i] == word[i]) {
                if (--i < 0) {
                    return true;
                }
            }
        }
        return false;
    }

    private byte[] instrumentWorld(byte[] bytes) {
        ClassReader reader = new ClassReader(bytes);
        if ((reader.getAccess() & (Opcodes.ACC_INTERFACE | Opcodes.ACC_MODULE)) != 0 || alreadyInstrumented(reader)) {
            return null;
        }
        int kind = SERVER.equals(reader.getSuperName()) ? WorldInstrumenter.SERVER_KIND : WorldInstrumenter.LISTENER_KIND;
        ClassWriter writer = new ClassWriter(reader, 0);
        WorldInstrumenter instrumenter = new WorldInstrumenter(writer, kind);
        reader.accept(instrumenter, 0);
        return instrumenter.changed ? writer.toByteArray() : null;
    }

    /** The LAN announcer: a Thread of the game's own that names itself after it. Its run() asks the agent first. */
    private byte[] instrumentAnnouncer(byte[] bytes) {
        ClassReader reader = new ClassReader(bytes);
        if ((reader.getAccess() & (Opcodes.ACC_INTERFACE | Opcodes.ACC_MODULE)) != 0 || !THREAD.equals(reader.getSuperName())
                || alreadyInstrumented(reader)) {
            return null;
        }
        ClassWriter writer = new ClassWriter(reader, 0);
        WorldInstrumenter instrumenter = new WorldInstrumenter(writer, WorldInstrumenter.ANNOUNCER_KIND);
        reader.accept(instrumenter, 0);
        return instrumenter.changed ? writer.toByteArray() : null;
    }

    private static int targetOf(String name) {
        if (name.charAt(0) != 'o') {
            return 0;
        }
        if (name.equals(GLFW)) {
            return 1;
        }
        if (name.equals(DISPLAY)) {
            return 2;
        }
        return 0;
    }

    private void observe(ClassLoader loader, String name) {
        switch (name.charAt(0)) {
            case 'n':
                observeNet(loader, name);
                break;
            case 'c':
                if (name.equals(BOOTSTRAP_LAUNCHER)) {
                    loaderMain();
                }
                break;
            case 'o':
                if (name.equals(QUILT_KNOT)) {
                    loaderMain();
                }
                break;
            default:
                break;
        }
    }

    private void observeNet(ClassLoader loader, String name) {
        if (name.startsWith(MC_CLIENT_PREFIX)) {
            if (name.equals(MC_MAIN)) {
                timeline.event(Timeline.MAIN_CLASS);
            }
            if (!timeline.fired(Timeline.LOADER_READY) && (loader != systemLoader || !modded)) {
                // the game is being loaded by something other than the app loader (a mod loader),
                // or there is no mod loader at all and the app loader is the one that defines it
                timeline.event(Timeline.LOADER_READY);
            }
            if (!timeline.fired(Timeline.TITLE_SCREEN)
                    && (name.equals(TITLE_MOJANG) || name.equals(TITLE_MCP_1_14) || name.equals(TITLE_MCP_LEGACY))) {
                timeline.event(Timeline.TITLE_SCREEN);
            }
        } else if (name.startsWith("net/minecraft/")) {
            if (name.equals(LAUNCHWRAPPER)) {
                loaderMain();
            } else if (name.equals(TITLE_INTERMEDIARY)) {
                timeline.event(Timeline.TITLE_SCREEN);
            }
        } else if (name.equals(FABRIC_KNOT)) {
            loaderMain();
        }
    }

    private void loaderMain() {
        modded = true;
        timeline.event(Timeline.MAIN_CLASS);
    }

    private byte[] instrument(String name, int target, byte[] bytes) {
        ClassReader reader = new ClassReader(bytes);
        if ((reader.getAccess() & (Opcodes.ACC_INTERFACE | Opcodes.ACC_MODULE)) != 0) {
            return null;
        }
        if (alreadyInstrumented(reader)) {
            return null;
        }
        ClassWriter writer = new ClassWriter(reader, 0);
        Instrumenter instrumenter = new Instrumenter(writer, target);
        reader.accept(instrumenter, 0);
        return instrumenter.changed() ? writer.toByteArray() : null;
    }

    /** Our hook methods are in the class already: another copy of the agent, or a redefinition. */
    private static boolean alreadyInstrumented(ClassReader reader) {
        final boolean[] found = new boolean[1];
        reader.accept(new ClassVisitor(Opcodes.ASM9) {
            @Override
            public MethodVisitor visitMethod(int access, String name, String descriptor, String signature,
                                             String[] exceptions) {
                if (name.startsWith(HOOK_PREFIX)) {
                    found[0] = true;
                }
                return null;
            }
        }, ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
        return found[0];
    }

    private int hookKinds(int target, String methodName, String descriptor) {
        if (target == 1) {
            if (methodName.equals("glfwCreateWindow")) {
                return CREATE;
            }
            if (frameHooks && methodName.equals("glfwSwapBuffers")) {
                return FRAME;
            }
            // Mojang's Vulkan backend (26.2 on) swaps no GL buffers, but every backend reads the window's events
            if (worldHooks && methodName.equals("glfwPollEvents")) {
                return POLL;
            }
        } else {
            if (methodName.equals("create")) {
                return CREATE;
            }
            // Display.update() calls update(true), so only the one that does the work counts a frame. It is
            // also where LWJGL 2 reads the window's events.
            if (methodName.equals("update") && descriptor.equals("(Z)V")) {
                return (frameHooks ? FRAME : 0) | (worldHooks ? POLL : 0);
            }
        }
        return 0;
    }

    /**
     * In the world: a call at the end of the constructor with the world itself. In the class that listens:
     * the address goes through the bridge first. The guarded calls sit in hook methods, as for the others.
     */
    private static final class WorldInstrumenter extends ClassVisitor {
        // the world: a call at the end of its constructor
        static final int SERVER_KIND = 1;
        // what listens: the address through the bridge at the start, and a call when it listens
        static final int LISTENER_KIND = 2;
        // the LAN announcer: a call at the start of run()
        static final int ANNOUNCER_KIND = 3;

        private final int kind;
        private String owner;
        private int majorVersion;
        boolean changed;

        WorldInstrumenter(ClassVisitor next, int kind) {
            super(Opcodes.ASM9, next);
            this.kind = kind;
        }

        @Override
        public void visit(int version, int access, String name, String signature, String superName, String[] interfaces) {
            owner = name;
            majorVersion = version & 0xFFFF;
            super.visit(version, access, name, signature, superName, interfaces);
        }

        @Override
        public MethodVisitor visitMethod(int access, String name, String descriptor, String signature, String[] exceptions) {
            MethodVisitor next = super.visitMethod(access, name, descriptor, signature, exceptions);
            if (next == null || (access & (Opcodes.ACC_ABSTRACT | Opcodes.ACC_NATIVE | Opcodes.ACC_STATIC)) != 0) {
                return next;
            }
            final boolean constructor = kind == SERVER_KIND && name.equals("<init>");
            final boolean listen = kind == LISTENER_KIND && descriptor.equals(LISTEN);
            final boolean announce = kind == ANNOUNCER_KIND && name.equals("run") && descriptor.equals("()V");
            if (!constructor && !listen && !announce) {
                return next;
            }
            changed = true;
            return new MethodVisitor(Opcodes.ASM9, next) {
                @Override
                public void visitCode() {
                    super.visitCode();
                    if (listen) {
                        super.visitVarInsn(Opcodes.ALOAD, 1);
                        super.visitVarInsn(Opcodes.ILOAD, 2);
                        super.visitMethodInsn(Opcodes.INVOKESTATIC, owner, HOOK_BIND, "(Ljava/net/InetAddress;I)Ljava/net/InetAddress;", false);
                        super.visitVarInsn(Opcodes.ASTORE, 1);
                    } else if (announce) {
                        // changes neither locals nor stack, and comes before whatever frame the first instruction has
                        super.visitVarInsn(Opcodes.ALOAD, 0);
                        super.visitMethodInsn(Opcodes.INVOKESTATIC, owner, HOOK_ANNOUNCER, "(Ljava/lang/Object;)V", false);
                    }
                }

                @Override
                public void visitInsn(int opcode) {
                    if ((constructor || listen) && opcode == Opcodes.RETURN) {
                        super.visitVarInsn(Opcodes.ALOAD, 0);
                        super.visitMethodInsn(Opcodes.INVOKESTATIC, owner, constructor ? HOOK_WORLD : HOOK_BOUND, "(Ljava/lang/Object;)V", false);
                    }
                    super.visitInsn(opcode);
                }

                @Override
                public void visitMaxs(int maxStack, int maxLocals) {
                    // a RETURN may leave values on the stack, so ours comes on top of the most there can be
                    super.visitMaxs(constructor ? maxStack + 1 : listen ? Math.max(maxStack + 1, 2) : Math.max(maxStack, 1), maxLocals);
                }
            };
        }

        @Override
        public void visitEnd() {
            if (changed) {
                if (kind == SERVER_KIND) {
                    addObjectHook(HOOK_WORLD, "world");
                } else if (kind == LISTENER_KIND) {
                    addBindHook();
                    addObjectHook(HOOK_BOUND, "bound");
                } else {
                    addObjectHook(HOOK_ANNOUNCER, "announcer");
                }
            }
            super.visitEnd();
        }

        /** private static void hook(Object o) { try { Bridge.method(o); } catch (Throwable t) { } } */
        private void addObjectHook(String hookName, String bridgeMethod) {
            MethodVisitor mv = super.visitMethod(Opcodes.ACC_PRIVATE | Opcodes.ACC_STATIC | Opcodes.ACC_SYNTHETIC, hookName,
                    "(Ljava/lang/Object;)V", null, null);
            Label start = new Label();
            Label end = new Label();
            Label handler = new Label();
            mv.visitCode();
            mv.visitTryCatchBlock(start, end, handler, "java/lang/Throwable");
            mv.visitLabel(start);
            mv.visitVarInsn(Opcodes.ALOAD, 0);
            mv.visitMethodInsn(Opcodes.INVOKESTATIC, BRIDGE, bridgeMethod, "(Ljava/lang/Object;)V", false);
            mv.visitLabel(end);
            mv.visitInsn(Opcodes.RETURN);
            mv.visitLabel(handler);
            if (majorVersion >= 50) {
                mv.visitFrame(Opcodes.F_NEW, 1, new Object[] {"java/lang/Object"}, 1, new Object[] {"java/lang/Throwable"});
            }
            mv.visitInsn(Opcodes.POP);
            mv.visitInsn(Opcodes.RETURN);
            mv.visitMaxs(1, 1);
            mv.visitEnd();
        }

        /** private static InetAddress portal$bind(InetAddress a, int p) { try { return Bridge.bind(a, p); } catch (Throwable t) { return a; } } */
        private void addBindHook() {
            MethodVisitor mv = super.visitMethod(Opcodes.ACC_PRIVATE | Opcodes.ACC_STATIC | Opcodes.ACC_SYNTHETIC, HOOK_BIND,
                    "(Ljava/net/InetAddress;I)Ljava/net/InetAddress;", null, null);
            Label start = new Label();
            Label end = new Label();
            Label handler = new Label();
            mv.visitCode();
            mv.visitTryCatchBlock(start, end, handler, "java/lang/Throwable");
            mv.visitLabel(start);
            mv.visitVarInsn(Opcodes.ALOAD, 0);
            mv.visitVarInsn(Opcodes.ILOAD, 1);
            mv.visitMethodInsn(Opcodes.INVOKESTATIC, BRIDGE, "bind", "(Ljava/net/InetAddress;I)Ljava/net/InetAddress;", false);
            mv.visitLabel(end);
            mv.visitInsn(Opcodes.ARETURN);
            mv.visitLabel(handler);
            if (majorVersion >= 50) {
                mv.visitFrame(Opcodes.F_NEW, 2, new Object[] {"java/net/InetAddress", Opcodes.INTEGER}, 1, new Object[] {"java/lang/Throwable"});
            }
            mv.visitInsn(Opcodes.POP);
            mv.visitVarInsn(Opcodes.ALOAD, 0);
            mv.visitInsn(Opcodes.ARETURN);
            mv.visitMaxs(2, 2);
            mv.visitEnd();
        }
    }

    /**
     * Adds "invokestatic Owner.portal$hook()V" as the first instruction of the matching methods and
     * the private synthetic hook methods themselves. The hook method is where the guarded call into
     * the bridge lives, so the try/catch and its frame are written by us in one small place and the
     * instrumented methods only gain a call that changes neither locals nor stack.
     *
     * The guard also covers a class in an explicit named module, which can only call the bridge (in the
     * bootstrap unnamed module) with a read edge. The JDK adds that edge itself when an agent changes a
     * class of a named module (checked with a modular fake on 17, 21 and 25, see NOTES.md). Where that
     * did not happen the call would fail with IllegalAccessError, which the guard swallows.
     */
    private final class Instrumenter extends ClassVisitor {
        private final int target;
        private String owner;
        private int majorVersion;
        private boolean needCreate;
        private boolean needFrame;
        private boolean needPoll;

        Instrumenter(ClassVisitor next, int target) {
            super(Opcodes.ASM9, next);
            this.target = target;
        }

        boolean changed() {
            return needCreate || needFrame || needPoll;
        }

        @Override
        public void visit(int version, int access, String name, String signature, String superName,
                          String[] interfaces) {
            this.owner = name;
            this.majorVersion = version & 0xFFFF;
            super.visit(version, access, name, signature, superName, interfaces);
        }

        @Override
        public MethodVisitor visitMethod(int access, String name, String descriptor, String signature,
                                         String[] exceptions) {
            MethodVisitor next = super.visitMethod(access, name, descriptor, signature, exceptions);
            if (next == null || (access & (Opcodes.ACC_ABSTRACT | Opcodes.ACC_NATIVE)) != 0) {
                return next;
            }
            final int kinds = hookKinds(target, name, descriptor);
            if (kinds == 0) {
                return next;
            }
            needCreate |= (kinds & CREATE) != 0;
            needFrame |= (kinds & FRAME) != 0;
            needPoll |= (kinds & POLL) != 0;
            return new MethodVisitor(Opcodes.ASM9, next) {
                @Override
                public void visitCode() {
                    super.visitCode();
                    if ((kinds & CREATE) != 0) {
                        super.visitMethodInsn(Opcodes.INVOKESTATIC, owner, HOOK_CREATE, "()V", false);
                    }
                    if ((kinds & FRAME) != 0) {
                        super.visitMethodInsn(Opcodes.INVOKESTATIC, owner, HOOK_FRAME, "()V", false);
                    }
                    if ((kinds & POLL) != 0) {
                        super.visitMethodInsn(Opcodes.INVOKESTATIC, owner, HOOK_POLL, "()V", false);
                    }
                }
            };
        }

        @Override
        public void visitEnd() {
            if (needCreate) {
                addHook(HOOK_CREATE, "windowCreate");
            }
            if (needFrame) {
                addHook(HOOK_FRAME, "frame");
            }
            if (needPoll) {
                addHook(HOOK_POLL, "poll");
            }
            super.visitEnd();
        }

        private void addHook(String hookName, String bridgeMethod) {
            MethodVisitor mv = super.visitMethod(Opcodes.ACC_PRIVATE | Opcodes.ACC_STATIC | Opcodes.ACC_SYNTHETIC,
                    hookName, "()V", null, null);
            Label start = new Label();
            Label end = new Label();
            Label handler = new Label();
            mv.visitCode();
            mv.visitTryCatchBlock(start, end, handler, "java/lang/Throwable");
            mv.visitLabel(start);
            mv.visitMethodInsn(Opcodes.INVOKESTATIC, BRIDGE, bridgeMethod, "()V", false);
            mv.visitLabel(end);
            mv.visitInsn(Opcodes.RETURN);
            mv.visitLabel(handler);
            if (majorVersion >= 50) {
                // older class files have no stack map frames at all
                mv.visitFrame(Opcodes.F_NEW, 0, new Object[0], 1, new Object[] {"java/lang/Throwable"});
            }
            mv.visitInsn(Opcodes.POP);
            mv.visitInsn(Opcodes.RETURN);
            mv.visitMaxs(1, 0);
            mv.visitEnd();
        }
    }
}
