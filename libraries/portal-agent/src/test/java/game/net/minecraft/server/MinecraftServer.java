package net.minecraft.server;

/** Stands in for the game's class of the same name. */
public abstract class MinecraftServer {
    public static final String NAME = "Server thread";

    public enum Mode { SURVIVAL, CREATIVE }

    public Mode mode() {
        return Mode.CREATIVE;
    }
}
