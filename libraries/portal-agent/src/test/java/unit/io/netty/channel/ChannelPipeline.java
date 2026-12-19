// SPDX-License-Identifier: GPL-3.0-only
package io.netty.channel;

/** Stands in for netty's interface of this name, with the methods the agent calls on it. */
public interface ChannelPipeline {
    ChannelHandler get(String name);

    ChannelPipeline addFirst(String name, ChannelHandler handler);
}
