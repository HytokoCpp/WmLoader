// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.transform;

import java.util.ArrayList;
import java.util.List;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.tree.ClassNode;
import org.objectweb.asm.tree.MethodNode;
import org.objectweb.asm.tree.analysis.Analyzer;
import org.objectweb.asm.tree.analysis.AnalyzerException;
import org.objectweb.asm.tree.analysis.BasicVerifier;

/**
 * Структурная проверка результата трансформации — без загрузки классов.
 *
 * {@code CheckClassAdapter.verify} с {@code SimpleVerifier} здесь неприменим: он грузит типы
 * (включая библиотеки, которых нет в jar игры) и падает на {@code ClassNotFoundException} — это шум,
 * а не дефект байткода. {@link BasicVerifier} проверяет форму стека и локальных, то есть ровно то,
 * что ломает неудачная инъекция. Кадры проверяет уже JVM при загрузке класса.
 */
public final class BytecodeSanity {

    private BytecodeSanity() {
    }

    public static List<String> problems(String className, byte[] bytes) {
        List<String> problems = new ArrayList<>();
        ClassNode node = new ClassNode();
        new ClassReader(bytes).accept(node, ClassReader.EXPAND_FRAMES);

        for (MethodNode method : node.methods) {
            if (method.instructions.size() == 0) {
                continue;
            }
            try {
                new Analyzer<>(new BasicVerifier()).analyze(node.name, method);
            } catch (AnalyzerException e) {
                problems.add(className + "#" + method.name + method.desc + ": " + e.getMessage());
            } catch (RuntimeException e) {
                problems.add(className + "#" + method.name + method.desc + ": " + e);
            }
        }
        return problems;
    }
}
