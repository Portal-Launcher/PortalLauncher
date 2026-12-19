// SPDX-License-Identifier: GPL-3.0-only
package io.github.portal_launcher.agent;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.lang.instrument.Instrumentation;
import java.util.jar.JarFile;
import java.util.zip.CRC32;

/**
 * Puts the bridge class on the bootstrap class path. The class travels inside the agent jar as a
 * small jar of its own (portal-bridge.jar), which is written to disk once under a name that
 * contains its checksum, because appendToBootstrapClassLoaderSearch needs a file.
 *
 * Plain java.io on purpose: this runs in premain on every launch and each JDK subsystem it
 * touches (java.nio.file, java.security, URL handlers) costs milliseconds of class loading.
 */
final class BridgeInstaller {
    static final String BRIDGE_CLASS = Transformer.BRIDGE.replace('/', '.');
    private static final String ENTRY = "portal-bridge.jar";

    private BridgeInstaller() {
    }

    /** True when another copy of the agent has put the bridge there already. */
    static boolean alreadyInstalled() {
        try {
            Class.forName(BRIDGE_CLASS, false, null);
            return true;
        } catch (ClassNotFoundException e) {
            return false;
        }
    }

    /** Appends the bridge to the bootstrap search path and checks that the bootstrap loader finds it. */
    static void install(Instrumentation instrumentation, String directory) throws Exception {
        byte[] jar = readBridgeJar();
        File dir = new File(directory != null ? directory : System.getProperty("java.io.tmpdir"));
        File file = materialize(dir, jar);
        instrumentation.appendToBootstrapClassLoaderSearch(new JarFile(file));
        // null is the bootstrap loader: if it cannot load the class, no loader can
        Class.forName(BRIDGE_CLASS, false, null);
    }

    static void setHooks(Runnable windowCreate, Runnable frame, Runnable meter) {
        io.github.portal_launcher.agent.bridge.Bridge.install(windowCreate, frame, meter);
    }

    static void setWorldHooks(java.util.function.Consumer<Object> world,
                              java.util.function.BiFunction<java.net.InetAddress, Integer, java.net.InetAddress> bind,
                              java.util.function.Consumer<Object> bound, java.util.function.Consumer<Object> announcer, Runnable poll) {
        io.github.portal_launcher.agent.bridge.Bridge.installWorld(world, bind, bound, announcer, poll);
    }

    private static byte[] readBridgeJar() throws Exception {
        try {
            // straight from the agent jar, the URL machinery behind getResourceAsStream is slower
            File agentJar = new File(BridgeInstaller.class.getProtectionDomain().getCodeSource().getLocation().toURI());
            JarFile jar = new JarFile(agentJar);
            try {
                return readAll(jar.getInputStream(jar.getEntry(ENTRY)));
            } finally {
                jar.close();
            }
        } catch (Exception e) {
            InputStream in = BridgeInstaller.class.getResourceAsStream("/" + ENTRY);
            if (in == null) {
                throw new IOException(ENTRY + " is missing from the agent jar", e);
            }
            return readAll(in);
        }
    }

    private static byte[] readAll(InputStream in) throws IOException {
        try {
            ByteArrayOutputStream bytes = new ByteArrayOutputStream();
            byte[] buffer = new byte[4096];
            int n;
            while ((n = in.read(buffer)) > 0) {
                bytes.write(buffer, 0, n);
            }
            return bytes.toByteArray();
        } finally {
            in.close();
        }
    }

    private static File materialize(File dir, byte[] jar) throws IOException {
        if (!dir.isDirectory() && !dir.mkdirs() && !dir.isDirectory()) {
            throw new IOException("cannot create " + dir);
        }
        File target = new File(dir, "portal-bridge-" + name(jar) + ".jar");
        if (hasContent(target, jar)) {
            return target;
        }
        // write beside the target and rename into place so a second JVM starting at the same
        // moment never reads a half-written jar
        File temp = new File(dir, "portal-bridge-" + System.nanoTime() + ".tmp");
        OutputStream out = new FileOutputStream(temp);
        try {
            out.write(jar);
        } finally {
            out.close();
        }
        if (temp.renameTo(target)) {
            return target;
        }
        // another JVM was faster, or the target is open and cannot be replaced: use whichever copy is right
        if (hasContent(target, jar)) {
            temp.delete();
            return target;
        }
        return temp;
    }

    private static boolean hasContent(File file, byte[] expected) {
        if (!file.isFile() || file.length() != expected.length) {
            return false;
        }
        try {
            InputStream in = new FileInputStream(file);
            try {
                byte[] actual = readAll(in);
                if (actual.length != expected.length) {
                    return false;
                }
                for (int i = 0; i < actual.length; i++) {
                    if (actual[i] != expected[i]) {
                        return false;
                    }
                }
                return true;
            } finally {
                in.close();
            }
        } catch (IOException e) {
            return false;
        }
    }

    /** 8 hex digits of CRC-32 and 4 of the length. A clash is harmless, the content is compared anyway. */
    private static String name(byte[] data) {
        CRC32 crc = new CRC32();
        crc.update(data, 0, data.length);
        return Long.toHexString(crc.getValue() | 0x100000000L).substring(1)
                + Integer.toHexString(data.length | 0x10000).substring(1);
    }
}
