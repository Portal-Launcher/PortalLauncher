// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.test;

import java.io.BufferedReader;
import java.io.Closeable;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;
import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;

/**
 * The launcher's half of the gate protocol, as a test double: listens on 127.0.0.1, remembers what
 * the agent says and sends go or abort when told to.
 */
final class FakeLauncher implements Closeable {
    final String token;
    final int port;
    final List<String> received = new CopyOnWriteArrayList<String>();

    private final ServerSocket server;
    private volatile Socket client;
    private volatile boolean closed;

    FakeLauncher() throws IOException {
        byte[] random = new byte[8];
        new SecureRandom().nextBytes(random);
        StringBuilder hex = new StringBuilder();
        for (byte b : random) {
            hex.append(String.format("%02x", b));
        }
        token = hex.toString();
        server = new ServerSocket(0, 5, InetAddress.getByAddress(new byte[] {127, 0, 0, 1}));
        port = server.getLocalPort();

        Thread accept = new Thread("fake-launcher") {
            @Override
            public void run() {
                try {
                    Socket socket = server.accept();
                    client = socket;
                    BufferedReader in = new BufferedReader(new InputStreamReader(socket.getInputStream(), StandardCharsets.ISO_8859_1));
                    String line;
                    while ((line = in.readLine()) != null) {
                        received.add(line);
                    }
                    received.add("<eof>");
                } catch (IOException e) {
                    if (!closed) {
                        received.add("<error " + e.getMessage() + ">");
                    }
                }
            }
        };
        accept.setDaemon(true);
        accept.start();
    }

    boolean awaitMessage(String prefix, long millis) throws InterruptedException {
        long deadline = System.currentTimeMillis() + millis;
        while (System.currentTimeMillis() < deadline) {
            for (String line : received) {
                if (line.startsWith(prefix)) {
                    return true;
                }
            }
            Thread.sleep(20);
        }
        return false;
    }

    boolean awaitHello(long millis) throws InterruptedException {
        return awaitMessage("hello " + token, millis);
    }

    void send(String line) throws IOException {
        Socket socket = client;
        if (socket == null) {
            throw new IOException("the agent has not connected");
        }
        OutputStream out = socket.getOutputStream();
        out.write((line + "\n").getBytes(StandardCharsets.ISO_8859_1));
        out.flush();
    }

    @Override
    public void close() {
        closed = true;
        try {
            server.close();
        } catch (IOException e) {
            // test is over
        }
        Socket socket = client;
        if (socket != null) {
            try {
                socket.close();
            } catch (IOException e) {
                // test is over
            }
        }
    }
}
