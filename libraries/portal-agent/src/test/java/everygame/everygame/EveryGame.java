// SPDX-License-Identifier: GPL-3.0-only
package everygame;

import io.github.portal_launcher.agent.Timeline;
import io.github.portal_launcher.agent.Transformer;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.InputStream;
import java.net.URL;
import java.net.URLClassLoader;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.List;
import java.util.jar.JarEntry;
import java.util.jar.JarFile;

/**
 * What the agent changes in one real game, given to the JVM's verifier: EveryGame VERSION GAME-JAR LIBRARY-JAR...
 * No game is started. Mojang's own files are not like what javac writes (NOTES.md, "Mojang's shrunken files"), and a
 * class the JVM refuses is a world that never opens, so tools/every_game.py runs this on every release there is.
 */
public final class EveryGame {
    private EveryGame() {
    }

    private static final class Loader extends URLClassLoader {
        private final Transformer transformer = new Transformer(new Timeline(false), false, true, true);

        Loader(URL[] urls) {
            super(urls, ClassLoader.getSystemClassLoader().getParent());
        }

        byte[] bytes(String internal) throws Exception {
            URL url = findResource(internal + ".class");
            if (url == null) {
                return null;
            }
            InputStream in = url.openStream();
            try {
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                byte[] part = new byte[16384];
                for (int n; (n = in.read(part)) > 0;) {
                    out.write(part, 0, n);
                }
                return out.toByteArray();
            } finally {
                in.close();
            }
        }

        byte[] changed(String internal, byte[] bytes) {
            byte[] made = transformer.transform(this, internal, null, null, bytes);
            if (made == bytes) {
                throw new IllegalStateException("the agent could not change " + internal);
            }
            return made;
        }

        @Override
        protected Class<?> findClass(String name) throws ClassNotFoundException {
            String internal = name.replace('.', '/');
            try {
                byte[] bytes = bytes(internal);
                if (bytes == null) {
                    throw new ClassNotFoundException(name);
                }
                byte[] made = changed(internal, bytes);
                byte[] use = made == null ? bytes : made;
                return defineClass(name, use, 0, use.length);
            } catch (ClassNotFoundException e) {
                throw e;
            } catch (Exception e) {
                throw new ClassNotFoundException(name, e);
            }
        }
    }

    public static void main(String[] args) throws Exception {
        List<URL> urls = new ArrayList<URL>();
        for (int i = 1; i < args.length; i++) {
            urls.add(new File(args[i]).toURI().toURL());
        }
        Loader loader = new Loader(urls.toArray(new URL[0]));
        List<String> changed = new ArrayList<String>();
        int refused = 0;
        JarFile game = new JarFile(args[1]);
        for (Enumeration<JarEntry> all = game.entries(); all.hasMoreElements();) {
            String entry = all.nextElement().getName();
            if (!entry.endsWith(".class")) {
                continue;
            }
            String internal = entry.substring(0, entry.length() - 6);
            byte[] bytes = loader.bytes(internal);
            if (bytes != null && loader.changed(internal, bytes) != null) {
                changed.add(internal);
            }
        }
        game.close();
        for (String internal : changed) {
            try {
                // initialized is verified first; what the class itself does then may fail with no game around it
                Class.forName(internal.replace('/', '.'), true, loader);
            } catch (VerifyError e) {
                refused++;
                System.out.println(args[0] + ": " + internal + " is refused: " + String.valueOf(e.getMessage()).split("\n")[0]);
            } catch (ClassFormatError e) {
                refused++;
                System.out.println(args[0] + ": " + internal + " is refused: " + e);
            } catch (LinkageError e) {
                // "Could not initialize" comes after the verifier: a class it extends needs the game around it
                if (e instanceof NoClassDefFoundError && !String.valueOf(e.getMessage()).startsWith("Could not initialize")) {
                    // the verifier wanted a library that is not here: nothing was said about our change
                    refused++;
                    System.out.println(args[0] + ": " + internal + " could not be looked at: " + e);
                }
            }
        }
        // the world, the one that listens and the LAN announcer, and from 1.13 on the dedicated server in the same file
        boolean all = changed.size() == 3 || changed.size() == 4;
        System.out.println((refused == 0 && all ? "OK " : "BAD ") + args[0] + ": " + changed);
        System.exit(refused == 0 && all ? 0 : 1);
    }
}
