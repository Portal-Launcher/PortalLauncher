// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.test;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * A launcher process the test can kill: it listens for the gate, starts the fake game with its output
 * in a file, prints the game's process id and then does nothing until it is killed.
 *
 * Usage: StandIn JAVA AGENT_JAR GAME_DIR OUT_FILE BRIDGE_DIR
 */
public final class StandIn {
    private StandIn() {
    }

    public static void main(String[] args) throws Exception {
        FakeLauncher launcher = new FakeLauncher();
        List<String> command = new ArrayList<String>();
        command.add(args[0]);
        command.add("-Xmx128m");
        command.add("-javaagent:" + args[1] + "=gate=" + launcher.token + ",gatePort=" + launcher.port
                + ",gateTimeout=120,bridgeDir=" + args[4]);
        command.add("-cp");
        command.add(args[2]);
        command.add("net.minecraft.client.main.Main");

        ProcessBuilder builder = new ProcessBuilder(command);
        builder.redirectErrorStream(true);
        builder.redirectOutput(new File(args[3]));
        Process game = builder.start();
        System.out.println("GAMEPID " + game.pid());
        System.out.flush();
        Thread.sleep(Long.MAX_VALUE);
    }
}
