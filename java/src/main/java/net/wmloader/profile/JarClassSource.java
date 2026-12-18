// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/** Источник классов из файла jar: используется офлайн-проверкой профиля и тестами. */
public final class JarClassSource implements ClassSource {

    private final Path jar;
    private final ZipFile zip;
    private final Map<String, List<String[]>> methodCache = new HashMap<>();
    private final Map<String, List<String[]>> fieldCache = new HashMap<>();

    public JarClassSource(Path jar) throws IOException {
        this.jar = jar;
        this.zip = new ZipFile(jar.toFile());
    }

    @Override
    public boolean hasClass(String className) {
        return zip.getEntry(entryName(className)) != null;
    }

    @Override
    public List<String[]> methods(String className) {
        List<String[]> cached = methodCache.get(className);
        if (cached != null) {
            return cached;
        }
        List<String[]> methods = new ArrayList<>();
        ZipEntry entry = zip.getEntry(entryName(className));
        if (entry != null) {
            try (InputStream in = zip.getInputStream(entry)) {
                new ClassReader(in.readAllBytes()).accept(new ClassVisitor(Opcodes.ASM9) {
                    @Override
                    public MethodVisitor visitMethod(
                            int access, String name, String descriptor, String signature, String[] exceptions) {
                        if ((access & Opcodes.ACC_SYNTHETIC) == 0 || name.startsWith("lambda$")) {
                            methods.add(new String[] {name, descriptor});
                        }
                        return null;
                    }
                }, ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
            } catch (IOException e) {
                throw new IllegalStateException("не прочитан класс " + className + " из " + jar, e);
            }
        }
        List<String[]> result = List.copyOf(methods);
        methodCache.put(className, result);
        return result;
    }

    @Override
    public List<String[]> fields(String className) {
        List<String[]> cached = fieldCache.get(className);
        if (cached != null) {
            return cached;
        }
        List<String[]> fields = new ArrayList<>();
        ZipEntry entry = zip.getEntry(entryName(className));
        if (entry != null) {
            try (InputStream in = zip.getInputStream(entry)) {
                new ClassReader(in.readAllBytes()).accept(new ClassVisitor(Opcodes.ASM9) {
                    @Override
                    public org.objectweb.asm.FieldVisitor visitField(
                            int access, String name, String descriptor, String signature, Object value) {
                        fields.add(new String[] {name, descriptor});
                        return null;
                    }
                }, ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
            } catch (IOException e) {
                throw new IllegalStateException("не прочитан класс " + className + " из " + jar, e);
            }
        }
        List<String[]> result = List.copyOf(fields);
        fieldCache.put(className, result);
        return result;
    }

    @Override
    public byte[] bytes(String className) throws IOException {
        ZipEntry entry = zip.getEntry(entryName(className));
        if (entry == null) {
            return null;
        }
        try (InputStream in = zip.getInputStream(entry)) {
            return in.readAllBytes();
        }
    }

    @Override
    public String describe() {
        return jar.toString();
    }

    @Override
    public void close() throws IOException {
        zip.close();
    }

    private static String entryName(String className) {
        return className.replace('.', '/') + ".class";
    }
}
