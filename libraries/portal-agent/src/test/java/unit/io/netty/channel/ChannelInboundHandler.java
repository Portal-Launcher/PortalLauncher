// SPDX-License-Identifier: GPL-3.0-only
package io.netty.channel;

/** Stands in for netty's interface of this name, with some of its events. */
public interface ChannelInboundHandler extends ChannelHandler {
    void channelActive(ChannelHandlerContext ctx) throws Exception;

    void channelRead(ChannelHandlerContext ctx, Object msg) throws Exception;

    void userEventTriggered(ChannelHandlerContext ctx, Object evt) throws Exception;
}
