// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.stats;

import java.io.File;
import java.lang.instrument.Instrumentation;

/**
 * The Portal stats agent: {@code -javaagent:portal-stats-agent.jar[=options]}, added by Portal Launcher while the
 * player's statistics are on. It counts a player's statistics and advancements on servers, where Minecraft keeps
 * them on the server, by doing what the game's own Statistics screen does. README.md says what it does, in plain
 * words.
 *
 * premain does as little as can be: it starts one thread and returns. It changes no class (no transformer is ever
 * registered), so the game loads exactly as it would without it.
 */
public final class StatsAgent {
    static volatile Instrumentation instrumentation;

    private StatsAgent() {
    }

    public static void premain(String args, Instrumentation inst) {
        try {
            // a second copy of the agent in the same game does nothing
            if (System.getProperty("portal.stats.agent") != null)
                return;
            System.setProperty("portal.stats.agent", "1");
            Options options = Options.parse(args);
            if (options.off)
                return;
            instrumentation = inst;
            // Everything else, even loading the agent's other classes, is done on its own thread, not the game's
            Thread t = new Thread(new Start(inst, options), "Portal stats");
            t.setDaemon(true);
            t.setPriority(Thread.MIN_PRIORITY);
            t.start();
        } catch (Throwable t) {
            // the game starts as if the agent was not there
        }
    }

    /** The agent's thread, which makes the rest of it. Only this small class is loaded before the game goes on. */
    static final class Start implements Runnable {
        private final Instrumentation inst;
        private final Options options;

        Start(Instrumentation inst, Options options) {
            this.inst = inst;
            this.options = options;
        }

        @Override
        public void run() {
            try {
                new Watch(inst, options).run();
            } catch (Throwable t) {
                // nothing of the agent runs, and the game never hears of it
            }
        }
    }

    /** Attached to a running game it does nothing: it is made to be there from the start. */
    public static void agentmain(String args, Instrumentation inst) {
    }

    /**
     * {@code mc=<version>} and {@code loader=<name>}, which the launcher knows and an old game does not say;
     * {@code requests=off}, {@code dir=<folder>}, {@code off}; comma separated. Anything else is passed over.
     */
    static final class Options {
        boolean requests = true;
        boolean off;
        boolean quick; // every time of the schedule 1000 times shorter: for the checks only
        int first; // the seconds after joining at which the server is asked first: for the real-game check only
        boolean time; // how long each task took on the game's thread goes into agent-times.txt: for that check only
        boolean any; // also into a game that is not on the list of those played: for the real-game check, which makes it
        String mc, loader;
        // a failure made on purpose, for the checks only: "game" in the task on the game's thread, "watch" on the
        // agent's own thread once a session is under way
        String fail;
        File dir;

        static Options parse(String args) {
            Options o = new Options();
            if (args == null)
                return o;
            for (String part : args.split(",")) {
                String p = part.trim();
                if (p.equals("off"))
                    o.off = true;
                else if (p.equals("quick"))
                    o.quick = true;
                else if (p.equals("time"))
                    o.time = true;
                else if (p.matches("first=[1-9][0-9]{0,2}"))
                    o.first = Integer.parseInt(p.substring(6));
                else if (p.equals("any"))
                    o.any = true;
                else if (p.startsWith("mc=") && p.length() <= 3 + 32 && p.length() > 3)
                    o.mc = p.substring(3);
                else if (p.startsWith("loader=") && p.length() <= 7 + 32 && p.length() > 7)
                    o.loader = p.substring(7);
                else if (p.equals("fail=game") || p.equals("fail=watch"))
                    o.fail = p.substring(5);
                else if (p.equals("requests=off"))
                    o.requests = false;
                else if (p.startsWith("dir=") && p.length() > 4)
                    o.dir = new File(p.substring(4));
            }
            return o;
        }
    }
}
