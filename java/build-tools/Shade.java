// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

import java.io.IOException;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.jar.JarEntry;
import java.util.jar.JarFile;
import java.util.stream.Stream;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.commons.ClassRemapper;
import org.objectweb.asm.commons.SimpleRemapper;

/**
 * Мини-шейдер без Gradle: переносит классы ASM в {@code net/wmloader/shaded/asm} и одновременно
 * перезаписывает ссылки на ASM в наших классах. Нужен, чтобы агент не зависел от того, какой ASM
 * окажется на класспуте игры (версии ниже 9.8 падают на классах Java 25).
 *
 * Использование: {@code Shade <outDir> <input.jar|inputDir>...}
 */
public final class Shade {

    private static final String FROM = "org/objectweb/asm/";
    private static final String TO = "net/wmloader/shaded/asm/";

    private Shade() {
    }

    public static void main(String[] args) throws Exception {
        if (args.length < 2) {
            System.err.println("использование: Shade <outDir> <input.jar|inputDir>...");
            System.exit(2);
        }
        Path outDir = Path.of(args[0]);
        Files.createDirectories(outDir);

        List<Path> inputs = new ArrayList<>();
        for (int i = 1; i < args.length; i++) {
            inputs.add(Path.of(args[i]));
        }

        Map<String, byte[]> classes = new LinkedHashMap<>();
        Map<String, String> mapping = new LinkedHashMap<>();

        for (Path input : inputs) {
            for (Map.Entry<String, byte[]> entry : readClasses(input).entrySet()) {
                classes.put(entry.getKey(), entry.getValue());
                if (entry.getKey().startsWith(FROM)) {
                    mapping.put(entry.getKey(), TO + entry.getKey().substring(FROM.length()));
                }
            }
        }

        int written = 0;
        int relocated = 0;
        for (Map.Entry<String, byte[]> entry : classes.entrySet()) {
            String name = entry.getKey();
            if (name.equals("module-info") || name.endsWith("/module-info")) {
                continue;
            }
            ClassReader reader = new ClassReader(entry.getValue());
            ClassWriter writer = new ClassWriter(0);
            reader.accept(new ClassRemapper(writer, new SimpleRemapper(mapping)), 0);
            String target = mapping.getOrDefault(name, name);
            if (!target.equals(name)) {
                relocated++;
            }
            Path file = outDir.resolve(target + ".class");
            Files.createDirectories(file.getParent());
            try (OutputStream stream = Files.newOutputStream(file)) {
                stream.write(writer.toByteArray());
            }
            written++;
        }

        System.out.println("shade: классов " + written + ", перенесено в " + TO + ": " + relocated);
    }

    private static Map<String, byte[]> readClasses(Path input) throws IOException {
        Map<String, byte[]> result = new LinkedHashMap<>();
        if (Files.isDirectory(input)) {
            try (Stream<Path> stream = Files.walk(input)) {
                for (Path file : stream.filter(p -> p.toString().endsWith(".class")).toList()) {
                    String relative = input.relativize(file).toString().replace('\\', '/');
                    result.put(relative.substring(0, relative.length() - 6), Files.readAllBytes(file));
                }
            }
            return result;
        }
        try (JarFile jar = new JarFile(input.toFile())) {
            Enumeration<JarEntry> entries = jar.entries();
            while (entries.hasMoreElements()) {
                JarEntry entry = entries.nextElement();
                String name = entry.getName();
                if (!name.endsWith(".class") || name.startsWith("META-INF/")) {
                    continue;
                }
                try (var stream = jar.getInputStream(entry)) {
                    result.put(name.substring(0, name.length() - 6), stream.readAllBytes());
                }
            }
        }
        return result;
    }
}
