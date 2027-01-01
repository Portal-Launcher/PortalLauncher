// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent.test;

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.stream.Stream;

/** A Java runtime the tests start the fake game with. */
final class Jdk {
    final String name;
    final Path java;
    final int major;
    final String version;

    private Jdk(String name, Path java, int major, String version) {
        this.name = name;
        this.java = java;
        this.major = major;
        this.version = version;
    }

    @Override
    public String toString() {
        return name + " (Java " + version + ")";
    }

    /**
     * Every runtime under the launcher's java folder, oldest first. PORTAL_TEST_JDKS (homes
     * separated by semicolons) replaces the scan.
     */
    static List<Jdk> discover() throws IOException {
        List<Path> homes = new ArrayList<Path>();
        String override = System.getenv("PORTAL_TEST_JDKS");
        if (override != null && !override.trim().isEmpty()) {
            for (String home : override.split(";")) {
                homes.add(Paths.get(home.trim()));
            }
        } else {
            String appData = System.getenv("APPDATA");
            Path root = appData != null
                    ? Paths.get(appData, "PortalLauncher", "java")
                    : Paths.get(System.getProperty("user.home"), ".local", "share", "PortalLauncher", "java");
            if (Files.isDirectory(root)) {
                try (Stream<Path> children = Files.list(root)) {
                    children.filter(Files::isDirectory).forEach(homes::add);
                }
            }
        }

        List<Jdk> found = new ArrayList<Jdk>();
        for (Path home : homes) {
            Path java = home.resolve("bin").resolve(File.separatorChar == '\\' ? "java.exe" : "java");
            if (!Files.isRegularFile(java)) {
                continue;
            }
            String version = readVersion(java);
            if (version != null) {
                found.add(new Jdk(home.getFileName().toString(), java, majorOf(version), version));
            }
        }
        found.sort(Comparator.comparingInt((Jdk j) -> j.major));
        return found;
    }

    private static String readVersion(Path java) throws IOException {
        Process process = new ProcessBuilder(java.toString(), "-version").redirectErrorStream(true).start();
        String first = null;
        try (BufferedReader in = new BufferedReader(new InputStreamReader(process.getInputStream()))) {
            String line;
            while ((line = in.readLine()) != null) {
                if (first == null) {
                    first = line;
                }
            }
        }
        Matcher m = Pattern.compile("version \"([^\"]+)\"").matcher(first == null ? "" : first);
        return m.find() ? m.group(1) : null;
    }

    private static int majorOf(String version) {
        String[] parts = version.split("[._-]");
        int first = Integer.parseInt(parts[0]);
        return first == 1 ? Integer.parseInt(parts[1]) : first;
    }
}
