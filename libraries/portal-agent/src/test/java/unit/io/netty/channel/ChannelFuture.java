// SPDX-License-Identifier: GPL-3.0-only
package io.netty.channel;

/** Stands in for netty's interface of this name, with the methods the agent calls on it. */
public interface ChannelFuture {
    Channel channel();

    boolean awaitUninterruptibly(long timeoutMillis);
}
