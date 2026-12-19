// SPDX-License-Identifier: GPL-3.0-only
package io.netty.channel;

/** Stands in for netty's interface of this name, with the methods the agent calls on it. */
public interface Channel {
    java.net.SocketAddress localAddress();

    java.net.SocketAddress remoteAddress();

    ChannelFuture close();

    ChannelPipeline pipeline();

    Unsafe unsafe();

    boolean isOpen();

    /** Stands in for netty's inner interface of this name. */
    interface Unsafe {
        void closeForcibly();
    }
}
