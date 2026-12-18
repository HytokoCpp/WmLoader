// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import net.wmloader.profile.ClassSource;
import net.wmloader.profile.JarClassSource;
import net.wmloader.profile.PointResolver;
import net.wmloader.profile.ProfileLoader;
import net.wmloader.profile.ResolutionReport;
import net.wmloader.profile.ResolvedPoint;
import net.wmloader.profile.VersionProfile;
import net.wmloader.transform.PointIndex;
import net.wmloader.transform.WmTransformer;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/**
 * Точки с {@code capture: args} (события взаимодействий) реально получают хук с
 * аргументами: в трансформированном классе игры целевой метод вызывает
 * {@code Hooks.enterArgs(int, Object, Object[])}.
 *
 * Без этой проверки дефект инъекции виден только в живой игре — а события
 * взаимодействий без игрока в ней не проверить (окно открывать нельзя).
 */
public final class InjectArgsTest {

    private static final String HOOKS = "net/wmloader/runtime/Hooks";

    public static void main(String[] args) throws Exception {
        Path jar = TestSupport.referenceJarOrNull();
        if (jar == null || !Files.isRegularFile(jar)) {
            System.out.println("InjectArgsTest: пропуск — нет client.jar");
            System.exit(0);
        }
        VersionProfile profile = ProfileLoader.load(TestSupport.profileFile());
        Path core = Path.of(System.getProperty("wmloader.native", ""));
        String side = "server";
        try (ClassSource source = new JarClassSource(jar)) {
            ResolutionReport report = PointResolver.resolve(profile, source, side, PointIndex.supportedKinds());
            Map<String, ResolvedPoint> resolved = report.resolved();
            List<ResolvedPoint> argsPoints = new ArrayList<>();
            for (ResolvedPoint point : resolved.values()) {
                if ("args".equals(point.spec().capture())) {
                    argsPoints.add(point);
                }
            }
            System.out.println("  точек с capture=args: " + argsPoints.size() + " из " + resolved.size());
            TestSupport.check(argsPoints.size() >= 10,
                    "в профиле не меньше 10 точек с аргументами, найдено " + argsPoints.size());

            PointIndex index = PointIndex.of(resolved.values());
            WmTransformer transformer = new WmTransformer(index, true);
            // один класс трансформируется ровно один раз (идемпотентность), поэтому
            // проверяем методы по группам «класс → точки»
            Map<String, List<ResolvedPoint>> byClass = new java.util.LinkedHashMap<>();
            for (ResolvedPoint point : argsPoints) {
                byClass.computeIfAbsent(point.className(), key -> new ArrayList<>()).add(point);
            }
            for (Map.Entry<String, List<ResolvedPoint>> entry : byClass.entrySet()) {
                String className = entry.getKey();
                byte[] original = source.bytes(className);
                byte[] transformed = transformer.transform(null, null, className.replace('.', '/'), null, null, original);
                TestSupport.checkNotNull(transformed, "класс " + className + " трансформирован");
                if (transformed == null) {
                    continue;
                }
                for (ResolvedPoint point : entry.getValue()) {
                    int hooks = countHook(transformed, point.methodName(), point.actualDesc(), "enterArgs");
                    TestSupport.check(hooks >= 1, "Hooks.enterArgs в " + className + "#" + point.methodName()
                            + point.actualDesc() + " (" + point.pointId() + "), найдено " + hooks);
                }
            }
            System.out.println("  ядро для теста: " + core);
        }
        System.exit(TestSupport.finish("InjectArgsTest"));
    }

    private static int countHook(byte[] bytes, String method, String descriptor, String hook) {
        final int[] found = {0};
        ClassVisitor visitor = new ClassVisitor(Opcodes.ASM9) {
            @Override
            public MethodVisitor visitMethod(int access, String name, String desc, String sig, String[] exceptions) {
                if (!name.equals(method) || !desc.equals(descriptor)) {
                    return null;
                }
                return new MethodVisitor(Opcodes.ASM9) {
                    @Override
                    public void visitMethodInsn(int opcode, String owner, String calledName, String desc2, boolean itf) {
                        if (opcode == Opcodes.INVOKESTATIC && HOOKS.equals(owner) && hook.equals(calledName)) {
                            found[0]++;
                        }
                    }
                };
            }
        };
        new ClassReader(bytes).accept(visitor, 0);
        return found[0];
    }
}
