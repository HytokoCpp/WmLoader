// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import net.wmloader.profile.JarClassSource;
import net.wmloader.profile.PointResolver;
import net.wmloader.profile.ProfileLoader;
import net.wmloader.profile.VersionProfile;
import net.wmloader.transform.PointIndex;
import net.wmloader.transform.WmTransformer;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.MethodVisitor;
import org.objectweb.asm.Opcodes;

/**
 * redirect-call на настоящем классе: fallback-точка {@code registry.before-freeze} подменяет
 * вызов {@code BuiltInRegistries.freeze()} внутри {@code bootStrap}. Проверяется, что дизассемблер
 * видит вызов хендлера и что остальные вызовы класса не тронуты.
 */
public final class RedirectTest {

    private static final String TARGET_CLASS = "net.minecraft.core.registries.BuiltInRegistries";
    private static final String HANDLER = "net/wmloader/runtime/Hooks";

    public static void main(String[] args) throws Exception {
        TestSupport.requireGame("RedirectTest");
        Path jar = TestSupport.referenceJar();
        VersionProfile profile = ProfileLoader.load(TestSupport.profileFile());

        try (JarClassSource source = new JarClassSource(jar)) {
            // 1) профиль объявляет fallback с redirect на freeze внутри bootStrap
            var spec = profile.point("registry.before-freeze");
            TestSupport.checkNotNull(spec.fallback(), "у точки registry.before-freeze есть fallback");
            TestSupport.check(spec.fallback().redirect() != null, "у fallback задан redirect");
            TestSupport.checkEquals("freeze", spec.fallback().redirect().name(), "подменяется именно freeze()");

            // 2) принудительно используем fallback: убираем основную цель из резолва
            var report = PointResolver.resolve(profile, source, "client", PointIndex.supportedKinds());
            var resolved = report.resolved().get("registry.before-freeze");
            TestSupport.checkNotNull(resolved, "основная точка резолвится через advice-enter");
            TestSupport.checkEquals("advice-enter", resolved.actualKind().jsonName(),
                    "по умолчанию используется основной тип, а не fallback");

            // 3) проверяем сам bytes-патч на bootStrap с redirect-спекой из профиля
            byte[] original = source.bytes(TARGET_CLASS);
            var fallbackPoint = new net.wmloader.profile.ResolvedPoint(
                    "registry.before-freeze",
                    spec,
                    spec.fallback().candidates().get(0),
                    "()V",
                    net.wmloader.profile.InjectKind.REDIRECT_CALL,
                    spec.fallback().redirect(),
                    3);
            WmTransformer transformer = new WmTransformer(PointIndex.of(List.of(fallbackPoint)), false);
            byte[] patched = transformer.transform(
                    null, RedirectTest.class.getClassLoader(), TARGET_CLASS.replace('.', '/'), null, null, original);
            TestSupport.checkNotNull(patched, "класс bootStrap трансформирован redirect-инъекцией");

            Dump originalDump = dumpBootStrap(original);
            Dump patchedDump = dumpBootStrap(patched);

            TestSupport.check(originalDump.plainFreeze > 0, "в оригинале freeze() вызывается напрямую");
            TestSupport.checkEquals(0, patchedDump.plainFreeze, "прямой вызов freeze() в патче отсутствует");
            TestSupport.checkEquals(1, patchedDump.handlerCalls, "вызов заменён на хендлер ровно один раз");
            TestSupport.checkEquals(originalDump.totalCalls, patchedDump.totalCalls,
                    "число вызовов методов не изменилось (подмена, а не вставка)");
            TestSupport.checkEquals(originalDump.otherCalls, patchedDump.otherCalls,
                    "остальные вызовы bootStrap не тронуты");

            TestSupport.check(BytecodeSanityCompat.problems(TARGET_CLASS, patched).isEmpty(),
                    "байткод после redirect проходит структурную проверку");
        }
        System.exit(TestSupport.finish("RedirectTest"));
    }

    private record Dump(int plainFreeze, int handlerCalls, int totalCalls, int otherCalls) {
    }

    private static Dump dumpBootStrap(byte[] bytes) {
        int[] counter = new int[4];
        List<String> calls = new ArrayList<>();
        new ClassReader(bytes).accept(new ClassVisitor(Opcodes.ASM9) {
            @Override
            public MethodVisitor visitMethod(
                    int access, String name, String descriptor, String signature, String[] exceptions) {
                if (!name.equals("bootStrap") || !descriptor.equals("()V")) {
                    return null;
                }
                return new MethodVisitor(Opcodes.ASM9) {
                    @Override
                    public void visitMethodInsn(
                            int opcode, String owner, String name, String descriptor, boolean isInterface) {
                        counter[2]++;
                        String id = owner + "." + name + descriptor;
                        calls.add(id);
                        if (TARGET_CLASS.replace('.', '/').equals(owner) && "freeze".equals(name)) {
                            counter[0]++;
                        } else if (HANDLER.equals(owner) && "beforeBootstrapFreeze".equals(name)) {
                            counter[1]++;
                        } else {
                            counter[3]++;
                        }
                    }
                };
            }
        }, 0);
        return new Dump(counter[0], counter[1], counter[2], counter[3]);
    }

    /** Мост к структурной проверке из runtime-пакета трансформера. */
    private static final class BytecodeSanityCompat {
        static List<String> problems(String className, byte[] bytes) {
            return net.wmloader.transform.BytecodeSanity.problems(className, bytes);
        }
    }
}
