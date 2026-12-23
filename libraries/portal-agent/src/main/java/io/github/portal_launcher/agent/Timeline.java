// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.lang.management.ManagementFactory;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

/** Prints the "[portal] event millis" marker lines. Each timeline event is printed at most once. */
public final class Timeline {
    public static final int JVM_START = 0;
    public static final int MAIN_CLASS = 1;
    public static final int LOADER_READY = 2;
    public static final int WINDOW_CREATE = 3;
    public static final int FIRST_FRAME = 4;
    public static final int TITLE_SCREEN = 5;

    private static final String[] NAMES = {
        "jvm-start", "main-class", "loader-ready", "window-create", "first-frame", "title-screen"
    };
    private static final long START_WAIT_MILLIS = 2000;

    /** Hears every marker that is printed, with the number printed on the line, and those a silenced timeline does not print. */
    interface Listener {
        void marker(String name, long millis);
    }

    private final boolean enabled;
    private final long createdMillis;
    private final AtomicInteger fired = new AtomicInteger();
    private final CountDownLatch startKnown = new CountDownLatch(1);
    private volatile boolean ready;
    private boolean abandoned;       // guarded by this
    private volatile long jvmStartMillis;
    private Listener listener;                       // guarded by this
    private volatile boolean listening;
    private final java.util.List<String> history = new java.util.ArrayList<String>();  // guarded by this, "name millis"

    /** The JVM start time is read right here, which tests rely on. jvm-start is not printed. */
    public Timeline(boolean enabled) {
        this(enabled, true);
    }

    private Timeline(boolean enabled, boolean readStartNow) {
        this.enabled = enabled;
        this.createdMillis = System.currentTimeMillis();
        if (readStartNow) {
            this.jvmStartMillis = readJvmStart(createdMillis);
            this.ready = true;
            this.startKnown.countDown();
        }
    }

    /**
     * The timeline of a real launch. Asking ManagementFactory for the JVM start time loads dozens
     * of classes, which would be time added to every launch right at the start, so it happens on a
     * thread of its own. That thread prints jvm-start with the time premain began, and every other
     * marker waits for it, so the order of the lines is the same as if it all ran in premain.
     * @param enabled false silences the timeline events, print() still works for the gate lines
     */
    static Timeline start(boolean enabled) {
        final Timeline timeline = new Timeline(enabled, false);
        Thread thread = new Thread("portal-timeline") {
            @Override
            public void run() {
                long start = readJvmStart(timeline.createdMillis);
                timeline.onStartRead(start);
            }
        };
        thread.setDaemon(true);
        thread.start();
        return timeline;
    }

    private synchronized void onStartRead(long start) {
        if (abandoned) {
            return;
        }
        jvmStartMillis = start;
        if (enabled && markFired(JVM_START)) {
            long millis = Math.max(0, createdMillis - start);
            Console.line("[portal] " + NAMES[JVM_START] + " " + millis);
            heard(NAMES[JVM_START], millis);
        }
        ready = true;
        startKnown.countDown();
    }

    /** Sets the bit of the event, true when this call was the first to do so. */
    private boolean markFired(int event) {
        int bit = 1 << event;
        for (;;) {
            int seen = fired.get();
            if ((seen & bit) != 0) {
                return false;
            }
            if (fired.compareAndSet(seen, seen | bit)) {
                return true;
            }
        }
    }

    private static long readJvmStart(long fallback) {
        try {
            return ManagementFactory.getRuntimeMXBean().getStartTime();
        } catch (Throwable t) {
            // no java.management in a trimmed runtime: count from premain instead
            return fallback;
        }
    }

    private long awaitStart() {
        if (!ready) {
            try {
                startKnown.await(START_WAIT_MILLIS, TimeUnit.MILLISECONDS);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
            if (!ready) {
                // never hold the game up for a marker: count from premain and stay quiet about jvm-start
                synchronized (this) {
                    if (!ready) {
                        abandoned = true;
                        jvmStartMillis = createdMillis;
                        ready = true;
                        startKnown.countDown();
                    }
                }
            }
        }
        return jvmStartMillis;
    }

    public long now() {
        long elapsed = System.currentTimeMillis() - awaitStart();
        return elapsed < 0 ? 0 : elapsed;
    }

    /** The JVM start time in epoch milliseconds, the clock the markers count from. */
    public long startMillis() {
        return awaitStart();
    }

    public boolean fired(int event) {
        return (fired.get() & (1 << event)) != 0;
    }

    /** Prints the event the first time it is reported. When disabled only a listener, the frame meter, is told. */
    public void event(int event) {
        if (enabled) {
            if (markFired(event)) {
                print(NAMES[event]);
            }
        } else if (listening && markFired(event)) {
            heard(NAMES[event], now());
        }
    }

    /** One marker line, whatever the timeline setting is. */
    public void print(String name) {
        long millis = now();
        Console.line("[portal] " + name + " " + millis);
        heard(name, millis);
    }

    private synchronized void heard(String name, long millis) {
        history.add(name + " " + millis);
        if (listener != null) {
            listener.marker(name, millis);
        }
    }

    /** One listener at most. It is told about the markers printed so far first, so the order is kept. */
    synchronized void setListener(Listener newListener) {
        for (String entry : history) {
            int space = entry.lastIndexOf(' ');
            newListener.marker(entry.substring(0, space), Long.parseLong(entry.substring(space + 1)));
        }
        listener = newListener;
        listening = true;
    }
}
