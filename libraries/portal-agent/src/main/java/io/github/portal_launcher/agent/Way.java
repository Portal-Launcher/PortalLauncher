// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.EOFException;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.Charset;
import java.util.HashMap;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

/**
 * The game's end of the launcher's BoxWay. In the sandbox nothing on 127.0.0.1 outside of the game can be reached, so what the
 * game and Portal have to say to each other goes through two pipes, many connections in one.
 *
 * A frame is its kind (one byte), the number of the line it is about (four) and the length of the rest (four). The lines the
 * game begins have odd numbers, the launcher's even ones.
 */
final class Way {
    private static final Charset UTF8 = Charset.forName("UTF-8");
    private static final int PIECE = 32 * 1024;
    private static final int WINDOW = 512 * 1024;
    private static final int LONGEST_FRAME = 128 * 1024;
    private static final long ANSWER_MS = 4000;
    private static final byte[] END = new byte[0];

    /** What the launcher asks. */
    interface Heard {
        void heard(String[] words);
    }

    private final FileOutputStream out;
    private final DataInputStream in;
    private final Heard heard;
    private final AtomicInteger next = new AtomicInteger(1);
    private final Map<Integer, Line> lines = new ConcurrentHashMap<Integer, Line>();
    private final Map<Integer, DatagramSocket> voices = new ConcurrentHashMap<Integer, DatagramSocket>();
    private final Map<Integer, DatagramSocket> ears = new ConcurrentHashMap<Integer, DatagramSocket>();
    /** Ports of this class, which are never sent through it again. */
    private final Set<Integer> own = java.util.Collections.newSetFromMap(new ConcurrentHashMap<Integer, Boolean>());
    private volatile World world;
    private volatile boolean over;

    private Way(String name, Heard heard) throws IOException {
        this.heard = heard;
        String path = "\\\\.\\pipe\\" + name;
        out = new FileOutputStream(path + ".out");
        InputStream from = new FileInputStream(path + ".in");
        in = new DataInputStream(new java.io.BufferedInputStream(from, 64 * 1024));
    }

    static Way open(String name, Heard heard) throws IOException {
        final Way way = new Way(name, heard);
        way.send('H', 0, new byte[] {1});
        thread("portal-way", new Runnable() {
            @Override
            public void run() {
                way.read();
            }
        });
        return way;
    }

    void setWorld(World world) {
        this.world = world;
    }

    private static void thread(String name, Runnable work) {
        Thread thread = new Thread(work, name);
        thread.setDaemon(true);
        thread.start();
    }

    private static InetAddress here(int last) throws IOException {
        return InetAddress.getByAddress(new byte[] {127, 0, 0, (byte) last});
    }

    private static byte[] ofPort(int port) {
        return new byte[] {(byte) (port >> 8), (byte) port};
    }

    private static int portIn(byte[] rest) {
        return rest.length < 2 ? 0 : (rest[0] & 0xFF) << 8 | (rest[1] & 0xFF);
    }

    /** One write for a whole frame, and only one at a time. */
    private synchronized void send(char kind, int line, byte[] rest) {
        if (over) {
            return;
        }
        byte[] frame = new byte[9 + rest.length];
        frame[0] = (byte) kind;
        for (int i = 0; i < 4; i++) {
            frame[1 + i] = (byte) (line >>> (24 - 8 * i));
            frame[5 + i] = (byte) (rest.length >>> (24 - 8 * i));
        }
        System.arraycopy(rest, 0, frame, 9, rest.length);
        try {
            out.write(frame);
        } catch (IOException e) {
            over = true;
        }
    }

    void say(String... words) {
        StringBuilder text = new StringBuilder();
        for (String word : words) {
            if (text.length() > 0) {
                text.append('\0');
            }
            text.append(word == null ? "" : word.replace('\0', ' '));
        }
        byte[] bytes = text.toString().getBytes(UTF8);
        if (bytes.length <= LONGEST_FRAME) {
            send('T', 0, bytes);
        }
    }

    private void read() {
        try {
            for (;;) {
                char kind = (char) in.readUnsignedByte();
                int number = in.readInt();
                int size = in.readInt();
                if (size < 0 || size > LONGEST_FRAME) {
                    throw new IOException("a frame of " + size);
                }
                byte[] rest = new byte[size];
                in.readFully(rest);
                frame(kind, number, rest);
            }
        } catch (EOFException gone) {
            // the launcher was closed; the game goes on without it
        } catch (IOException gone) {
            // the same, as Windows says it
        } finally {
            over = true;
            for (Line line : lines.values()) {
                line.answer(false);
                line.end();
            }
        }
    }

    private void frame(char kind, int number, byte[] rest) {
        final Line line = lines.get(number);
        switch (kind) {
            case 'O':
                guest(number, portIn(rest));
                break;
            case 'Y':
                if (line != null) {
                    line.answer(true);
                }
                break;
            case 'L':
                if (line != null) {
                    line.itsOwn = true;
                    line.answer(false);
                }
                break;
            case 'N':
            case 'X':
                if (line != null) {
                    line.answer(false);
                    line.finish();
                }
                DatagramSocket voice = voices.remove(number);
                if (voice != null) {
                    voice.close();
                }
                break;
            case 'D':
                if (line != null) {
                    line.toSocket.add(rest);
                }
                break;
            case 'A':
                if (line != null && rest.length == 4) {
                    line.taken((rest[0] & 0xFF) << 24 | (rest[1] & 0xFF) << 16 | (rest[2] & 0xFF) << 8 | (rest[3] & 0xFF));
                }
                break;
            case 'T':
                heard.heard(new String(rest, UTF8).split("\0", -1));
                break;
            case 'U':
                voice(number, portIn(rest));
                break;
            case 'P':
                packet(number, rest);
                break;
            case 'E':
                ear(portIn(rest));
                break;
            default:
                break;
        }
    }

    // ---- the game goes out

    /**
     * Where to connect to instead of this port of this PC: a port in here that leads there. Null when the port is in here
     * itself. Throws when the launcher does not let the game go there.
     */
    InetSocketAddress reach(int port) throws IOException {
        if (own.contains(port)) {
            return null;
        }
        final int number = next.getAndAdd(2);
        final Line line = new Line(number);
        lines.put(number, line);
        send('O', number, ofPort(port));
        boolean yes = !over && line.waitFor(ANSWER_MS);
        if (!yes) {
            lines.remove(number);
            send('X', number, END);
            if (line.itsOwn || over) {
                return null;
            }
            throw new java.net.ConnectException("Portal's sandbox keeps the game from port " + port + " of this PC");
        }
        final ServerSocket door = new ServerSocket(0, 1, here(1));
        door.setSoTimeout(10000);
        final int at = door.getLocalPort();
        own.add(at);
        thread("portal-way-" + port, new Runnable() {
            @Override
            public void run() {
                try {
                    Socket socket = door.accept();
                    line.run(socket);
                } catch (IOException nobodyCame) {
                    line.end();
                } finally {
                    own.remove(at);
                    closeQuietly(door);
                }
            }
        });
        return new InetSocketAddress(here(1), at);
    }

    // ---- a friend comes in

    private void guest(final int number, final int port) {
        final Line line = new Line(number);
        lines.put(number, line);
        thread("portal-guest", new Runnable() {
            @Override
            public void run() {
                Socket socket = new Socket();
                int from = 0;
                try {
                    socket.bind(new InetSocketAddress(here(1), 0));
                    from = socket.getLocalPort();
                    World at = world;
                    if (at == null || !at.expect(from, port)) {
                        throw new IOException("no world");
                    }
                    own.add(port);
                    socket.connect(new InetSocketAddress(here(1), port), 3000);
                    send('Y', number, END);
                    line.run(socket);
                } catch (IOException e) {
                    send('N', number, END);
                    lines.remove(number);
                    closeQuietly(socket);
                }
            }
        });
    }

    private static void closeQuietly(java.io.Closeable what) {
        try {
            what.close();
        } catch (IOException e) {
            // it is closed
        }
    }

    private final class Line {
        final int number;
        final LinkedBlockingQueue<byte[]> toSocket = new LinkedBlockingQueue<byte[]>();
        private final CountDownLatch answered = new CountDownLatch(1);
        private volatile boolean yes;
        volatile boolean itsOwn;
        private volatile Socket socket;
        private int sent;
        private boolean ended;

        Line(int number) {
            this.number = number;
        }

        void answer(boolean how) {
            if (answered.getCount() > 0) {
                yes = how;
                answered.countDown();
            }
        }

        boolean waitFor(long millis) {
            try {
                return answered.await(millis, TimeUnit.MILLISECONDS) && yes;
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                return false;
            }
        }

        synchronized void taken(int size) {
            sent -= size;
            notifyAll();
        }

        private synchronized boolean room(int size) {
            while (!ended && sent >= WINDOW) {
                try {
                    wait();
                } catch (InterruptedException e) {
                    return false;
                }
            }
            sent += size;
            return !ended;
        }

        /** What came still goes to the socket, then it is closed. */
        void finish() {
            toSocket.add(END);
        }

        void end() {
            synchronized (this) {
                ended = true;
                notifyAll();
            }
            lines.remove(number);
            toSocket.add(END);
            Socket open = socket;
            if (open != null) {
                closeQuietly(open);
            }
        }

        void run(final Socket with) throws IOException {
            socket = with;
            with.setTcpNoDelay(true);
            thread("portal-way-in", new Runnable() {
                @Override
                public void run() {
                    write(with);
                }
            });
            InputStream from = with.getInputStream();
            byte[] room = new byte[PIECE];
            try {
                int size;
                while ((size = from.read(room)) >= 0 && room(size)) {
                    send('D', number, java.util.Arrays.copyOf(room, size));
                }
            } catch (IOException gone) {
                // either side may close it at any time
            }
            send('X', number, END);
            end();
        }

        private void write(Socket with) {
            try {
                OutputStream to = with.getOutputStream();
                for (;;) {
                    byte[] piece = toSocket.take();
                    if (piece.length == 0) {
                        break;
                    }
                    to.write(piece);
                    int size = piece.length;
                    send('A', number, new byte[] {(byte) (size >> 24), (byte) (size >> 16), (byte) (size >> 8), (byte) size});
                }
            } catch (IOException gone) {
                // as above
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
            end();
        }
    }

    // ---- voice

    /** A friend who speaks to a port in here. From another address of this PC, so Portal can tell it from the mod's own ports. */
    private void voice(final int number, final int port) {
        try {
            final DatagramSocket socket = new DatagramSocket(new InetSocketAddress(here(2), 0));
            socket.connect(new InetSocketAddress(here(1), port));
            voices.put(number, socket);
            thread("portal-voice", new Runnable() {
                @Override
                public void run() {
                    byte[] room = new byte[16 * 1024];
                    try {
                        while (!over) {
                            DatagramPacket packet = new DatagramPacket(room, room.length);
                            try {
                                socket.receive(packet);
                            } catch (java.net.PortUnreachableException notYet) {
                                continue;
                            }
                            send('P', number, java.util.Arrays.copyOf(room, packet.getLength()));
                        }
                    } catch (IOException closed) {
                        // the friend is gone
                    }
                    voices.remove(number);
                    socket.close();
                }
            });
        } catch (IOException e) {
            Console.warn("voice cannot reach port " + port + ": " + e);
        }
    }

    private void packet(int number, byte[] bytes) {
        DatagramSocket socket = voices.get(number);
        if (socket != null) {
            try {
                socket.send(new DatagramPacket(bytes, bytes.length));
            } catch (IOException e) {
                // voice is allowed to lose some
            }
            return;
        }
        Ear ear = speakers.get(number);
        if (ear != null) {
            ear.back(number, bytes);
        }
    }

    private final Map<Integer, Ear> speakers = new ConcurrentHashMap<Integer, Ear>();

    /** The port the mod speaks to when it plays in a friend's world. */
    private final class Ear {
        final DatagramSocket socket;
        final int port;
        final Map<Integer, Integer> numbers = new HashMap<Integer, Integer>();
        final Map<Integer, Integer> sources = new ConcurrentHashMap<Integer, Integer>();

        Ear(DatagramSocket socket, int port) {
            this.socket = socket;
            this.port = port;
        }

        void listen() {
            byte[] room = new byte[16 * 1024];
            try {
                while (!over) {
                    DatagramPacket packet = new DatagramPacket(room, room.length);
                    socket.receive(packet);
                    int from = packet.getPort();
                    Integer number = numbers.get(from);
                    if (number == null) {
                        if (numbers.size() >= 16) {
                            continue;
                        }
                        number = next.getAndAdd(2);
                        numbers.put(from, number);
                        sources.put(number, from);
                        speakers.put(number, this);
                    }
                    ByteArrayOutputStream with = new ByteArrayOutputStream(packet.getLength() + 2);
                    with.write(ofPort(port), 0, 2);
                    with.write(room, 0, packet.getLength());
                    send('P', number, with.toByteArray());
                }
            } catch (IOException closed) {
                // the launcher is gone
            }
            socket.close();
        }

        void back(int number, byte[] bytes) {
            Integer to = sources.get(number);
            try {
                if (to != null) {
                    socket.send(new DatagramPacket(bytes, bytes.length, here(1), to));
                }
            } catch (IOException e) {
                // as above
            }
        }
    }

    private void ear(int port) {
        if (port == 0 || ears.containsKey(port) || ears.size() >= 8) {
            return;
        }
        try {
            DatagramSocket socket = new DatagramSocket(new InetSocketAddress(here(1), port));
            ears.put(port, socket);
            final Ear ear = new Ear(socket, port);
            thread("portal-ear", new Runnable() {
                @Override
                public void run() {
                    ear.listen();
                }
            });
        } catch (IOException e) {
            Console.warn("voice port " + port + " is taken: " + e);
        }
    }
}
