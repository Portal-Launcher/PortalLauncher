// SPDX-License-Identifier: GPL-3.0-only
package cpw.mods.bootstraplauncher;

public final class BootstrapLauncher {
    private BootstrapLauncher() {
    }

    public static void main(String[] args) throws Exception {
        fakeloader.Runner.run(args);
    }
}
