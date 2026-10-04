// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.lang.instrument.Instrumentation;

/**
 * Entry point of the Portal Launcher agent. Everything here is wrapped so that a failure leaves
 * the JVM exactly as it would be without the agent: no transformer is registered unless the
 * bridge is in place, and nothing is thrown into the launch.
 */
public final class PortalAgent {
    private PortalAgent() {
    }

    public static void premain(String argument, Instrumentation instrumentation) {
        try {
            start(argument, instrumentation);
        } catch (Throwable t) {
            Console.warn("agent not active: " + t);
        }
    }

    private static void start(String argument, Instrumentation instrumentation) throws Exception {
        Console.captureStreams();
        Options options = Options.parse(argument);
        for (String problem : options.problems) {
            Console.warn(problem);
        }
        boolean gateOn = options.gateEnabled();
        if (!gateOn && !options.timeline) {
            return; // nothing to do, so nothing is touched
        }
        if (BridgeInstaller.alreadyInstalled()) {
            Console.warn("another Portal agent is already running in this JVM, this copy stays inactive");
            return;
        }

        // starts reading the JVM start time on its own thread and prints jvm-start from there
        final Timeline timeline = Timeline.start(options.timeline);

        BridgeInstaller.install(instrumentation, options.bridgeDir);

        final Gate gate = gateOn
                ? new Gate(timeline, options.gateToken, options.gatePort, options.gateTimeoutMillis, options.expireExit)
                : null;
        BridgeInstaller.setHooks(new Runnable() {
            @Override
            public void run() {
                if (gate != null) {
                    gate.await();
                }
                // after the gate on purpose: window-create is when creation really starts
                timeline.event(Timeline.WINDOW_CREATE);
            }
        }, new Runnable() {
            @Override
            public void run() {
                timeline.event(Timeline.FIRST_FRAME);
            }
        });

        // Not retransform-capable: the agent never asks for retransformation. The frame hooks and the
        // class name watching are part of the timeline only, the gate needs just the window hook.
        instrumentation.addTransformer(new Transformer(timeline, options.timeline, options.timeline), false);
        if (gate != null) {
            gate.start();
        }
    }
}
