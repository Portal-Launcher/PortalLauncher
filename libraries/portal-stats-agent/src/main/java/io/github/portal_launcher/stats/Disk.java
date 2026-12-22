// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.stats;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.TimeZone;

/**
 * The agent's folder, {@code <game folder>/.portal/stats}: the servers' files, the agent's own state and its log.
 * Only ever touched from the agent's thread (and its shutdown hook, after that thread is done).
 */
final class Disk {
    static final String STATE = "agent-state.txt";
    static final String LOG = "agent.log";
    static final int LOG_AT_MOST = 16 * 1024;
    static final int STATE_AT_MOST = 500;

    final File dir;
    /** server id -> when the agent (or the player, with the Statistics screen) last asked it for statistics */
    private final Map<String, Long> asked = new LinkedHashMap<>();
    /** file name -> its newest text, for the files that could not be written yet */
    private final Map<String, String> late = new LinkedHashMap<>();

    Disk(File dir) {
        this.dir = dir;
    }

    /** Writes a whole file or nothing: the text goes to a temporary file next to it, which then replaces it. */
    void write(String name, String text) throws IOException {
        if (!dir.isDirectory() && !dir.mkdirs() && !dir.isDirectory())
            throw new IOException("cannot make " + dir);
        File target = new File(dir, name);
        File temp = new File(dir, "." + name + ".tmp");
        OutputStream out = new FileOutputStream(temp);
        try {
            out.write(text.getBytes(StandardCharsets.UTF_8));
            out.flush();
        } finally {
            out.close();
        }
        try {
            Files.move(temp.toPath(), target.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } catch (AtomicMoveNotSupportedException e) {
            Files.move(temp.toPath(), target.toPath(), StandardCopyOption.REPLACE_EXISTING);
        }
    }

    /**
     * Writes a file, or keeps its text for {@link #again}: a scanner or Portal itself can have it open for a moment.
     * False when something is still waiting.
     */
    boolean keep(String name, String text) {
        late.put(name, text);
        return again();
    }

    /** Tries the files that could not be written once more. Whether all of them are written now. */
    boolean again() {
        for (Iterator<Map.Entry<String, String>> it = late.entrySet().iterator(); it.hasNext();) {
            Map.Entry<String, String> e = it.next();
            try {
                write(e.getKey(), e.getValue());
                it.remove();
            } catch (IOException busy) {
                // it stays for the next time
            }
        }
        return late.isEmpty();
    }

    // When servers were asked

    void readState() {
        asked.clear();
        try {
            File f = new File(dir, STATE);
            if (!f.isFile() || f.length() > 64 * 1024)
                return;
            for (String line : new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8).split("\n")) {
                String[] p = line.trim().split(" ");
                if (p.length == 2 && p[0].matches("[0-9a-f]{1,64}"))
                    asked.put(p[0], Long.valueOf(p[1]));
            }
        } catch (Exception e) {
            asked.clear(); // a state that cannot be read is no state: the 30 minutes start again
        }
    }

    long lastAsked(String id) {
        Long t = asked.get(id);
        return t == null ? 0 : t.longValue();
    }

    /** Writes down that a server was asked. When that cannot be written it is as if it had not been. */
    void asked(String id, long at) throws IOException {
        Long before = asked.remove(id);
        asked.put(id, Long.valueOf(at));
        while (asked.size() > STATE_AT_MOST)
            asked.remove(asked.keySet().iterator().next());
        StringBuilder out = new StringBuilder("# when the Portal stats agent last asked each server for statistics\n");
        for (Map.Entry<String, Long> e : asked.entrySet())
            out.append(e.getKey()).append(' ').append(e.getValue()).append('\n');
        try {
            write(STATE, out.toString());
        } catch (IOException e) {
            asked.remove(id);
            if (before != null)
                asked.put(id, before);
            throw e;
        }
    }

    // The log: one line when the agent switches itself off, kept short

    void log(String line) {
        try {
            File f = new File(dir, LOG);
            List<String> keep = new ArrayList<>();
            if (f.isFile() && f.length() < 1024 * 1024) {
                for (String l : new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8).split("\n")) {
                    if (!l.isEmpty())
                        keep.add(l);
                }
            }
            keep.add(stamp(System.currentTimeMillis()) + " " + line.replace('\n', ' ').replace('\r', ' '));
            StringBuilder out = new StringBuilder();
            for (int i = keep.size() - 1, size = 0; i >= 0; i--) {
                size += keep.get(i).length() + 1;
                if (size > LOG_AT_MOST)
                    break;
                out.insert(0, keep.get(i) + "\n");
            }
            write(LOG, out.toString());
        } catch (Throwable t) {
            // nowhere left to say it; the agent is off either way
        }
    }

    static String stamp(long ms) {
        SimpleDateFormat f = new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.ROOT);
        f.setTimeZone(TimeZone.getTimeZone("UTC"));
        return f.format(new Date(ms));
    }
}
