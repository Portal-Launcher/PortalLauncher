// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.io.PrintStream;

/**
 * Everything the agent prints. It keeps the original stdout and stderr, because Minecraft
 * wraps System.out in a logger during startup and the launcher needs the marker lines
 * exactly as written.
 */
public final class Console {
    private static final int MAX_WARNINGS = 20;

    private static volatile PrintStream out;
    private static volatile PrintStream err;
    private static int warnings;

    private Console() {
    }

    /** Called once from premain, before the game has a chance to replace System.out. */
    static void captureStreams() {
        out = System.out;
        err = System.err;
    }

    static void line(String text) {
        PrintStream stream = out != null ? out : System.out;
        synchronized (Console.class) {
            stream.print(text + "\n");
            stream.flush();
        }
    }

    /** One warning line on stderr. The agent never throws, it says what went wrong and steps aside. */
    public static void warn(String message) {
        PrintStream stream = err != null ? err : System.err;
        synchronized (Console.class) {
            if (warnings >= MAX_WARNINGS) {
                return;
            }
            warnings++;
            String text = "[portal] warning: " + message.replace('\n', ' ').replace('\r', ' ');
            if (warnings == MAX_WARNINGS) {
                text += " (further warnings are suppressed)";
            }
            stream.print(text + "\n");
            stream.flush();
        }
    }
}
