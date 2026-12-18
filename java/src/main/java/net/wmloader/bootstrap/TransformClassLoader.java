// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.bootstrap;

import java.io.IOException;
import java.io.InputStream;
import java.lang.instrument.ClassFileTransformer;
import java.lang.instrument.IllegalClassFormatException;
import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Path;
import java.util.Collections;
import java.util.HashSet;
import java.util.Set;
import java.util.jar.JarEntry;
import java.util.jar.JarFile;

/**
 * Режим B: собственный загрузчик классов игры.
 *
 * Child-first только для пакетов, реально присутствующих в jar игры: список снимается индексом
 * архива при старте, а не пишется руками. Иначе {@code com.mojang.blaze3d} (код игры, в jar)
 * уедет в parent, а {@code com.mojang.authlib} (библиотека) — наоборот, и типы расщепятся.
 *
 * {@code java.*}, {@code jdk.*}, {@code sun.*} и всё, чего нет в jar, всегда уходят в parent.
 */
public final class TransformClassLoader extends URLClassLoader {

    static {
        registerAsParallelCapable();
    }

    private final Set<String> ownedPackages;
    private final ClassFileTransformer transformer;

    public TransformClassLoader(URL[] urls, ClassLoader parent, Set<String> ownedPackages, ClassFileTransformer transformer) {
        super("wmloader", urls, parent);
        this.ownedPackages = Set.copyOf(ownedPackages);
        this.transformer = transformer;
    }

    /** Пакеты, в которых есть хотя бы один класс в jar. */
    public static Set<String> ownedPackages(Path jar) throws IOException {
        Set<String> packages = new HashSet<>();
        try (JarFile file = new JarFile(jar.toFile())) {
            for (JarEntry entry : Collections.list(file.entries())) {
                String name = entry.getName();
                if (!name.endsWith(".class") || name.startsWith("META-INF/")) {
                    continue;
                }
                int slash = name.lastIndexOf('/');
                packages.add(slash < 0 ? "" : name.substring(0, slash).replace('/', '.'));
            }
        }
        return packages;
    }

    @Override
    protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
        if (!owned(name)) {
            return super.loadClass(name, resolve);
        }
        synchronized (getClassLoadingLock(name)) {
            Class<?> loaded = findLoadedClass(name);
            if (loaded == null) {
                loaded = findClass(name);
            }
            if (resolve) {
                resolveClass(loaded);
            }
            return loaded;
        }
    }

    @Override
    protected Class<?> findClass(String name) throws ClassNotFoundException {
        String resource = name.replace('.', '/') + ".class";
        URL source = super.findResource(resource);
        if (source == null) {
            throw new ClassNotFoundException(name);
        }
        try (InputStream in = source.openStream()) {
            byte[] bytes = in.readAllBytes();
            byte[] transformed = transformer == null
                    ? null
                    : transformer.transform(null, this, resource.substring(0, resource.length() - 6), null, null, bytes);
            byte[] result = transformed != null ? transformed : bytes;
            return defineClass(name, result, 0, result.length);
        } catch (IOException e) {
            throw new ClassNotFoundException(name, e);
        } catch (IllegalClassFormatException e) {
            throw new ClassNotFoundException("трансформация " + name + " отклонена", e);
        }
    }

    @Override
    public URL getResource(String name) {
        if (transformer != null && ownedResource(name)) {
            URL url = findResource(name);
            if (url != null) {
                return url;
            }
        }
        return super.getResource(name);
    }

    private boolean owned(String className) {
        if (className.startsWith("java.") || className.startsWith("javax.")
                || className.startsWith("jdk.") || className.startsWith("sun.")
                || className.startsWith("net.wmloader.")) {
            return false;
        }
        int dot = className.lastIndexOf('.');
        return ownedPackages.contains(dot < 0 ? "" : className.substring(0, dot));
    }

    private boolean ownedResource(String name) {
        if (!name.endsWith(".class")) {
            return false;
        }
        String path = name.substring(0, name.length() - 6);
        int slash = path.lastIndexOf('/');
        return ownedPackages.contains(slash < 0 ? "" : path.substring(0, slash).replace('/', '.'));
    }
}
