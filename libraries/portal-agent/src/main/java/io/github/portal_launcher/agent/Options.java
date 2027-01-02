// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.util.ArrayList;
import java.util.List;

/**
 * The agent argument: key=value pairs separated by commas. Parsing never fails. A bad value
 * is reported in {@link #problems} and replaced by the safe choice (default value, or no gate).
 */
public final class Options {
    public static final long DEFAULT_GATE_TIMEOUT_MILLIS = 600L * 1000L;
    private static final double MAX_GATE_TIMEOUT_SECONDS = 24 * 60 * 60;

    public final boolean timeline;
    public final boolean players;
    public final boolean covers;
    /** One-time token the launcher expects in the hello line, null when the gate is off. */
    public final String gateToken;
    public final int gatePort;
    public final long gateTimeoutMillis;
    /** gateExpire=exit: leave the JVM when the gate times out instead of continuing. */
    public final boolean expireExit;
    /** Where the bootstrap bridge jar is written, null for java.io.tmpdir. */
    public final String bridgeDir;
    /** File the frame meter writes to, null when the meter is off. */
    public final String framesFile;
    /**
     * Token and port of the launcher's side of {@link World}, null and 0 when worlds cannot be opened for friends.
     * The launcher passes the token in a file that only its user can read (worldKey), never on the command line,
     * where any program could read it; the token itself is for the tests.
     */
    public final String worldToken;
    /** The file the token is in, read and deleted by {@link World}; null when the token was given or there is none. */
    public final String worldKey;
    public final int worldPort;
    /** The game runs in the launcher's sandbox: the name of the pipes to the launcher, null outside of one. */
    public final String way;
    /** Mods may start other programs in there. */
    public final boolean helpers;
    public final List<String> problems;

    private Options(boolean timeline, boolean players, boolean covers, String gateToken, int gatePort, long gateTimeoutMillis, boolean expireExit,
                    String bridgeDir, String framesFile, String worldToken, String worldKey, int worldPort, String way, boolean helpers, List<String> problems) {
        this.way = way;
        this.helpers = helpers;
        this.timeline = timeline;
        this.players = players;
        this.covers = covers;
        this.gateToken = gateToken;
        this.gatePort = gatePort;
        this.gateTimeoutMillis = gateTimeoutMillis;
        this.expireExit = expireExit;
        this.bridgeDir = bridgeDir;
        this.framesFile = framesFile;
        this.worldToken = worldToken;
        this.worldKey = worldKey;
        this.worldPort = worldPort;
        this.problems = problems;
    }

    public boolean gateEnabled() {
        return gateToken != null;
    }

    public static Options parse(String argument) {
        List<String> problems = new ArrayList<String>();
        boolean timeline = true;
        boolean players = false;
        boolean covers = false;
        String token = null;
        int port = 0;
        long timeoutMillis = DEFAULT_GATE_TIMEOUT_MILLIS;
        boolean expireExit = false;
        String bridgeDir = null;
        String framesFile = null;
        String worldToken = null;
        String worldKey = null;
        int worldPort = 0;
        String way = null;
        boolean helpers = false;

        if (argument != null) {
            for (String part : argument.split(",")) {
                String pair = part.trim();
                if (pair.isEmpty()) {
                    continue;
                }
                int eq = pair.indexOf('=');
                if (eq <= 0) {
                    problems.add("ignored option '" + pair + "', expected key=value");
                    continue;
                }
                String key = pair.substring(0, eq).trim();
                String value = pair.substring(eq + 1).trim();

                if (key.equals("timeline")) {
                    if (value.equals("off")) {
                        timeline = false;
                    } else if (value.equals("on")) {
                        timeline = true;
                    } else {
                        problems.add("timeline must be on or off, got '" + value + "'");
                    }
                } else if (key.equals("players")) {
                    if (value.equals("on")) players = true;
                    else if (value.equals("off")) players = false;
                    else problems.add("players must be on or off");
                } else if (key.equals("covers")) {
                    if (value.equals("on")) covers = true;
                    else if (value.equals("off")) covers = false;
                    else problems.add("covers must be on or off");
                } else if (key.equals("gate")) {
                    token = value;
                } else if (key.equals("gatePort")) {
                    port = parsePort(key, value, problems);
                } else if (key.equals("world")) {
                    worldToken = value;
                } else if (key.equals("worldKey")) {
                    worldKey = value.isEmpty() ? null : value;
                } else if (key.equals("worldPort")) {
                    worldPort = parsePort(key, value, problems);
                } else if (key.equals("way")) {
                    way = value.isEmpty() ? null : value;
                } else if (key.equals("helpers")) {
                    helpers = value.equals("on");
                } else if (key.equals("gateTimeout")) {
                    timeoutMillis = parseTimeout(value, problems);
                } else if (key.equals("gateExpire")) {
                    if (value.equals("exit")) {
                        expireExit = true;
                    } else if (value.equals("continue")) {
                        expireExit = false;
                    } else {
                        problems.add("gateExpire must be continue or exit, got '" + value + "'");
                    }
                } else if (key.equals("bridgeDir")) {
                    bridgeDir = value.isEmpty() ? null : value;
                } else if (key.equals("frames")) {
                    if (value.isEmpty()) {
                        problems.add("frames needs a file path, the frame meter stays off");
                    } else {
                        framesFile = value;
                    }
                } else {
                    problems.add("ignored unknown option '" + key + "'");
                }
            }
        }

        if (token != null) {
            if (!validToken(token)) {
                problems.add("gate ignored: the token must be non-empty without spaces");
                token = null;
            } else if (port <= 0) {
                problems.add("gate ignored: gatePort is missing or invalid");
                token = null;
            }
        }
        if (worldToken != null && (!validToken(worldToken) || worldPort <= 0)) {
            problems.add("world ignored: it needs a token without spaces and worldPort");
            worldToken = null;
        }
        if (worldKey != null && (worldToken != null || worldPort <= 0)) {
            problems.add("worldKey ignored: it needs worldPort, and no world token beside it");
            worldKey = null;
        }
        return new Options(timeline, players, covers, token, port, timeoutMillis, expireExit, bridgeDir, framesFile, worldToken, worldKey, worldPort, way, helpers, problems);
    }

    private static boolean validToken(String token) {
        if (token.isEmpty()) {
            return false;
        }
        for (int i = 0; i < token.length(); i++) {
            char c = token.charAt(i);
            if (c <= ' ' || c == 127) {
                return false;
            }
        }
        return true;
    }

    private static int parsePort(String key, String value, List<String> problems) {
        try {
            int port = Integer.parseInt(value);
            if (port >= 1 && port <= 65535) {
                return port;
            }
        } catch (NumberFormatException e) {
            // reported below
        }
        problems.add(key + " must be 1 to 65535, got '" + value + "'");
        return 0;
    }

    private static long parseTimeout(String value, List<String> problems) {
        try {
            double seconds = Double.parseDouble(value);
            if (seconds >= 0 && seconds <= MAX_GATE_TIMEOUT_SECONDS) {
                return (long) (seconds * 1000.0);
            }
        } catch (NumberFormatException e) {
            // reported below
        }
        problems.add("gateTimeout must be 0 to 86400 seconds, got '" + value + "', using 600");
        return DEFAULT_GATE_TIMEOUT_MILLIS;
    }
}
