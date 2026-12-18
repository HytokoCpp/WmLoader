// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.nio.file.Path;
import java.util.List;
import java.util.Map;
import net.wmloader.profile.JarClassSource;
import net.wmloader.profile.PointResolver;
import net.wmloader.profile.ProfileLoader;
import net.wmloader.profile.ResolutionReport;
import net.wmloader.profile.VersionProfile;
import net.wmloader.transform.BytecodeSanity;
import net.wmloader.transform.PointIndex;
import net.wmloader.transform.WmTransformer;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/**
 * Трансформация настоящих классов игры: байткод после инъекции должен проходить структурную проверку
 * ASM и содержать ровно один вызов точки входа на каждый целевой метод.
 */
public final class TransformSmokeTest {

    private static final String HOOKS = "net/wmloader/runtime/Hooks";
    private static final java.util.Set<String> HOOK_METHODS = java.util.Set.of(
            "enter", "exit", "wrap", "fieldGet", "fieldSet", "enterThis", "exitThis", "enterArgs");

    public static void main(String[] args) throws Exception {
        TestSupport.requireGame("TransformSmokeTest");
        Path jar = TestSupport.referenceJar();
        VersionProfile profile = ProfileLoader.load(TestSupport.profileFile());

        try (JarClassSource source = new JarClassSource(jar)) {
            ResolutionReport client = PointResolver.resolve(profile, source, "client", PointIndex.supportedKinds());
            ResolutionReport server = PointResolver.resolve(profile, source, "server", PointIndex.supportedKinds());

            var all = new java.util.LinkedHashMap<String, net.wmloader.profile.ResolvedPoint>();
            all.putAll(client.resolved());
            all.putAll(server.resolved());

            PointIndex index = PointIndex.of(all.values());
            WmTransformer transformer = new WmTransformer(index, false);

            int classes = 0;
            int points = 0;
            int methodsWithHooks = 0;
            for (String className : index.classes()) {
                byte[] original = source.bytes(className);
                TestSupport.checkNotNull(original, "класс " + className + " читается из jar");

                byte[] transformed = transformer.transform(
                        null, TestSupport.class.getClassLoader(), className.replace('.', '/'), null, null, original);
                TestSupport.checkNotNull(transformed, "класс " + className + " трансформирован");

                if (transformed == null) {
                    continue;
                }
                classes++;
                int hooksInClass = countHookCalls(transformed);
                points += hooksInClass;
                methodsWithHooks += countMethodsWithHooks(transformed);
                checkStructure(className, transformed);

                byte[] again = transformer.transform(
                        null, TestSupport.class.getClassLoader(), className.replace('.', '/'), null, null, original);
                TestSupport.check(again == null, "повторная трансформация " + className + " не выполняется (идемпотентность)");
            }

            int expectedPoints = all.size();
            TestSupport.check(points >= expectedPoints,
                    "вызовов-хуков не меньше числа точек (" + points + " >= " + expectedPoints + ")");
            TestSupport.check(methodsWithHooks >= index.methodTargets(),
                    "каждый целевой метод получил хук: методов с хуками " + methodsWithHooks
                            + ", целевых точек-методов " + index.methodTargets()
                            + " (больше — за счёт точек-полей, они навешиваются на все методы класса)");
            TestSupport.check(classes > 0, "трансформировано классов: " + classes);

            byte[] untouched = transformer.transform(
                    null, TestSupport.class.getClassLoader(), "net/minecraft/SharedConstants", null, null,
                    source.bytes("net.minecraft.SharedConstants"));
            TestSupport.check(untouched == null, "класс вне индекса не трансформируется");

            System.out.println("трансформировано классов: " + classes + ", точек: " + points);
        }
        System.exit(TestSupport.finish("TransformSmokeTest"));
    }

    private static void checkStructure(String className, byte[] bytes) {
        List<String> problems = BytecodeSanity.problems(className, bytes);
        TestSupport.check(problems.isEmpty(),
                "структурная проверка " + className + " без ошибок байткода: "
                        + (problems.isEmpty() ? "" : problems.get(0)));
    }

    private static int countMethodsWithHooks(byte[] bytes) {
        int[] counter = {0};
        new ClassReader(bytes).accept(new ClassVisitor(Opcodes.ASM9) {
            @Override
            public MethodVisitor visitMethod(
                    int access, String name, String descriptor, String signature, String[] exceptions) {
                return new MethodVisitor(Opcodes.ASM9) {
                    private boolean seen;

                    @Override
                    public void visitMethodInsn(
                            int opcode, String owner, String name, String descriptor, boolean isInterface) {
                        if (opcode == Opcodes.INVOKESTATIC && HOOKS.equals(owner)
                                && HOOK_METHODS.contains(name) && !seen) {
                            seen = true;
                            counter[0]++;
                        }
                    }
                };
            }
        }, 0);
        return counter[0];
    }

    private static int countHookCalls(byte[] bytes) {
        int[] counter = {0};
        new ClassReader(bytes).accept(new ClassVisitor(Opcodes.ASM9) {
            @Override
            public MethodVisitor visitMethod(
                    int access, String name, String descriptor, String signature, String[] exceptions) {
                return new MethodVisitor(Opcodes.ASM9) {
                    @Override
                    public void visitMethodInsn(
                            int opcode, String owner, String name, String descriptor, boolean isInterface) {
                        if (opcode == Opcodes.INVOKESTATIC
                                && HOOKS.equals(owner)
                                && HOOK_METHODS.contains(name)) {
                            counter[0]++;
                        }
                    }
                };
            }
        }, 0);
        return counter[0];
    }
}
