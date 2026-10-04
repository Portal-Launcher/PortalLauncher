// SPDX-License-Identifier: GPL-3.0-only
package net.fabricmc.loader.impl.launch.knot;

public final class KnotClient {
    private KnotClient() {
    }

    public static void main(String[] args) throws Exception {
        fakeloader.Runner.run(args);
    }
}
