// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.stats;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Map;

/**
 * The names one Minecraft version runs with, read from the table tools/mappings.py writes (names.txt in the jar).
 *
 * A class or member has up to four runtime names: obfuscated (vanilla before 26.1), intermediary (Fabric and Quilt),
 * Mojang's own and SRG (Forge). Which ones the running game uses is found out by {@link Game}, by looking at what is
 * loaded; this class only says what the names are. A version that is not in the table has no names at all, and the
 * agent then does nothing.
 */
final class Names {
    static final int OBF = 0, INTERMEDIARY = 1, SRG = 2, MOJANG = 3;

    /** A method, field or constructor, in Mojang's terms. */
    static final class Member {
        final String key;
        final char kind; // m method, s static method, f field, g static field, i constructor
        final String owner, name, desc;
        final String[] names; // obf, intermediary, srg; null where there is none

        Member(String key, char kind, String owner, String name, String desc, String[] names) {
            this.key = key;
            this.kind = kind;
            this.owner = owner;
            this.name = name;
            this.desc = desc;
            this.names = names;
        }

        String name(int naming) {
            return naming == MOJANG ? name : names[naming];
        }
    }

    final String version;
    private final Map<String, String[]> classes;
    private final Map<String, Member> members;

    private Names(String version, Map<String, String[]> classes, Map<String, Member> members) {
        this.version = version;
        this.classes = classes;
        this.members = members;
    }

    /** The names of {@code version}, or null when the table does not have it. */
    static Names read(InputStream in, String version) throws IOException {
        if (in == null || version == null)
            return null;
        BufferedReader r = new BufferedReader(new InputStreamReader(in, StandardCharsets.UTF_8), 16384);
        try {
            Map<Integer, String[]> defs = new HashMap<>();
            Map<String, String[]> last = new HashMap<>();
            Map<String, String[]> classes = null;
            Map<String, Member> members = null;
            String current = null;
            for (String line; (line = r.readLine()) != null;) {
                if (line.isEmpty() || line.charAt(0) == '#')
                    continue;
                String[] p = line.split(" ");
                char first = line.charAt(0);
                if (first == 'k' && p.length == 7) {
                    defs.put(Integer.valueOf(p[1]), p);
                } else if (first == 'v' && p.length == 2) {
                    if (classes != null)
                        break; // the wanted version is over
                    current = p[1];
                    if (current.equals(version)) {
                        classes = new HashMap<>();
                        members = new HashMap<>();
                    }
                } else if (first == 'c' && p.length == 5) {
                    String[] names = carry(last, "c " + p[1], p, 2);
                    if (classes != null)
                        classes.put(p[1], names);
                } else if (first >= '0' && first <= '9' && p.length == 4) {
                    String[] names = carry(last, p[0], p, 1);
                    String[] def = defs.get(Integer.valueOf(p[0]));
                    if (members != null && def != null)
                        members.put(def[3], new Member(def[3], def[2].charAt(0), def[4], def[5], def[6], names));
                }
                // anything else is a line a newer table may have; it is passed over
            }
            return classes == null ? null : new Names(version, classes, members);
        } finally {
            r.close();
        }
    }

    /** The three names of a line, with "=" taken from the last version that listed the same thing. */
    private static String[] carry(Map<String, String[]> last, String slot, String[] p, int from) {
        String[] before = last.get(slot);
        String[] out = new String[3];
        for (int i = 0; i < 3; i++) {
            String v = p[from + i];
            if (v.equals("="))
                v = before == null ? null : before[i];
            else if (v.equals("-"))
                v = null;
            out[i] = v;
        }
        last.put(slot, out);
        return out;
    }

    boolean has(String key) {
        return members.containsKey(key);
    }

    Member member(String key) {
        return members.get(key);
    }

    /** Whether the version has this class (in Mojang's internal name). */
    boolean knows(String mojang) {
        return classes.containsKey(mojang);
    }

    /** The internal name a class runs as in a naming, or null when there is none. */
    String className(String mojang, int naming) {
        String[] n = classes.get(mojang);
        if (n == null)
            return null;
        return naming == MOJANG ? mojang : n[naming];
    }

    /** A Mojang descriptor in the class names of a naming, or null when one of its classes has no name there. */
    String descriptor(String desc, int naming) {
        StringBuilder out = new StringBuilder(desc.length() + 16);
        int i = 0;
        while (i < desc.length()) {
            char c = desc.charAt(i);
            if (c != 'L') {
                out.append(c);
                i++;
                continue;
            }
            int end = desc.indexOf(';', i);
            if (end < 0)
                return null;
            String cls = desc.substring(i + 1, end);
            String to = knows(cls) ? className(cls, naming) : cls;
            if (to == null)
                return null;
            out.append('L').append(to).append(';');
            i = end + 1;
        }
        return out.toString();
    }
}
