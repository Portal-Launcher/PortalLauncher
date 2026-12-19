// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.stats;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

/**
 * What one server's file says: {v: 1, kind, uuid, host, at, stats, advancements}.
 *
 * {@code stats} is in the shape Minecraft writes for a world ({"minecraft:mined": {"minecraft:stone": 12}}), every
 * category, modded ones too. The game names a statistic "minecraft.mined:minecraft.stone" (the two ids with their
 * colon written as a dot), which is turned back into the two ids here. {@code advancements} is {id: doneAtMs} for the
 * advancements that are done, recipes left out, the newest {@link #ADVANCEMENTS_AT_MOST}.
 */
final class Record {
    static final int STATS_AT_MOST = 20000;
    static final int ADVANCEMENTS_AT_MOST = 2000;
    /** The launcher reads nothing larger (PlayStats, kStatsFileAtMost). */
    static final int BYTES_AT_MOST = 500 * 1024;

    final String kind, uuid, host;
    final long at;
    /** category -> (id -> count), sorted, so the same numbers always make the same text. */
    final TreeMap<String, TreeMap<String, Integer>> stats = new TreeMap<>();
    final List<Object[]> advancements = new ArrayList<>(); // {id, doneAt}
    int statCount;

    Record(String kind, String uuid, String host, long at) {
        this.kind = kind;
        this.uuid = uuid;
        this.host = host;
        this.at = at;
    }

    /** Adds the statistic the game calls {@code name}; false when that is not a name of the usual shape. */
    boolean stat(String name, int value) {
        if (name == null || statCount >= STATS_AT_MOST)
            return false;
        int colon = name.indexOf(':');
        if (colon <= 0 || colon == name.length() - 1 || name.indexOf(':', colon + 1) >= 0)
            return false;
        String category = id(name.substring(0, colon));
        String what = id(name.substring(colon + 1));
        if (category == null || what == null)
            return false;
        TreeMap<String, Integer> in = stats.get(category);
        if (in == null)
            stats.put(category, in = new TreeMap<>());
        if (in.put(what, value) == null)
            statCount++;
        return true;
    }

    /** "minecraft.stone" is minecraft:stone: the first dot was the colon (a mod's id has no dot in it). */
    static String id(String key) {
        int dot = key.indexOf('.');
        if (dot <= 0 || dot == key.length() - 1)
            return null;
        return key.substring(0, dot) + ':' + key.substring(dot + 1);
    }

    /** An advancement that is done, at the time its last criterion was met. Recipes are not kept. */
    void advancement(String id, long doneAt) {
        if (id == null || doneAt <= 0)
            return;
        int colon = id.indexOf(':');
        String path = colon < 0 ? id : id.substring(colon + 1);
        if (path.startsWith("recipes/"))
            return;
        advancements.add(new Object[] { id, Long.valueOf(doneAt) });
    }

    boolean isEmpty() {
        return stats.isEmpty();
    }

    /** The file's text. {@code withTime} false leaves {@code at} out: what is compared to see whether anything changed. */
    String json(boolean withTime) {
        StringBuilder out = new StringBuilder(64 + statCount * 40);
        out.append("{\"v\":1,\"kind\":");
        string(out, kind);
        out.append(",\"uuid\":");
        string(out, uuid);
        if (host != null) {
            out.append(",\"host\":");
            string(out, host);
        }
        if (withTime)
            out.append(",\"at\":").append(at);
        out.append(",\"stats\":{");
        boolean first = true;
        for (Map.Entry<String, TreeMap<String, Integer>> c : stats.entrySet()) {
            if (!first)
                out.append(',');
            first = false;
            string(out, c.getKey());
            out.append(":{");
            boolean inner = true;
            for (Map.Entry<String, Integer> e : c.getValue().entrySet()) {
                if (!inner)
                    out.append(',');
                inner = false;
                string(out, e.getKey());
                out.append(':').append(e.getValue().intValue());
            }
            out.append('}');
        }
        out.append("},\"advancements\":{");
        Object[][] list = advancements.toArray(new Object[0][]);
        // the newest first, cut to the number kept, then by id so the text is stable
        Arrays.sort(list, new Comparator<Object[]>() {
            @Override
            public int compare(Object[] a, Object[] b) {
                return Long.compare((Long) b[1], (Long) a[1]);
            }
        });
        if (list.length > ADVANCEMENTS_AT_MOST)
            list = Arrays.copyOf(list, ADVANCEMENTS_AT_MOST);
        Arrays.sort(list, new Comparator<Object[]>() {
            @Override
            public int compare(Object[] a, Object[] b) {
                return ((String) a[0]).compareTo((String) b[0]);
            }
        });
        for (int i = 0; i < list.length; i++) {
            if (i > 0)
                out.append(',');
            string(out, (String) list[i][0]);
            out.append(':').append(((Long) list[i][1]).longValue());
        }
        out.append("}}");
        return out.toString();
    }

    static void string(StringBuilder out, String s) {
        out.append('"');
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            switch (c) {
            case '"':
                out.append("\\\"");
                break;
            case '\\':
                out.append("\\\\");
                break;
            default:
                if (c < 0x20 || c == 0x2028 || c == 0x2029) {
                    out.append(String.format("\\u%04x", (int) c));
                } else {
                    out.append(c);
                }
            }
        }
        out.append('"');
    }
}
