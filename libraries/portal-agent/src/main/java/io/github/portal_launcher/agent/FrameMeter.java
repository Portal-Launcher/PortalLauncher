// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.util.Arrays;

/**
 * Counts buffer swaps (glfwSwapBuffers, or Display.update on LWJGL 2) and writes one line a second
 * to the file given with frames=FILE. It works the same under every mod loader because it only
 * looks at the one call every OpenGL frame ends with.
 *
 * File format, plain ASCII, one line per second:
 *
 *   # portal-frames 1 jvm-start-epoch-ms=N       (first line)
 *   # marker NAME MILLIS                           (a launch marker, as printed on the game's stdout)
 *   MILLIS FRAMES P50 P99 MAX                    (one per second)
 *   # gc MILLIS PAUSED USED MOST                  (only after a second in which Java tidied its memory)
 *   # world MILLIS                                (a world was joined, left or changed, or the resources read anew)
 *   # stall MILLIS GAP SAMPLE SAMPLE ...          (a picture took GAP milliseconds, and what the game did meanwhile)
 *
 * PAUSED is how many milliseconds of that second the game stood still for it; USED and MOST are the
 * megabytes of heap in use afterwards and the most it may take. The line stands right before the one of
 * its second, so a long gap can be told from one that had another reason. The world line is there because loading
 * one makes every game stand still, which is nobody's trouble. Minecraft starts threads of its own for it, with the
 * same names in every version and under every loader, so they are looked for once a second (see worldThread).
 *
 * A SAMPLE is the calls the drawing thread was in, innermost first, with commas between them. They are only looked at
 * once a picture is late, so a game that runs well is never stopped for it.
 *
 * Comment lines start with #. The launch markers are copied in so the file is a complete record of a
 * launch on its own, whether or not the launcher reads the game's output.
 *
 * MILLIS is when the line was written, in milliseconds since the JVM started (the clock of the
 * launch markers). FRAMES is the number of swaps in that second. P50, P99 and MAX are the 50th and
 * 99th percentile and the largest gap between two swaps in that second, in milliseconds with two
 * decimals. A second with no swap at all (a stall) is written as 0 frames and zero gaps. Nothing is
 * written before the first swap. On a normal exit a last, shorter line closes the file.
 *
 * The render thread only takes a lock for a few instructions per swap; sorting and writing happen on
 * a thread of its own. If the file cannot be opened or written the meter says so once and stops, the
 * game never notices.
 */
public final class FrameMeter implements Runnable, Timeline.Listener {
    private static final long STOOD_NANOS = 3000000000L;
    private static final long WINDOW_NANOS = 1000L * 1000000L;
    private static final int MAX_GAPS = 1 << 20;
    // A picture this late is one somebody sees.
    private static final long STALL_MILLIS = 250;
    // How late it is when its calls are looked at. Short waits are seen a few times, long ones do not fill the file.
    private static final int[] LOOK_AT = {100, 150, 200, 300, 500, 900, 1600, 3000};
    private static final int LOOK_EVERY = 40;
    private static final int MAX_STALLS = 400;
    private static final int MAX_CALLS = 40;

    private final Timeline timeline;
    private final OutputStream out;
    private final Object lock = new Object();

    private long[] gaps = new long[2048];  // guarded by lock, nanoseconds
    private int gapCount;                  // guarded by lock
    private int frames;                    // guarded by lock
    private long last;                     // guarded by lock, System.nanoTime() of the previous swap
    private boolean seenFrame;             // guarded by lock
    private Thread drawing;                // guarded by lock, the thread of the previous swap
    private long stallFrom;                // guarded by lock, the swap before the last long gap
    private long stallGap;                 // guarded by lock, nanoseconds

    private final Object writeLock = new Object();
    // Own lock, so a marker can be handed over from inside the timeline's lock without ever waiting for the writer.
    // Lock order: writeLock, then the timeline, then markerLock.
    private final Object markerLock = new Object();
    private final java.util.List<String> pendingMarkers = new java.util.ArrayList<String>();  // guarded by markerLock
    private boolean headerWritten;         // guarded by writeLock
    private boolean failed;                // guarded by writeLock
    private boolean closed;                // guarded by writeLock
    private volatile boolean stopped;
    private volatile long beat = System.nanoTime();  // when the writer thread last woke up
    private volatile long collectedAtBeat;           // milliseconds of garbage collection up to then
    private volatile long stoodUntil = beat;         // when the process last went on after standing still
    private volatile Thread worldServer;   // the singleplayer world's own thread, as writeWorlds last saw it
    private java.util.List<java.lang.management.GarbageCollectorMXBean> collectors;  // guarded by writeLock, null before the first look
    private long collected;                // guarded by writeLock, milliseconds up to the last look
    // guarded by writeLock, null before the first look: the threads that were there already
    private java.util.Map<Thread, Boolean> worldThreads;

    private FrameMeter(Timeline timeline, OutputStream out) {
        this.timeline = timeline;
        this.out = out;
    }

    /** Opens the file now, so a bad path is reported at startup. Returns null when the meter cannot run. */
    static FrameMeter open(String path, Timeline timeline) {
        try {
            File file = new File(path);
            File parent = file.getAbsoluteFile().getParentFile();
            if (parent != null && !parent.isDirectory()) {
                throw new IOException("the folder " + parent + " does not exist");
            }
            return new FrameMeter(timeline, new FileOutputStream(file, false));
        } catch (Throwable t) {
            Console.warn("frame meter is off, cannot write " + path + ": " + t);
            return null;
        }
    }

    /** A launch marker, kept until the writer thread writes it. */
    @Override
    public void marker(String name, long millis) {
        synchronized (markerLock) {
            if (!stopped) {
                pendingMarkers.add("# marker " + name + " " + millis);
            }
        }
    }

    /** Starts the writer thread and the exit hook. */
    void start() {
        timeline.setListener(this);
        Thread writer = new Thread("portal-frames") {
            @Override
            public void run() {
                writeLoop();
            }
        };
        writer.setDaemon(true);
        writer.start();
        Thread looker = new Thread("portal-stalls") {
            @Override
            public void run() {
                try {
                    lookLoop();
                } catch (Throwable t) {
                    // the frames are still counted, only nobody says what a long one was busy with
                }
            }
        };
        looker.setDaemon(true);
        looker.start();
        try {
            Runtime.getRuntime().addShutdownHook(new Thread("portal-frames-exit") {
                @Override
                public void run() {
                    finish();
                }
            });
        } catch (Throwable t) {
            // the last partial second is lost, nothing else
        }
    }

    /** One swap. Called on the render thread by the bridge, must stay cheap and must not throw. */
    @Override
    public void run() {
        long now = System.nanoTime();
        synchronized (lock) {
            frames++;
            boolean counts = seenFrame && !(now - last > STOOD_NANOS && (stoodUntil - last > 0 || stood(now)));
            if (counts && gapCount < MAX_GAPS) {
                if (gapCount == gaps.length) {
                    gaps = Arrays.copyOf(gaps, Math.min(MAX_GAPS, gaps.length * 2));
                }
                gaps[gapCount++] = now - last;
            }
            if (counts && now - last >= STALL_MILLIS * 1000000L) {
                stallFrom = last;
                stallGap = now - last;
            }
            seenFrame = true;
            drawing = Thread.currentThread();
            last = now;
        }
    }

    /**
     * Whether nothing of the process ran for a while: the launcher set the game aside, or the machine slept. That is
     * not a picture that took long. A garbage collection stops everything too, but the player does feel that one.
     */
    private boolean stood(long now) {
        long still = now - beat;
        return still > STOOD_NANOS && collectedMillis() - collectedAtBeat < still / 2000000L;
    }

    private static long collectedMillis() {
        long all = 0;
        try {
            for (java.lang.management.GarbageCollectorMXBean one : java.lang.management.ManagementFactory.getGarbageCollectorMXBeans()) {
                all += pauses(one.getName()) ? Math.max(0, one.getCollectionTime()) : 0;
            }
        } catch (Throwable t) {
            // a Java without them: then a long stop is never taken for a collection
        }
        return all;
    }

    /** Waits for a picture that is late, and notes what its thread is busy with. */
    private void lookLoop() throws InterruptedException {
        java.util.List<String> samples = new java.util.ArrayList<String>();
        long from = 0;
        int looks = 0;
        int written = 0;
        while (!stopped && written < MAX_STALLS) {
            Thread.sleep(LOOK_EVERY);
            long since;
            long gap = 0;
            Thread thread;
            boolean drawn;
            synchronized (lock) {
                since = last;
                thread = drawing;
                drawn = seenFrame;
                if (looks > 0 && stallFrom == from) {
                    gap = stallGap;
                }
            }
            if (!drawn) {
                continue;
            }
            if (since != from) {
                if (gap > 0 && !samples.isEmpty()) {
                    written++;
                    StringBuilder line = new StringBuilder("# stall ").append(timeline.now()).append(' ').append(gap / 1000000L);
                    for (String sample : samples) {
                        line.append(' ').append(sample);
                    }
                    synchronized (writeLock) {
                        if (!closed) {
                            write(line.toString());
                        }
                    }
                }
                samples.clear();
                looks = 0;
                from = since;
            }
            long late = (System.nanoTime() - since) / 1000000L;
            if (looks >= LOOK_AT.length || late < LOOK_AT[looks]) {
                continue;
            }
            while (looks < LOOK_AT.length && late >= LOOK_AT[looks]) {
                looks++;
            }
            StackTraceElement[] calls = thread.getStackTrace();
            if (waits(calls)) {
                // The picture waits for the world, which has a thread of its own.
                Thread server = worldServer;
                if (server != null && server.isAlive()) {
                    StackTraceElement[] there = server.getStackTrace();
                    if (!waits(there) && !rests(there)) {
                        calls = there;
                    }
                }
            }
            if (calls.length > 0 && !rests(calls)) {
                samples.add(sample(calls));
            }
        }
    }

    /** Whether a thread does nothing because it was told to: a limit on the frames, or a window nobody looks at. */
    public static boolean rests(StackTraceElement[] calls) {
        int at = 0;
        while (at < calls.length && calls[at].getClassName().startsWith("jdk.internal.")) {
            at++;
        }
        for (int i = 0; i < Math.min(4, calls.length); i++) {
            String method = calls[i].getMethodName();
            if (method.contains("glfwWaitEvents") || method.equals("sleep") || method.equals("sleep0") || method.equals("sleepNanos0")) {
                return true;
            }
        }
        // A plain pause, not one for the result of other work: that one is called by Java's own classes.
        while (at < calls.length && (calls[at].getMethodName().startsWith("park"))) {
            at++;
            if (at < calls.length && !calls[at].getMethodName().startsWith("park")) {
                return !calls[at].getClassName().startsWith("java.") && !calls[at].getMethodName().toLowerCase(java.util.Locale.ROOT).contains("wait");
            }
        }
        return false;
    }

    /** Whether a thread waits for another one. */
    static boolean waits(StackTraceElement[] calls) {
        for (int i = 0; i < Math.min(3, calls.length); i++) {
            String method = calls[i].getMethodName();
            if (method.startsWith("park") || method.equals("wait") || method.equals("wait0")) {
                return true;
            }
        }
        return false;
    }

    /** The calls as one word. Java's own are left out, except the innermost, as they say nothing about who called. */
    public static String sample(StackTraceElement[] calls) {
        StringBuilder sb = new StringBuilder(1024);
        int kept = 0;
        for (int i = 0; i < calls.length && kept < MAX_CALLS; i++) {
            String owner = calls[i].getClassName();
            if (i > 0 && (owner.startsWith("java.") || owner.startsWith("jdk.") || owner.startsWith("sun."))) {
                continue;
            }
            // With the layer in front, where there is one: it has the mod's id.
            String call = calls[i].toString();
            int open = call.indexOf('(');
            call = open > 0 ? call.substring(0, open) : owner + "." + calls[i].getMethodName();
            if (kept++ > 0) {
                sb.append(',');
            }
            for (int c = 0; c < call.length(); c++) {
                char one = call.charAt(c);
                sb.append(one <= ' ' || one == ',' || one > '~' ? '_' : one);
            }
        }
        return sb.toString();
    }

    private void writeLoop() {
        long next = System.nanoTime() + WINDOW_NANOS;
        while (!stopped) {
            long wait = next - System.nanoTime();
            if (wait > 0) {
                try {
                    Thread.sleep(wait / 1000000L, (int) (wait % 1000000L));
                } catch (InterruptedException e) {
                    return;
                }
            }
            if (stopped) {
                return;
            }
            long now = System.nanoTime();
            if (stood(now)) {
                stoodUntil = now;
            }
            flush(false);
            collectedAtBeat = collectedMillis();
            beat = System.nanoTime();
            next += WINDOW_NANOS;
            long late = System.nanoTime() - next;
            if (late > 0) {
                // woke up far too late (a suspended machine): do not fire a burst of empty lines
                next += (late / WINDOW_NANOS + 1) * WINDOW_NANOS;
            }
        }
    }

    /**
     * Writes the line of the second that just ended, nothing before the first swap. With {@code last}
     * the window is whatever is left and the file is closed afterwards. Taking the counts and writing
     * them happen under one lock, so a flush that races the exit cannot lose a window.
     */
    private void flush(boolean last) {
        synchronized (writeLock) {
            if (closed) {
                return;
            }
            writePendingMarkers();
            long[] copy;
            int count;
            int swaps;
            synchronized (lock) {
                swaps = frames;
                count = gapCount;
                if (seenFrame && (swaps > 0 || !last)) {
                    copy = Arrays.copyOf(gaps, count);
                    frames = 0;
                    gapCount = 0;
                } else {
                    copy = null;
                }
            }
            if (copy != null) {
                Arrays.sort(copy);
                writeWorlds();
                writeCollections();
                write(line(timeline.now(), swaps, copy, count));
            }
            if (last) {
                closed = true;
                try {
                    out.close();
                } catch (IOException e) {
                    // nothing left to do
                }
            }
        }
    }

    /** Exit: the last partial second, then close. Must never get in the way of the exit. */
    private void finish() {
        try {
            flush(true);
        } catch (Throwable t) {
            // ignored on purpose
        } finally {
            stopped = true;
        }
    }

    /**
     * Whether a collector's time is time the game stood still. The newer ones also list the work they do
     * beside the game ("ZGC Cycles", "Shenandoah Cycles", "G1 Concurrent GC"), which stops nothing.
     */
    public static boolean pauses(String collector) {
        return collector != null && !collector.contains("Cycles") && !collector.contains("Concurrent GC");
    }

    /**
     * Whether a thread of this name is one Minecraft starts when a world is joined, left or changed: its own server for
     * a singleplayer world, the connection to somebody else's, and the sound, which starts over with every world and
     * every reload of the resources (1.14 and later).
     */
    public static boolean worldThread(String name) {
        return name != null && (name.equals("Server thread") || name.equals("Sound engine") || name.startsWith("Server Connector")
                || (name.startsWith("Netty ") && name.contains("Client IO")));
    }

    /** Called with writeLock held, on the writer thread. The first look only remembers who is there. */
    private void writeWorlds() {
        try {
            boolean first = worldThreads == null;
            if (first) {
                worldThreads = new java.util.WeakHashMap<Thread, Boolean>();
            }
            ThreadGroup all = Thread.currentThread().getThreadGroup();
            while (all.getParent() != null) {
                all = all.getParent();
            }
            Thread[] there = new Thread[all.activeCount() * 2 + 16];
            int count = all.enumerate(there, true);
            boolean started = false;
            for (int i = 0; i < count; i++) {
                if ("Server thread".equals(there[i].getName())) {
                    worldServer = there[i];
                }
                if (worldThread(there[i].getName()) && worldThreads.put(there[i], Boolean.TRUE) == null) {
                    started = true;
                }
            }
            if (started && !first) {
                write("# world " + timeline.now());
            }
        } catch (Throwable t) {
            // not allowed to look: loading a world then counts like anything else
            worldThreads = new java.util.WeakHashMap<Thread, Boolean>();
        }
    }

    /** Called with writeLock held, on the writer thread. The first look only remembers where the counts stand. */
    private void writeCollections() {
        try {
            boolean first = collectors == null;
            if (first) {
                collectors = new java.util.ArrayList<java.lang.management.GarbageCollectorMXBean>();
                for (java.lang.management.GarbageCollectorMXBean one : java.lang.management.ManagementFactory.getGarbageCollectorMXBeans()) {
                    if (pauses(one.getName())) {
                        collectors.add(one);
                    }
                }
            }
            long all = 0;
            for (java.lang.management.GarbageCollectorMXBean one : collectors) {
                all += pauses(one.getName()) ? Math.max(0, one.getCollectionTime()) : 0;
            }
            long paused = all - collected;
            collected = all;
            if (first || paused <= 0) {
                return;
            }
            Runtime runtime = Runtime.getRuntime();
            long used = (runtime.totalMemory() - runtime.freeMemory()) >> 20;
            write("# gc " + timeline.now() + " " + paused + " " + used + " " + (runtime.maxMemory() >> 20));
        } catch (Throwable t) {
            // a Java without these counts: the frames are still worth having
            collectors = new java.util.ArrayList<java.lang.management.GarbageCollectorMXBean>();
        }
    }

    /** Called with writeLock held. */
    private void writePendingMarkers() {
        java.util.List<String> markers;
        synchronized (markerLock) {
            if (pendingMarkers.isEmpty()) {
                return;
            }
            markers = new java.util.ArrayList<String>(pendingMarkers);
            pendingMarkers.clear();
        }
        for (String marker : markers) {
            write(marker);
        }
    }

    /** Called with writeLock held. */
    private void write(String line) {
        if (failed) {
            return;
        }
        try {
            if (!headerWritten) {
                headerWritten = true;
                out.write(("# portal-frames 1 jvm-start-epoch-ms=" + timeline.startMillis() + "\n").getBytes("ISO-8859-1"));
            }
            out.write((line + "\n").getBytes("ISO-8859-1"));
            out.flush();
        } catch (Throwable t) {
            failed = true;
            Console.warn("frame meter stopped, cannot write the file: " + t);
        }
    }

    /**
     * One output line. {@code sortedGaps} holds {@code count} gaps in nanoseconds in ascending order.
     * Public for the unit tests.
     */
    public static String line(long millis, int frames, long[] sortedGaps, int count) {
        StringBuilder sb = new StringBuilder(48);
        sb.append(millis).append(' ').append(frames).append(' ');
        millisText(sb, percentile(sortedGaps, count, 50)).append(' ');
        millisText(sb, percentile(sortedGaps, count, 99)).append(' ');
        millisText(sb, count == 0 ? 0 : sortedGaps[count - 1]);
        return sb.toString();
    }

    /** Nearest-rank percentile of an ascending array, 0 for no gaps. */
    public static long percentile(long[] sorted, int count, int percent) {
        if (count <= 0) {
            return 0;
        }
        int index = (int) (((long) count * percent + 99) / 100) - 1;
        return sorted[Math.max(0, Math.min(count - 1, index))];
    }

    /** Nanoseconds as milliseconds with two decimals, without any locale. */
    static StringBuilder millisText(StringBuilder sb, long nanos) {
        long hundredths = (nanos + 5000) / 10000;
        sb.append(hundredths / 100).append('.');
        long fraction = hundredths % 100;
        if (fraction < 10) {
            sb.append('0');
        }
        return sb.append(fraction);
    }
}
