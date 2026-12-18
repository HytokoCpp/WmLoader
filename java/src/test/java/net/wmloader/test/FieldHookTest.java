// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.io.IOException;
import java.io.InputStream;
import java.util.List;
import net.wmloader.profile.Candidate;
import net.wmloader.profile.InjectKind;
import net.wmloader.profile.PointSpec;
import net.wmloader.profile.ResolvedPoint;
import net.wmloader.runtime.Hooks;
import net.wmloader.transform.PointIndex;
import net.wmloader.transform.WmTransformer;

/**
 * field-get/field-put проверяются исполнением: класс трансформируется, загружается в отдельный
 * загрузчик, метод пишет и читает поле — и хуки обязаны сработать, не изменив поведение.
 */
public final class FieldHookTest {

    private static final String DOTTED = "wmfixture.Counter";

    public static void main(String[] args) throws Exception {
        byte[] original = resource();
        TestSupport.checkNotNull(original, "класс Counter найден в classpath");

        long getsBefore = Hooks.fieldGets();
        long setsBefore = Hooks.fieldSets();

        PointSpec getSpec = spec("fixture.field.get", InjectKind.FIELD_GET);
        PointSpec putSpec = spec("fixture.field.put", InjectKind.FIELD_PUT);
        List<ResolvedPoint> points = List.of(
                new ResolvedPoint("fixture.field.get", getSpec, getSpec.candidates().get(0), "I",
                        InjectKind.FIELD_GET, null, 20),
                new ResolvedPoint("fixture.field.put", putSpec, putSpec.candidates().get(0), "I",
                        InjectKind.FIELD_PUT, null, 21));

        WmTransformer transformer = new WmTransformer(PointIndex.of(points), false);
        byte[] transformed = transformer.transform(
                null, FieldHookTest.class.getClassLoader(), DOTTED.replace('.', '/'), null, null, original);
        TestSupport.checkNotNull(transformed, "Counter трансформирован");

        Class<?> loaded = new Loader(transformed).loadClass(DOTTED);
        Object instance = loaded.getDeclaredConstructor().newInstance();
        Object first = loaded.getMethod("add", int.class).invoke(instance, 5);
        TestSupport.checkEquals(5, first, "поведение не изменилось: add(5) на пустом счётчике → 5");
        Object second = loaded.getMethod("add", int.class).invoke(instance, 5);
        TestSupport.checkEquals(10, second, "накопление работает: второй add(5) → 10");
        Object readResult = loaded.getMethod("read").invoke(instance);
        TestSupport.checkEquals(10, readResult, "чтение поля вернуло записанное значение");

        TestSupport.check(Hooks.fieldSets() > setsBefore, "field-put сработал: "
                + (Hooks.fieldSets() - setsBefore));
        TestSupport.check(Hooks.fieldGets() > getsBefore, "field-get сработал: "
                + (Hooks.fieldGets() - getsBefore));

        System.exit(TestSupport.finish("FieldHookTest"));
    }

    private static PointSpec spec(String id, InjectKind kind) {
        return new PointSpec(
                id,
                List.of("client"),
                kind,
                List.of(new Candidate(DOTTED, "total", "I", List.of())),
                true,
                "fail-load",
                "none",
                List.of("items"),
                "",
                "",
                null,
                null);
    }

    private static byte[] resource() throws IOException {
        try (InputStream in = FieldHookTest.class.getClassLoader()
                .getResourceAsStream(DOTTED.replace('.', '/') + ".class")) {
            return in == null ? null : in.readAllBytes();
        }
    }

    private static final class Loader extends ClassLoader {
        private final byte[] bytes;

        Loader(byte[] bytes) {
            super(FieldHookTest.class.getClassLoader());
            this.bytes = bytes;
        }

        @Override
        protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
            if (!name.equals(DOTTED)) {
                return super.loadClass(name, resolve);
            }
            synchronized (getClassLoadingLock(name)) {
                Class<?> loaded = findLoadedClass(name);
                if (loaded == null) {
                    loaded = defineClass(name, bytes, 0, bytes.length);
                }
                if (resolve) {
                    resolveClass(loaded);
                }
                return loaded;
            }
        }
    }
}
