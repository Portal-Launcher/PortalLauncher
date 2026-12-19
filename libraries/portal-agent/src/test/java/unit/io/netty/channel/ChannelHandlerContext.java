// SPDX-License-Identifier: GPL-3.0-only
package io.netty.channel;

/** Stands in for netty's interface of this name, with the events the door passes on. */
public interface ChannelHandlerContext {
    ChannelHandlerContext fireChannelActive();

    ChannelHandlerContext fireChannelRead(Object msg);

    ChannelHandlerContext fireUserEventTriggered(Object evt);

    ChannelHandlerContext fireExceptionCaught(Throwable cause);
}
