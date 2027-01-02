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
        boolean framesOn = options.framesFile != null;
        boolean worldOn = options.worldToken != null || options.worldKey != null;
        if (!gateOn && !options.timeline && !framesOn && !options.players && !options.covers && !worldOn && options.way == null) return;
        if (BridgeInstaller.alreadyInstalled()) {
            Console.warn("another Portal agent is already running in this JVM, this copy stays inactive");
            return;
        }

        // starts reading the JVM start time on its own thread and prints jvm-start from there
        final Timeline timeline = Timeline.start(options.timeline);

        BridgeInstaller.install(instrumentation, options.bridgeDir);

        final Box box = options.way != null ? Box.enter(options.way, options.helpers, instrumentation) : null;

        // opened before anything is hooked: when the file is not writable the meter is simply not there
        final FrameMeter meter = framesOn ? FrameMeter.open(options.framesFile, timeline) : null;

        final Players players = new Players(instrumentation);
        final SessionCover cover = options.covers ? new SessionCover(instrumentation,
                java.nio.file.Paths.get(System.getProperty("user.dir"), ".portal", "last-session.png")) : null;
        final Gate gate = gateOn
                ? new Gate(timeline, options.gateToken, options.gatePort, options.gateTimeoutMillis, options.expireExit)
                : null;
        final World world = worldOn ? new World(options.worldToken, options.worldKey, options.worldPort) : null;
        if (world != null) {
            if (box != null) {
                box.way().setWorld(world);
            }
            World.readWith(instrumentation);
            // the world is driven from the reading of the window's events, which the Vulkan backend does too
            BridgeInstaller.setWorldHooks(world::made, world::bind, world::bound, world::announcer, world::frame);
        }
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
        }, new Runnable() {
            @Override
            public void run() {
                if (meter != null) meter.run();
                if (options.players) players.run();
                if (cover != null) cover.run();
            }
        });

        // Not retransform-capable: the agent never asks for retransformation. The class name watching
        // is part of the timeline and of the meter, which notes when the title screen came; player detection and the meter use the frame hook, the world the poll hook.
        instrumentation.addTransformer(new Transformer(timeline, options.timeline || meter != null,
                options.timeline || meter != null || options.players || options.covers, worldOn), false);
        if (gate != null) {
            gate.start();
        }
        if (meter != null) {
            meter.start();
        }
        if (world != null) {
            world.start();
        }
    }
}
