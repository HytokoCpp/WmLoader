// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/**
 * Источник классов через живой загрузчик: так резолв идёт по тем же классам, которые
 * затем будет трансформировать агент (включая сценарии с переопределённым classpath).
 */
public final class LoaderClassSource implements ClassSource {

    private final ClassLoader loader;
    private final Map<String, List<String[]>> methodCache = new HashMap<>();
    private final Map<String, List<String[]>> fieldCache = new HashMap<>();

    public LoaderClassSource(ClassLoader loader) {
        this.loader = loader;
    }

    @Override
    public boolean hasClass(String className) {
        return resource(className) != null;
    }

    @Override
    public List<String[]> methods(String className) {
        List<String[]> cached = methodCache.get(className);
        if (cached != null) {
            return cached;
        }
        List<String[]> methods = new ArrayList<>();
        byte[] bytes = resource(className);
        if (bytes != null) {
            new ClassReader(bytes).accept(new ClassVisitor(Opcodes.ASM9) {
                @Override
                public MethodVisitor visitMethod(
                        int access, String name, String descriptor, String signature, String[] exceptions) {
                    if ((access & Opcodes.ACC_SYNTHETIC) == 0 || name.startsWith("lambda$")) {
                        methods.add(new String[] {name, descriptor});
                    }
                    return null;
                }
            }, ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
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
        byte[] bytes = resource(className);
        if (bytes != null) {
            new ClassReader(bytes).accept(new ClassVisitor(Opcodes.ASM9) {
                @Override
                public org.objectweb.asm.FieldVisitor visitField(
                        int access, String name, String descriptor, String signature, Object value) {
                    fields.add(new String[] {name, descriptor});
                    return null;
                }
            }, ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
        }
        List<String[]> result = List.copyOf(fields);
        fieldCache.put(className, result);
        return result;
    }

    @Override
    public byte[] bytes(String className) {
        return resource(className);
    }

    @Override
    public String describe() {
        return "загрузчик " + loader;
    }

    @Override
    public void close() {
    }

    private byte[] resource(String className) {
        String resource = className.replace('.', '/') + ".class";
        try (InputStream in = loader.getResourceAsStream(resource)) {
            return in == null ? null : in.readAllBytes();
        } catch (IOException e) {
            throw new IllegalStateException("не прочитан ресурс " + resource, e);
        }
    }
}
