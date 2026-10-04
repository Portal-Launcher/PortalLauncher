// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.ConnectException;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.nio.charset.Charset;
import java.util.concurrent.TimeUnit;

/**
 * Holds glfwCreateWindow (or Display.create) until the launcher says go.
 *
 * The agent connects to a TCP port on 127.0.0.1 that the launcher is listening on. Lines from
 * the agent: "hello TOKEN", "waiting MS", "expired MS", "released MS". Lines from the launcher:
 * "go" and "abort". The connection is also the heartbeat: when the launcher process dies the
 * operating system closes it, and a held game then exits instead of sitting there forever.
 */
final class Gate implements Runnable {
    static final int EXIT_ABORT = 90;
    static final int EXIT_EXPIRED = 91;
    static final int EXIT_LOST = 92;

    private static final Charset ASCII = Charset.forName("ISO-8859-1");
    private static final int CONNECT_TIMEOUT_MILLIS = 3000;
    // System.exit can hang behind a shutdown hook, so halt takes over after this long
    private static final long EXIT_WATCHDOG_MILLIS = 3000;

    private final Timeline timeline;
    private final String token;
    private final int port;
    private final long timeoutMillis;
    private final boolean expireExit;

    private final Object lock = new Object();
    private boolean connectDone;       // guarded by lock, hello sent (or the attempt failed)
    private boolean released;          // guarded by lock
    private boolean disabled;          // guarded by lock, released because the gate could not work
    private boolean waitingAnnounced;  // guarded by lock
    private boolean releaseAnnounced;  // guarded by lock

    private OutputStream out;          // guarded by this
    private Socket socket;             // guarded by this

    Gate(Timeline timeline, String token, int port, long timeoutMillis, boolean expireExit) {
        this.timeline = timeline;
        this.token = token;
        this.port = port;
        this.timeoutMillis = timeoutMillis;
        this.expireExit = expireExit;
    }

    /** Connects in the background so the game keeps loading while the launcher is being reached. */
    void start() {
        Thread thread = new Thread(this, "portal-gate");
        thread.setDaemon(true);
        thread.start();
    }

    /** Called at the entry of the window creation method. Returns when the window may be created. */
    void await() {
        long deadline = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(timeoutMillis);
        boolean interrupted = false;
        boolean timedOut = false;
        boolean announce = false;

        synchronized (lock) {
            // The marker is only printed once the launcher is connected, so that a launcher that
            // sees it can answer right away. Connecting takes a few milliseconds and runs while
            // the game loads, so this normally does not wait at all.
            while (!connectDone && !released) {
                long left = deadline - System.nanoTime();
                if (left <= 0) {
                    timedOut = true;
                    break;
                }
                try {
                    TimeUnit.NANOSECONDS.timedWait(lock, left);
                } catch (InterruptedException e) {
                    // an interrupt must not open the gate, remember it for the caller
                    interrupted = true;
                }
            }
            if (disabled) {
                restoreInterrupt(interrupted);
                return;
            }
            if (!timedOut && !waitingAnnounced) {
                waitingAnnounced = true;
                announce = true;
            }
        }
        if (announce) {
            timeline.print("gate-waiting");
            send("waiting " + timeline.now());
        }

        synchronized (lock) {
            while (!released && !timedOut) {
                long left = deadline - System.nanoTime();
                if (left <= 0) {
                    timedOut = true;
                    break;
                }
                try {
                    TimeUnit.NANOSECONDS.timedWait(lock, left);
                } catch (InterruptedException e) {
                    interrupted = true;
                }
            }
            if (timedOut && !released && !expireExit) {
                released = true;
                lock.notifyAll();
            }
        }
        restoreInterrupt(interrupted);

        if (timedOut) {
            timeline.print("gate-expired");
            send("expired " + timeline.now());
            if (expireExit) {
                terminate(EXIT_EXPIRED, null);
            }
        }

        boolean announceRelease;
        synchronized (lock) {
            announceRelease = !releaseAnnounced;
            releaseAnnounced = true;
        }
        if (announceRelease) {
            timeline.print("gate-released");
            send("released " + timeline.now());
            closeSocket();
        }
    }

    @Override
    public void run() {
        try {
            Socket connected = connect();
            if (connected == null) {
                return;
            }
            synchronized (this) {
                socket = connected;
                out = connected.getOutputStream();
            }
            send("hello " + token);
            synchronized (lock) {
                connectDone = true;
                lock.notifyAll();
            }

            BufferedReader in = new BufferedReader(new InputStreamReader(connected.getInputStream(), ASCII));
            String line;
            while ((line = in.readLine()) != null) {
                line = line.trim();
                if (line.equals("go")) {
                    release();
                } else if (line.equals("abort") && !isReleased()) {
                    terminate(EXIT_ABORT, "gate-aborted");
                }
                // anything else is ignored so the launcher can grow the protocol
            }
            // end of stream: the launcher closed the connection or died
            if (!isReleased()) {
                terminate(EXIT_LOST, "gate-lost");
            }
        } catch (Throwable t) {
            if (!isReleased()) {
                terminate(EXIT_LOST, "gate-lost");
            }
        }
    }

    private Socket connect() {
        Socket candidate = new Socket();
        try {
            InetAddress loopback = InetAddress.getByAddress(new byte[] {127, 0, 0, 1});
            candidate.connect(new InetSocketAddress(loopback, port), CONNECT_TIMEOUT_MILLIS);
            candidate.setTcpNoDelay(true);
            return candidate;
        } catch (ConnectException refused) {
            // The launcher listens before it starts the game, so a refusal means it is gone. No retry:
            // the answer is certain, and Windows takes about two seconds to report it on Java 8.
            closeQuietly(candidate);
            terminate(EXIT_LOST, "gate-lost");
            return null;
        } catch (IOException other) {
            // blocked or unreachable: a problem of this machine, not proof of a dead launcher
            closeQuietly(candidate);
            failOpen("cannot reach the launcher on port " + port + ": " + other);
            return null;
        }
    }

    /** The gate cannot work, so the game goes on as if there was no gate. */
    private void failOpen(String reason) {
        Console.warn("gate disabled, the game continues without it: " + reason);
        synchronized (lock) {
            disabled = true;
            released = true;
            lock.notifyAll();
        }
    }

    private static void restoreInterrupt(boolean interrupted) {
        if (interrupted) {
            Thread.currentThread().interrupt();
        }
    }

    private void release() {
        synchronized (lock) {
            released = true;
            lock.notifyAll();
        }
    }

    private boolean isReleased() {
        synchronized (lock) {
            return released;
        }
    }

    private synchronized void send(String line) {
        if (out == null) {
            return;
        }
        try {
            out.write((line + "\n").getBytes(ASCII));
            out.flush();
        } catch (IOException e) {
            // the reader thread sees a broken connection by itself
        }
    }

    private void closeSocket() {
        Socket toClose;
        synchronized (this) {
            toClose = socket;
            socket = null;
            out = null;
        }
        closeQuietly(toClose);
    }

    private static void closeQuietly(Socket s) {
        if (s != null) {
            try {
                s.close();
            } catch (IOException e) {
                // nothing to do
            }
        }
    }

    private void terminate(final int code, String marker) {
        if (marker != null) {
            timeline.print(marker);
        }
        Thread watchdog = new Thread("portal-gate-watchdog") {
            @Override
            public void run() {
                try {
                    Thread.sleep(EXIT_WATCHDOG_MILLIS);
                } catch (InterruptedException e) {
                    // halt anyway
                }
                Runtime.getRuntime().halt(code);
            }
        };
        watchdog.setDaemon(true);
        watchdog.start();
        try {
            System.exit(code);
        } catch (Throwable t) {
            Runtime.getRuntime().halt(code);
        }
    }
}
