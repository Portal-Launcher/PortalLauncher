// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.lang.instrument.Instrumentation;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.SocketAddress;
import java.net.URL;
import java.security.CodeSource;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

import io.github.portal_launcher.agent.bridge.Bridge;

/**
 * The game while it is in the launcher's sandbox. Windows is what keeps it in there, and nothing here is needed for that: this is
 * for what would otherwise fail without a word. It tells the launcher what a mod was kept from, hands links and folders over to
 * be opened, and finds its way to the launcher and to friends (see Way).
 */
final class Box implements Bridge.Box {
    private static final int MOST_TOLD = 200;
    private static final Pattern JAR = Pattern.compile("([^/\\\\!%#]+\\.(?:jar|zip|litemod))", Pattern.CASE_INSENSITIVE);

    private final boolean helpers;
    private final String game;
    private Way way;
    private final Set<String> told = Collections.synchronizedSet(new HashSet<String>());
    private final ThreadLocal<Boolean> busy = new ThreadLocal<Boolean>();

    private Box(boolean helpers) {
        this.helpers = helpers;
        this.game = lower(new File("").getAbsolutePath());
    }

    static Box enter(String name, boolean helpers, Instrumentation instrumentation) throws IOException {
        final Box box = new Box(helpers);
        box.way = Way.open(name, new Way.Heard() {
            @Override
            public void heard(String[] words) {
                if (words.length > 0 && words[0].equals("threads")) {
                    box.way.say("threads", threads());
                }
            }
        });
        // Loaded now: the methods below are asked from the middle of the JDK, where loading a class could come back to them.
        new Opened();
        box.owner();
        Bridge.installBox(box);
        BoxTransformer.install(instrumentation);
        return box;
    }

    Way way() {
        return way;
    }

    private static String lower(String text) {
        return text.toLowerCase(Locale.ROOT).replace('/', '\\');
    }

    /** False when this thread is in here already. */
    private boolean begin() {
        if (busy.get() != null) {
            return false;
        }
        busy.set(Boolean.TRUE);
        return true;
    }

    // ---- what was kept from it

    @Override
    public void denied(String path) {
        // Most of what cannot be opened is a file of the game's own that is not there, and this is asked about every one of them.
        if (path.length() < 3 || (path.charAt(1) != ':' && !path.startsWith("\\\\")) || path.regionMatches(true, 0, game, 0, game.length())
                || told.size() >= MOST_TOLD || !begin()) {
            return;
        }
        try {
            if (!told.contains(lower(path)) && !reads(path) && told.add(lower(path))) {
                way.say("denied", path, owner());
            }
        } catch (Throwable t) {
            // the game has an exception of its own to deal with
        } finally {
            busy.remove();
        }
    }

    /**
     * Files.isWritable is answered with the same exception, and is asked about every library. What can be read was not kept from
     * anybody.
     */
    private static boolean reads(String path) {
        File file = new File(path);
        if (file.isDirectory()) {
            return file.list() != null;
        }
        try {
            new FileInputStream(file).close();
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    /** The file name of the mod whose code is running, empty when none of it is a mod's. */
    private String owner() {
        for (Class<?> type : Stack.now()) {
            CodeSource source = null;
            try {
                source = type.getProtectionDomain().getCodeSource();
            } catch (Throwable t) {
                continue;
            }
            URL where = source == null ? null : source.getLocation();
            if (where == null) {
                continue;
            }
            String text = where.toString().replace("%20", " ");
            // in the game's own mods folder: NeoForge has libraries in a folder of that name too
            int mods = lower(text).indexOf(game + "\\mods\\");
            if (mods < 0) {
                continue;
            }
            Matcher jar = JAR.matcher(text.substring(mods + game.length() + 6));
            if (jar.find()) {
                return jar.group(1);
            }
        }
        return "";
    }

    /** The classes this thread is in, which a stack trace only has the names of. */
    @SuppressWarnings({"removal", "deprecation"})
    private static final class Stack extends SecurityManager {
        static Class<?>[] now() {
            try {
                Class<?>[] all = new Stack().getClassContext();
                return all != null ? all : new Class<?>[0];
            } catch (Throwable t) {
                return new Class<?>[0];
            }
        }
    }

    // ---- files

    /**
     * Java finds the real name of a file by reading every folder above it, and the ones at the top are not the game's to read.
     * File.getCanonicalPath leaves out what it may not see, which is all the loaders need.
     */
    @Override
    public String realPath(String path) {
        File file = new File(path);
        if (!file.exists()) {
            return null;
        }
        try {
            return file.getCanonicalPath();
        } catch (IOException e) {
            return file.getAbsolutePath();
        }
    }

    // ---- connections

    @Override
    public SocketAddress connect(SocketAddress address) throws IOException {
        if (!(address instanceof InetSocketAddress)) {
            return address;
        }
        InetSocketAddress to = (InetSocketAddress) address;
        InetAddress where = to.getAddress();
        if (where == null || to.getPort() <= 0 || !(where.isLoopbackAddress() || where.isAnyLocalAddress())) {
            return address;
        }
        InetSocketAddress instead = way.reach(to.getPort());
        return instead != null ? instead : address;
    }

    // ---- other programs

    @Override
    public Process start(ProcessBuilder builder) {
        List<String> command = builder.command();
        if (command == null || command.isEmpty() || !begin()) {
            return null;
        }
        try {
            String what = opens(command);
            if (what != null && open(what)) {
                return new Opened();
            }
            if (!helpers && !asksTerminal(command) && told.add("start " + lower(String.valueOf(command.get(0))))) {
                way.say("program", String.valueOf(command.get(0)), owner());
            }
        } catch (RuntimeException e) {
            // it is left to fail by itself
        } finally {
            busy.remove();
        }
        return null;
    }

    /** The console library of the loaders looks for a terminal this way, on every system. */
    private static boolean asksTerminal(List<String> command) {
        String program = String.valueOf(command.get(0));
        return program.equals("tty") || program.equals("stty") || program.equals("infocmp");
    }

    /** What a command only opens with the program Windows has for it, null for every other command. */
    static String opens(List<String> command) {
        String program = lower(String.valueOf(command.get(0)));
        program = program.substring(program.lastIndexOf('\\') + 1);
        if (program.endsWith(".exe")) {
            program = program.substring(0, program.length() - 4);
        }
        List<String> rest = new ArrayList<String>(command.subList(1, command.size()));
        if (program.equals("rundll32") && !rest.isEmpty()) {
            String first = rest.remove(0);
            String lower = lower(first);
            if (!lower.startsWith("url.dll,fileprotocolhandler")) {
                return null;
            }
            String tail = first.substring("url.dll,FileProtocolHandler".length()).trim();
            return !tail.isEmpty() ? tail : rest.isEmpty() ? null : rest.get(0);
        }
        if (program.equals("explorer") && rest.size() == 1) {
            String what = rest.get(0);
            return lower(what).startsWith("/select,") ? new File(what.substring(8).replace("\"", "")).getParent() : what;
        }
        if (program.equals("cmd") && rest.size() >= 3 && rest.get(0).equalsIgnoreCase("/c") && rest.get(1).equalsIgnoreCase("start")) {
            return rest.get(rest.size() - 1);
        }
        return null;
    }

    @Override
    public boolean open(String what) {
        String text = what.trim();
        if (text.isEmpty() || text.length() > 4096) {
            return false;
        }
        way.say("open", text, owner());
        return true;
    }

    /** Stands for the program that would have opened it, and is done. */
    private static final class Opened extends Process {
        @Override
        public OutputStream getOutputStream() {
            return new ByteArrayOutputStream();
        }

        @Override
        public InputStream getInputStream() {
            return new ByteArrayInputStream(new byte[0]);
        }

        @Override
        public InputStream getErrorStream() {
            return new ByteArrayInputStream(new byte[0]);
        }

        @Override
        public int waitFor() {
            return 0;
        }

        @Override
        public int exitValue() {
            return 0;
        }

        @Override
        public void destroy() {
        }
    }

    // ---- a game that hangs

    /** What a JDK's tools would say about it; they cannot reach a game in here. */
    static String threads() {
        StringWriter text = new StringWriter();
        PrintWriter out = new PrintWriter(text);
        out.println("Full thread dump " + System.getProperty("java.vm.name") + " (" + System.getProperty("java.vm.version") + "):");
        for (Map.Entry<Thread, StackTraceElement[]> one : Thread.getAllStackTraces().entrySet()) {
            Thread thread = one.getKey();
            out.println();
            out.println("\"" + thread.getName() + "\"" + (thread.isDaemon() ? " daemon" : "") + " prio=" + thread.getPriority());
            out.println("   java.lang.Thread.State: " + thread.getState());
            for (StackTraceElement at : one.getValue()) {
                out.println("\tat " + at);
            }
            if (text.getBuffer().length() > 100 * 1024) {
                break;
            }
        }
        out.flush();
        return text.toString().replace("\r", "");
    }
}
