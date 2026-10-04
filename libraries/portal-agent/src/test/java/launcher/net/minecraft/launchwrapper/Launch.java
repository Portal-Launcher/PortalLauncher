// SPDX-License-Identifier: GPL-3.0-only
package net.minecraft.launchwrapper;

public final class Launch {
    private Launch() {
    }

    public static void main(String[] args) throws Exception {
        fakeloader.Runner.run(args);
    }
}
