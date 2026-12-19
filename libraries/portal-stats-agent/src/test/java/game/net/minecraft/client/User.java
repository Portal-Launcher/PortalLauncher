// SPDX-License-Identifier: GPL-3.0-only
// A stand-in for the class of the same name in Minecraft 26.1, with exactly the members the stats agent looks up
// (name and descriptor as in names.txt), so the agent runs its real lookups against it.
package net.minecraft.client;

import java.util.UUID;

public class User {
    public UUID getProfileId() {
        return UUID.fromString("069a79f4-44e9-4726-a5be-fca90e38aaf5");
    }
}
