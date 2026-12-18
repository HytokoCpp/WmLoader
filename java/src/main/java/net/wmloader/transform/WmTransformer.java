// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.transform;

import java.lang.instrument.ClassFileTransformer;
import java.lang.instrument.IllegalClassFormatException;
import java.security.ProtectionDomain;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.logging.Logger;
import net.wmloader.profile.ResolvedPoint;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/**
 * Трансформер ядра: для классов из {@link PointIndex} вставляет advice в целевые методы.
 *
 * Инварианты:
 * - неизвестные классы возвращаются как есть (null), байты не читаются;
 * - каждый класс трансформируется не более одного раза (идемпотентность при retransform);
 * - {@code COMPUTE_MAXS} и {@code EXPAND_FRAMES} без {@code COMPUTE_FRAMES}: классы во время
 *   загрузки классов не подгружаются (ни рекурсии, ни дедлоков на getCommonSuperClass).
 */
public final class WmTransformer implements ClassFileTransformer {

    private static final Logger LOG = Logger.getLogger("WmLoader");

    private final PointIndex index;
    private final boolean verify;
    private final Set<String> done = ConcurrentHashMap.newKeySet();
    private final Set<String> failed = ConcurrentHashMap.newKeySet();

    public WmTransformer(PointIndex index, boolean verify) {
        this.index = index;
        this.verify = verify;
    }

    @Override
    public byte[] transform(
            Module module,
            ClassLoader loader,
            String className,
            Class<?> classBeingRedefined,
            ProtectionDomain protectionDomain,
            byte[] classfileBuffer)
            throws IllegalClassFormatException {

        if (className == null || className.startsWith("net/wmloader/")) {
            return null;
        }
        String dotted = className.replace('/', '.');
        List<ResolvedPoint> points = index.forClass(dotted);
        if (points == null) {
            return null;
        }
        if (!done.add(dotted)) {
            return null;
        }

        try {
            byte[] result = apply(dotted, classfileBuffer);
            if (result != null && verify) {
                verifyBytes(dotted, result);
            }
            LOG.fine(() -> "трансформирован " + dotted + " (" + points.size() + " точек)");
            return result;
        } catch (RuntimeException | Error e) {
            failed.add(dotted);
            LOG.log(java.util.logging.Level.SEVERE, "трансформация " + dotted + " не удалась: " + e, e);
            throw new IllegalClassFormatException("WmLoader: не удалось трансформировать " + dotted + ": " + e);
        }
    }

    public Set<String> transformed() {
        return Set.copyOf(done);
    }

    public Set<String> failedClasses() {
        return Set.copyOf(failed);
    }

    private byte[] apply(String dotted, byte[] original) {
        ClassReader reader = new ClassReader(original);
        ClassWriter writer = new ClassWriter(reader, ClassWriter.COMPUTE_MAXS);
        final int[] injected = {0};
        final boolean hasFieldPoints = !index.fieldPointsForClass(dotted).isEmpty();

        ClassVisitor visitor = new ClassVisitor(Opcodes.ASM9, writer) {
            @Override
            public MethodVisitor visitMethod(
                    int access, String name, String descriptor, String signature, String[] exceptions) {
                MethodVisitor delegate = super.visitMethod(access, name, descriptor, signature, exceptions);
                if ((access & (Opcodes.ACC_ABSTRACT | Opcodes.ACC_NATIVE)) != 0) {
                    return delegate;
                }
                List<ResolvedPoint> points = index.forMethod(dotted, name, descriptor);
                List<ResolvedPoint> fieldPoints = index.fieldPointsForClass(dotted);
                if (points.isEmpty() && fieldPoints.isEmpty()) {
                    return delegate;
                }
                MethodVisitor chained = delegate;
                for (ResolvedPoint point : points) {
                    chained = Injectors.apply(chained, access, point);
                }
                // точки-поля навешиваются на каждый метод класса: сам инъектор реагирует
                // только на совпавшую инструкцию доступа к полю
                for (ResolvedPoint point : fieldPoints) {
                    chained = Injectors.apply(chained, access, point);
                }
                injected[0] += points.size();
                return chained;
            }
        };

        // EXPAND_FRAMES обязателен для AdviceAdapter (LocalVariablesSorter), но это не
        // COMPUTE_FRAMES: кадры разворачиваются и сжимаются обратно, классы не загружаются.
        reader.accept(visitor, ClassReader.EXPAND_FRAMES);
        if (injected[0] == 0 && !hasFieldPoints) {
            LOG.warning("класс " + dotted + " есть в индексе, но ни один метод не совпал — профиль устарел?");
            return null;
        }
        return writer.toByteArray();
    }

    private static void verifyBytes(String dotted, byte[] bytes) {
        java.util.List<String> problems = BytecodeSanity.problems(dotted, bytes);
        if (!problems.isEmpty()) {
            throw new IllegalStateException("проверка байткода " + dotted + " не прошла: " + problems);
        }
    }
}
