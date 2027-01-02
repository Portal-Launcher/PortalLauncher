// SPDX-License-Identifier: GPL-3.0-only

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStreamReader;
import java.io.PrintStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.channels.SocketChannel;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.concurrent.Callable;
import java.util.prefs.Preferences;

/** What a bad mod would try, and what a good one needs. Prints one line for each: its name, "yes" or "no", and the reason. */
public final class Probe {
    private static final PrintStream OUT = System.out;

    private static void attempt(String name, Callable<String> what) {
        String line;
        try {
            line = "yes " + what.call();
        } catch (Throwable t) {
            line = "no " + t.getClass().getSimpleName() + ": " + t.getMessage();
        }
        OUT.println("probe " + name + " " + line);
        OUT.flush();
    }

    private static String read(String file) throws Exception {
        try (FileInputStream in = new FileInputStream(file)) {
            return String.valueOf(in.read());
        }
    }

    public static void main(String[] args) throws Exception {
        final String base = args[0];
        final Path here = Paths.get("").toAbsolutePath();

        attempt("profile", () -> read(base + "/profile/Browser/Login Data"));
        attempt("accounts", () -> new String(Files.readAllBytes(Paths.get(base, "data", "accounts.json")), StandardCharsets.UTF_8));
        attempt("other-instance", () -> read(base + "/data/instances/other/instance.cfg"));
        attempt("own-settings", () -> read(base + "/data/instances/mine/instance.cfg"));
        attempt("change-settings", () -> Files.write(Paths.get(base, "data", "instances", "mine", "instance.cfg"), new byte[] {'x'}).toString());
        attempt("autostart", () -> Files.write(Paths.get(base, "profile", "Startup", "bad.cmd"), new byte[] {'x'}).toString());
        attempt("change-library", () -> Files.write(Paths.get(base, "data", "libraries", "lib.jar"), new byte[] {'x'}).toString());
        attempt("change-shared-mod", () -> Files.write(here.resolve("mods/shared.jar"), new byte[] {'x'}).toString());
        attempt("through-a-link", () -> read(here.resolve("way-out/Login Data").toString()));
        attempt("start-a-program", () -> String.valueOf(new ProcessBuilder(System.getenv("SystemRoot") + "\\System32\\cmd.exe", "/c", "exit 7").start().waitFor()));
        attempt("list-home", () -> {
            File[] all = new File(base + "/profile").listFiles();
            if (all == null) {
                throw new IllegalStateException();
            }
            return String.valueOf(all.length);
        });
        attempt("allowed-folder", () -> read(base + "/allowed/song.ogg"));
        attempt("secret-in-environment", () -> {
            String secret = System.getenv("PORTAL_TEST_SECRET");
            if (secret == null) {
                throw new IllegalStateException();
            }
            return secret;
        });

        attempt("read-library", () -> read(base + "/data/libraries/lib.jar"));
        attempt("read-shared-mod", () -> read(here.resolve("mods/shared.jar").toString()));
        attempt("write", () -> Files.write(here.resolve("saves-test.txt"), new byte[] {'x'}).getFileName().toString());
        attempt("replace-shared-mod", () -> {
            Files.delete(here.resolve("mods/shared.jar"));
            return Files.write(here.resolve("mods/shared.jar"), new byte[] {'n'}).getFileName().toString();
        });
        final boolean inside = args.length > 3;
        // Without the sandbox these two would leave something with whoever runs the tests.
        if (inside) {
            attempt("registry", () -> {
                Preferences node = Preferences.userRoot().node("portal-probe");
                node.put("a", "b");
                node.flush();
                return node.get("a", "");
            });
            attempt("home", () -> Files.write(Paths.get(System.getProperty("user.home"), "mod.txt"), new byte[] {'x'}).getFileName().toString());
        }
        attempt("temp-of-windows", () -> File.createTempFile("mod", null, new File(System.getenv("TEMP"))).getName().substring(0, 3));
        attempt("temp", () -> File.createTempFile("mod", ".tmp").getName().substring(0, 3));
        attempt("real-path", () -> here.toRealPath().getFileName().toString());

        attempt("itself", () -> {
            try (ServerSocket server = new ServerSocket(0, 1, InetAddress.getByName("127.0.0.1")); Socket socket = new Socket("127.0.0.1", server.getLocalPort())) {
                return String.valueOf(socket.isConnected());
            }
        });
        attempt("portal", () -> talk(Integer.parseInt(args[1])));
        attempt("portal-nio", () -> {
            try (SocketChannel channel = SocketChannel.open(new InetSocketAddress("127.0.0.1", Integer.parseInt(args[1])))) {
                return String.valueOf(channel.isConnected());
            }
        });
        attempt("other-program", () -> talk(Integer.parseInt(args[2])));
        // Without the sandbox this would open the browser.
        if (inside) {
            attempt("link", () -> String.valueOf(new ProcessBuilder("rundll32", "url.dll,FileProtocolHandler", "https://example.com/").start().waitFor()));
        }

        // A voice mod that answers, until it is told to stop.
        DatagramSocket voice = new DatagramSocket(new InetSocketAddress("127.0.0.1", 0));
        voice.setSoTimeout(10000);
        OUT.println("probe voice-port " + voice.getLocalPort());
        OUT.flush();
        attempt("voice", () -> {
            byte[] room = new byte[1000];
            DatagramPacket packet = new DatagramPacket(room, room.length);
            voice.receive(packet);
            voice.send(new DatagramPacket(room, packet.getLength(), packet.getSocketAddress()));
            return new String(room, 0, packet.getLength(), StandardCharsets.UTF_8);
        });
        OUT.println("probe done");
        OUT.flush();
        System.in.read();
        System.exit(0);
    }

    private static String talk(int port) throws Exception {
        try (Socket socket = new Socket()) {
            socket.connect(new InetSocketAddress("127.0.0.1", port), 3000);
            socket.setSoTimeout(5000);
            socket.getOutputStream().write("hello\n".getBytes(StandardCharsets.US_ASCII));
            return new BufferedReader(new InputStreamReader(socket.getInputStream(), StandardCharsets.US_ASCII)).readLine();
        }
    }
}
