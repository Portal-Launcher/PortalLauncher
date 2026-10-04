// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.test;

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.TimeUnit;

/** A child JVM running the fake game, with its output collected line by line. */
final class Game {
    static final List<Game> LIVE = new CopyOnWriteArrayList<Game>();

    final Process process;
    final List<String> out = new CopyOnWriteArrayList<String>();
    final List<String> err = new CopyOnWriteArrayList<String>();
    private final Thread outReader;
    private final Thread errReader;

    private Game(Process process) {
        this.process = process;
        this.outReader = pump(process, "game-out", out, false);
        this.errReader = pump(process, "game-err", err, true);
        LIVE.add(this);
    }

    private static Thread pump(final Process process, String name, final List<String> sink, final boolean error) {
        Thread thread = new Thread(name) {
            @Override
            public void run() {
                try (BufferedReader in = new BufferedReader(new InputStreamReader(
                        error ? process.getErrorStream() : process.getInputStream(), StandardCharsets.UTF_8))) {
                    String line;
                    while ((line = in.readLine()) != null) {
                        sink.add(line);
                    }
                } catch (IOException e) {
                    // the process is gone
                }
            }
        };
        thread.setDaemon(true);
        thread.start();
        return thread;
    }

    /** Builds the command line of a child JVM. */
    static final class Builder {
        private final Jdk jdk;
        private final List<String> jvm = new ArrayList<String>();
        private final List<String> agents = new ArrayList<String>();
        private final List<String> classpath = new ArrayList<String>();
        private String main;

        Builder(Jdk jdk) {
            this.jdk = jdk;
            jvm.add("-Xmx128m");
            jvm.add("-XX:+UseSerialGC");
        }

        Builder jvm(String... options) {
            for (String option : options) {
                jvm.add(option);
            }
            return this;
        }

        Builder prop(String key, String value) {
            jvm.add("-D" + key + "=" + value);
            return this;
        }

        Builder agent(String jar, String options) {
            agents.add("-javaagent:" + jar + (options == null ? "" : "=" + options));
            return this;
        }

        Builder cp(String... entries) {
            for (String entry : entries) {
                classpath.add(entry);
            }
            return this;
        }

        Builder main(String mainClass) {
            this.main = mainClass;
            return this;
        }

        Game start() throws IOException {
            List<String> command = new ArrayList<String>();
            command.add(jdk.java.toString());
            command.addAll(jvm);
            command.addAll(agents);
            command.add("-cp");
            command.add(String.join(File.pathSeparator, classpath));
            command.add(main);
            return new Game(new ProcessBuilder(command).start());
        }
    }

    boolean has(String text) {
        for (String line : out) {
            if (line.contains(text)) {
                return true;
            }
        }
        return false;
    }

    boolean awaitOut(String text, long millis) throws InterruptedException {
        long deadline = System.currentTimeMillis() + millis;
        while (System.currentTimeMillis() < deadline) {
            if (has(text)) {
                return true;
            }
            if (!process.isAlive()) {
                outReader.join(2000);
                return has(text);
            }
            Thread.sleep(20);
        }
        return has(text);
    }

    /** Waits for the JVM to end, kills it and fails when it does not within the time. */
    int exitCode(long millis) throws InterruptedException {
        if (!process.waitFor(millis, TimeUnit.MILLISECONDS)) {
            process.destroyForcibly();
            throw new AssertionError("the game did not exit within " + millis + " ms\n" + dump());
        }
        outReader.join(3000);
        errReader.join(3000);
        return process.exitValue();
    }

    void kill() {
        process.destroyForcibly();
        LIVE.remove(this);
    }

    /** Lines that start with "[portal] ", in order. */
    List<String> markers() {
        List<String> markers = new ArrayList<String>();
        for (String line : out) {
            if (line.startsWith("[portal] ")) {
                markers.add(line);
            }
        }
        return markers;
    }

    /** Event names of the marker lines, in order. */
    List<String> events() {
        List<String> names = new ArrayList<String>();
        for (String marker : markers()) {
            names.add(marker.split(" ")[1]);
        }
        return names;
    }

    /** Milliseconds of the first marker with this event name. */
    long millis(String event) {
        for (String marker : markers()) {
            String[] parts = marker.split(" ");
            if (parts[1].equals(event)) {
                return Long.parseLong(parts[2]);
            }
        }
        throw new AssertionError("no marker " + event + "\n" + dump());
    }

    List<String> warnings() {
        List<String> warnings = new ArrayList<String>();
        for (String line : err) {
            if (line.startsWith("[portal] warning:")) {
                warnings.add(line);
            }
        }
        return warnings;
    }

    String dump() {
        return "--- stdout\n" + String.join("\n", out) + "\n--- stderr\n" + String.join("\n", err);
    }
}
