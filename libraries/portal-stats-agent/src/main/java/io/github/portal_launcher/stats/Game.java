// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.stats;

import java.lang.instrument.Instrumentation;
import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import java.lang.reflect.Constructor;
import java.lang.reflect.Method;
import java.util.Collections;
import java.util.HashMap;
import java.util.Map;
import java.util.Set;

/**
 * The game's classes and members, found by the names in {@link Names} and reached through method handles.
 *
 * The one rule: the agent never loads a class of the game. A name is only looked up once {@code findLoadedClass}
 * says the game has loaded every class it involves (the owner and each class in its descriptor); until then the
 * member is simply "not yet". So the agent never runs a static initializer, never makes Mixin or a mod loader
 * transform a class early or on another thread, and never pulls in a class the game would not have loaded. The only
 * exception is {@link #allowLoading}: the request packet and its action, which the game loads the same way the first
 * time a player opens the Statistics screen.
 *
 * Lookups are exact: name, owner and the whole descriptor. A member that is in the table, whose classes are all
 * loaded, and that still cannot be found is a game that is not what the table says, and that is a failure: the agent
 * switches itself off.
 */
final class Game {
    /** The pairs of class naming and member naming a game can run with, in the order they are tried. */
    static final int[][] NAMINGS = {
        { Names.OBF, Names.OBF }, // vanilla before 26.1, and launchers that leave the names alone
        { Names.INTERMEDIARY, Names.INTERMEDIARY }, // Fabric, Quilt
        { Names.MOJANG, Names.MOJANG }, // 26.1 on, NeoForge, Forge from 1.20.6
        { Names.MOJANG, Names.SRG }, // Forge 1.17 to 1.20.x
        { Names.SRG, Names.SRG }, // Forge 1.7.10 to 1.16.5
    };

    static final String MINECRAFT = "net/minecraft/client/Minecraft";

    /** Something in the game is not as the table says. The agent switches off. */
    static final class Mismatch extends Exception {
        private static final long serialVersionUID = 1L;

        Mismatch(String what) {
            super(what);
        }
    }

    final Names names;
    final ClassLoader loader;
    final int classNaming, memberNaming;
    final Class<?> minecraft;

    private final Instrumentation inst;
    private final Map<String, MethodHandle> handles = new java.util.concurrent.ConcurrentHashMap<>(); // read on the game's thread too
    private final Map<String, Class<?>> loading = new HashMap<>();

    private static Method findLoaded;

    private Game(Names names, ClassLoader loader, int classNaming, int memberNaming, Class<?> minecraft, Instrumentation inst) {
        this.names = names;
        this.loader = loader;
        this.classNaming = classNaming;
        this.memberNaming = memberNaming;
        this.minecraft = minecraft;
        this.inst = inst;
    }

    /**
     * The game as it runs in {@code loader}, or null while its Minecraft class is not loaded yet (or not under any
     * naming the table has for this version).
     */
    static Game find(Names names, ClassLoader loader, Instrumentation inst) throws Exception {
        // The Minecraft class has the same name in Mojang's and in Forge's naming, so it alone does not tell the two apart.
        // Where Forge has class names of its own (up to 1.16.5) they go with its member names and never with Mojang's
        // classes; before 1.14 there were no Mojang names at all, and what the table calls so is only how the agent asks.
        boolean ownClasses = names.className(MINECRAFT, Names.SRG) != null, old = names.has("mc.addTask");
        for (int[] n : NAMINGS) {
            if (n[0] == Names.MOJANG && (old || ownClasses && n[1] == Names.SRG))
                continue;
            String name = names.className(MINECRAFT, n[0]);
            if (name == null || !names.has("mc.instance") || names.member("mc.instance").name(n[1]) == null)
                continue;
            Class<?> mc = loaded(loader, name);
            if (mc == null)
                continue;
            Game game = new Game(names, loader, n[0], n[1], mc, inst);
            // The class names match; the member names decide between Mojang's and SRG for Forge.
            try {
                if (game.handle("mc.instance") != null)
                    return game;
            } catch (Mismatch e) {
                // not this naming
            }
        }
        return null;
    }

    /**
     * The class if {@code loader} has loaded it already, else null. Never loads anything. Through ClassLoader's own
     * findLoadedClass, except on Java 9 to 15: there the JVM prints a warning into the game's output the first time
     * anything reaches into java.lang, so the classes the loader has are asked of the JVM instead (see {@link Initiated}).
     */
    static Class<?> loaded(ClassLoader loader, String internalName) throws Exception {
        if (Initiated.NEEDED)
            return Initiated.find(loader, internalName.replace('/', '.'));
        if (findLoaded == null) {
            Method m = ClassLoader.class.getDeclaredMethod("findLoadedClass", String.class);
            Modules.open(ClassLoader.class, null);
            m.setAccessible(true);
            findLoaded = m;
        }
        return (Class<?>) findLoaded.invoke(loader, internalName.replace('/', '.'));
    }

    /** Lets the agent load these Mojang classes itself (by Mojang name). See the class comment. */
    void allowLoading(String... mojang) {
        for (String m : mojang)
            loading.put(m, null);
    }

    /** A class of the game by Mojang name: null if it is not loaded yet. */
    Class<?> type(String mojang) throws Exception {
        String name = names.className(mojang, classNaming);
        if (name == null)
            throw new Mismatch("no name for " + mojang);
        Class<?> c = loaded(loader, name);
        if (c == null && loading.containsKey(mojang))
            c = Class.forName(name.replace('/', '.'), false, loader);
        return c;
    }

    /** The runtime class name of a Mojang class, or null. */
    String runtimeName(String mojang) {
        String name = names.className(mojang, classNaming);
        return name == null ? null : name.replace('/', '.');
    }

    /**
     * The handle of a member, typed with Object for every reference (so it can be called with invokeExact through
     * {@link #call}), or null while one of its classes is not loaded. Throws {@link Mismatch} when the member is in the
     * table and its classes are loaded but it is not there.
     */
    MethodHandle handle(String key) throws Exception {
        MethodHandle h = handles.get(key);
        if (h != null)
            return h;
        Names.Member m = names.member(key);
        if (m == null)
            throw new Mismatch(key + " is not in the table for " + names.version);
        String name = m.name(memberNaming);
        if (name == null)
            throw new Mismatch(key + " has no name for this naming");
        Class<?> owner = type(m.owner);
        if (owner == null)
            return null;
        String desc = names.descriptor(m.desc, classNaming);
        if (desc == null)
            throw new Mismatch(key + ": a class in its descriptor has no name");
        // every class the descriptor names has to be loaded: resolving the type must not load anything
        for (String cls : classesIn(m.desc)) {
            if (names.knows(cls) && type(cls) == null)
                return null;
        }
        MethodHandles.Lookup lookup = Modules.lookup(owner, inst);
        try {
            switch (m.kind) {
            case 'm':
                h = lookup.findVirtual(owner, name, MethodType.fromMethodDescriptorString(desc, loader));
                break;
            case 's':
                h = lookup.findStatic(owner, name, MethodType.fromMethodDescriptorString(desc, loader));
                break;
            case 'f':
                h = lookup.findGetter(owner, name, MethodType.fromMethodDescriptorString("()" + desc, loader).returnType());
                break;
            case 'g':
                h = lookup.findStaticGetter(owner, name, MethodType.fromMethodDescriptorString("()" + desc, loader).returnType());
                break;
            case 'i':
                h = lookup.findConstructor(owner, MethodType.fromMethodDescriptorString(desc, loader));
                break;
            default:
                throw new Mismatch(key + " has kind " + m.kind);
            }
        } catch (NoSuchMethodException | NoSuchFieldException e) {
            throw new Mismatch(key + " (" + name + desc + ") is not in " + owner.getName());
        }
        h = h.asType(h.type().generic());
        if (m.kind == 'm' || m.kind == 'f')
            link(h);
        handles.put(key, h);
        return h;
    }

    /**
     * Calls a member's handle once with no object (null), here on the agent's thread: the JVM makes the code that
     * calls through a handle the first time it is called, a millisecond or so, and that is better spent here than on
     * the game's thread. It stops at the null with a NullPointerException before anything of the game runs.
     */
    static void link(MethodHandle h) {
        try {
            if (h.type().parameterCount() == 1)
                call(h, null);
            else if (h.type().parameterCount() == 2)
                call(h, null, null);
        } catch (Throwable expected) {
            // the null object, as meant
        }
    }

    /** The first of these keys the table has for this version, or null when it has none of them. */
    String either(String... keys) {
        for (String k : keys) {
            if (names.has(k))
                return k;
        }
        return null;
    }

    boolean has(String key) {
        return names.has(key);
    }

    // The calls. Every handle is generic (Object in, Object out), so these are exact.

    static Object call(MethodHandle h) throws Throwable {
        return (Object) h.invokeExact();
    }

    static Object call(MethodHandle h, Object a) throws Throwable {
        return (Object) h.invokeExact(a);
    }

    static Object call(MethodHandle h, Object a, Object b) throws Throwable {
        return (Object) h.invokeExact(a, b);
    }

    static Object call(MethodHandle h, Object a, int b) throws Throwable {
        return (Object) h.invokeExact(a, (Object) Integer.valueOf(b));
    }

    static Set<String> classesIn(String desc) {
        Set<String> out = null;
        int i = 0;
        while ((i = desc.indexOf('L', i)) >= 0) {
            int end = desc.indexOf(';', i);
            if (end < 0)
                break;
            if (out == null)
                out = new java.util.HashSet<>();
            out.add(desc.substring(i + 1, end));
            i = end + 1;
        }
        return out == null ? Collections.<String>emptySet() : out;
    }

    /**
     * The classes a loader has, as the JVM lists them (Instrumentation.getInitiatedClasses: no reflection). Listing
     * them costs a few milliseconds of the agent's thread, so the list is kept and made again at most every 5 seconds,
     * and only when a class is asked for that it does not have: once the agent has what it needs it is never made again.
     */
    static final class Initiated {
        static final boolean NEEDED;
        static {
            String v = System.getProperty("java.specification.version", "1.8");
            int feature = 8;
            try {
                feature = v.startsWith("1.") ? 8 : Integer.parseInt(v);
            } catch (NumberFormatException e) {
                // a version not seen yet: newer, then
                feature = 99;
            }
            NEEDED = feature >= 9 && feature <= 15;
        }
        static final long AGAIN_AFTER_NS = 5_000_000_000L;
        static volatile long againAfterNs = AGAIN_AFTER_NS; // the checks make it shorter, with the rest of the schedule
        private static ClassLoader of;
        private static Map<String, Class<?>> classes = Collections.emptyMap();
        private static long madeAt;

        static synchronized Class<?> find(ClassLoader loader, String name) throws Exception {
            Class<?> c = loader == of ? classes.get(name) : null;
            if (c != null)
                return c;
            long now = System.nanoTime();
            if (loader == of && now - madeAt < againAfterNs)
                return null;
            Instrumentation i = StatsAgent.instrumentation;
            if (i == null)
                throw new Mismatch("no instrumentation to list classes with");
            Class<?>[] all = i.getInitiatedClasses(loader);
            Map<String, Class<?>> made = new HashMap<>(all.length * 2);
            for (Class<?> k : all)
                made.put(k.getName(), k);
            of = loader;
            classes = made;
            madeAt = now;
            return made.get(name);
        }
    }

    /** Java 8 and Java 9 and later differ in how a private lookup is had; both are here, through reflection. */
    static final class Modules {
        private static final boolean NINE = !System.getProperty("java.specification.version", "1.8").startsWith("1.");
        private static Constructor<MethodHandles.Lookup> eight;
        private static Method privateLookupIn, getModule, isOpen, redefineModule;

        static MethodHandles.Lookup lookup(Class<?> c, Instrumentation inst) throws Exception {
            if (!NINE) {
                if (eight == null) {
                    Constructor<MethodHandles.Lookup> k = MethodHandles.Lookup.class.getDeclaredConstructor(Class.class, int.class);
                    k.setAccessible(true);
                    eight = k;
                }
                return eight.newInstance(c, 15); // public, private, protected, package
            }
            open(c, inst);
            if (privateLookupIn == null)
                privateLookupIn = MethodHandles.class.getMethod("privateLookupIn", Class.class, MethodHandles.Lookup.class);
            return (MethodHandles.Lookup) privateLookupIn.invoke(null, c, MethodHandles.lookup());
        }

        /**
         * Makes the package of {@code c} open to the agent, when it is in a named module that does not open it
         * (java.base for findLoadedClass; the game itself where a loader runs it as a module). Nothing changes for
         * anybody else: the agent's own module gains the right to look, that is all.
         */
        static void open(Class<?> c, Instrumentation inst) throws Exception {
            if (!NINE)
                return;
            if (getModule == null) {
                getModule = Class.class.getMethod("getModule");
                Class<?> moduleClass = getModule.getReturnType();
                isOpen = moduleClass.getMethod("isOpen", String.class, moduleClass);
                redefineModule = Instrumentation.class.getMethod("redefineModule", moduleClass, Set.class, Map.class, Map.class,
                    Set.class, Map.class);
            }
            Object module = getModule.invoke(c);
            Object ours = getModule.invoke(Game.class);
            String pkg = c.getName().lastIndexOf('.') < 0 ? "" : c.getName().substring(0, c.getName().lastIndexOf('.'));
            if ((Boolean) isOpen.invoke(module, pkg, ours))
                return;
            Instrumentation i = inst != null ? inst : StatsAgent.instrumentation;
            if (i == null)
                throw new Mismatch("cannot open " + pkg);
            redefineModule.invoke(i, module, Collections.emptySet(), Collections.emptyMap(),
                Collections.singletonMap(pkg, Collections.singleton(ours)), Collections.emptySet(), Collections.emptyMap());
        }
    }
}
