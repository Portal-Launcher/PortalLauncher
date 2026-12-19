// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.stats;

import java.net.Inet4Address;
import java.net.Inet6Address;
import java.net.InetAddress;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.Locale;

/**
 * Which server a connection is: the id its file is kept under, and the host name, when there may be one.
 *
 * The id is a hash of the address the player connected to, as they wrote it (name and port, lower case), so the same
 * server always lands in the same file and the file name says nothing about the server. A host name is kept only for
 * a public server: a name (not an address), not localhost or a local network name, and only when the game's
 * connection really goes to a public address. Nothing is looked up for that: the address is the one the game's own
 * connection is open to.
 */
final class Place {
    static final int DEFAULT_PORT = 25565;

    final String id;
    final String host; // null unless public

    private Place(String id, String host) {
        this.id = id;
        this.host = host;
    }

    /**
     * The place of a server connection, or null when the agent keeps nothing for it: no address, or a connection to
     * this PC (a Portal friend's world comes in through 127.0.0.1 on a port that is new every time, and the world's
     * own files are the host's to read).
     */
    static Place server(String typed, InetAddress remote) {
        if (typed == null || remote == null || remote.isLoopbackAddress() || remote.isAnyLocalAddress())
            return null;
        String key = normal(typed);
        if (key == null)
            return null;
        String name = key.substring(0, key.lastIndexOf(':'));
        String host = isPublicName(name) && isPublicAddress(remote) ? name : null;
        return new Place(hash("server " + key), host);
    }

    /** A Realm, by the id Realms gives it. */
    static Place realm(long realmId) {
        return new Place(hash("realms " + realmId), null);
    }

    /** "Play.Example.com." becomes "play.example.com:25565"; "[::1]:25566" stays "[::1]:25566". Null if not an address. */
    static String normal(String typed) {
        String s = typed.trim().toLowerCase(Locale.ROOT);
        if (s.isEmpty() || s.length() > 255)
            return null;
        String host = s;
        String port = null;
        if (s.startsWith("[")) {
            int end = s.indexOf(']');
            if (end < 0)
                return null;
            host = s.substring(0, end + 1);
            String rest = s.substring(end + 1);
            if (rest.startsWith(":"))
                port = rest.substring(1);
            else if (!rest.isEmpty())
                return null;
        } else {
            int colon = s.lastIndexOf(':');
            if (colon >= 0 && s.indexOf(':') == colon) {
                host = s.substring(0, colon);
                port = s.substring(colon + 1);
            } else if (colon >= 0) {
                host = "[" + s + "]"; // a bare IPv6 address
            }
        }
        while (host.endsWith("."))
            host = host.substring(0, host.length() - 1);
        if (host.isEmpty())
            return null;
        int p = DEFAULT_PORT;
        if (port != null && !port.isEmpty()) {
            try {
                p = Integer.parseInt(port);
            } catch (NumberFormatException e) {
                return null;
            }
            if (p < 1 || p > 65535)
                return null;
        }
        return host + ":" + p;
    }

    /** A name of the public internet: letters, digits, dashes and dots, with a dot, not an address, not a local name. */
    static boolean isPublicName(String name) {
        if (name.length() > 253 || name.indexOf('.') <= 0 || name.endsWith(".") || name.startsWith("["))
            return false;
        boolean letter = false;
        for (int i = 0; i < name.length(); i++) {
            char c = name.charAt(i);
            if (c >= 'a' && c <= 'z')
                letter = true;
            else if (!(c >= '0' && c <= '9') && c != '-' && c != '.')
                return false;
        }
        String last = name.substring(name.lastIndexOf('.') + 1);
        if (!letter || last.isEmpty() || Character.isDigit(last.charAt(0)))
            return false; // 1.2.3.4 is an address, and a top-level domain never starts with a digit
        String[] local = { "localhost", "local", "lan", "home", "internal", "localdomain", "intranet", "corp", "home.arpa",
            "test", "invalid", "example", "onion" };
        for (String l : local) {
            if (name.equals(l) || name.endsWith("." + l))
                return false;
        }
        return !name.equals("localhost");
    }

    /** Not this PC, not a private, shared or link-local network, not a documentation or multicast range. */
    static boolean isPublicAddress(InetAddress a) {
        if (a.isLoopbackAddress() || a.isAnyLocalAddress() || a.isLinkLocalAddress() || a.isSiteLocalAddress() || a.isMulticastAddress())
            return false;
        byte[] b = a.getAddress();
        if (a instanceof Inet4Address) {
            int x = b[0] & 0xff, y = b[1] & 0xff;
            if (x == 0 || x >= 224)
                return false;
            if (x == 100 && y >= 64 && y < 128) // carrier-grade NAT
                return false;
            if (x == 192 && y == 0 && (b[2] & 0xff) == 2 || x == 198 && (y == 18 || y == 19) || x == 198 && y == 51
                || x == 203 && y == 0 && (b[2] & 0xff) == 113)
                return false;
            return true;
        }
        if (a instanceof Inet6Address) {
            if ((b[0] & 0xfe) == 0xfc) // unique local
                return false;
            if ((b[0] & 0xff) == 0x20 && (b[1] & 0xff) == 0x01 && (b[2] & 0xff) == 0x0d && (b[3] & 0xff) == 0xb8) // documentation
                return false;
            boolean mapped = true; // ::ffff:a.b.c.d
            for (int i = 0; i < 10; i++)
                mapped &= b[i] == 0;
            if (mapped && (b[10] & 0xff) == 0xff && (b[11] & 0xff) == 0xff) {
                try {
                    return isPublicAddress(InetAddress.getByAddress(new byte[] { b[12], b[13], b[14], b[15] }));
                } catch (Exception e) {
                    return false;
                }
            }
            return true;
        }
        return false;
    }

    /** 24 hex digits of SHA-256: the same input always, nothing of it readable back. */
    static String hash(String s) {
        try {
            byte[] d = MessageDigest.getInstance("SHA-256").digest(s.getBytes(StandardCharsets.UTF_8));
            StringBuilder out = new StringBuilder(24);
            for (int i = 0; i < 12; i++)
                out.append(Character.forDigit((d[i] >> 4) & 15, 16)).append(Character.forDigit(d[i] & 15, 16));
            return out.toString();
        } catch (Exception e) {
            throw new IllegalStateException(e);
        }
    }
}
