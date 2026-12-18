// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.io.IOException;
import java.io.InputStream;
import java.util.List;
import net.wmloader.profile.Candidate;
import net.wmloader.profile.InjectKind;
import net.wmloader.profile.PointSpec;
import net.wmloader.profile.RedirectSpec;
import net.wmloader.profile.ResolvedPoint;
import net.wmloader.runtime.Hooks;
import net.wmloader.transform.PointIndex;
import net.wmloader.transform.WmTransformer;

/**
 * Инъекция проверяется исполнением, а не сравнением байтов: класс трансформируется, загружается
 * в отдельный загрузчик, вызывается — и проверяется и результат метода, и факт срабатывания хука.
 * Покрыты advice-enter, advice-exit и wrap-return (с реальной подменой возвращаемого значения).
 */
public final class AdviceExecutionTest {

    private static final String CLASS_NAME = "wmfixture.Fixture";
    private static final String DOTTED = "wmfixture.Fixture";

    public static void main(String[] args) throws Exception {
        byte[] original = resource(CLASS_NAME);
        TestSupport.checkNotNull(original, "класс Fixture найден в classpath");

        adviceEnter(original);
        adviceExit(original);
        wrapReturn(original);

        System.exit(TestSupport.finish("AdviceExecutionTest"));
    }

    private static void adviceEnter(byte[] original) throws Exception {
        int index = 7;
        long before = Hooks.countOf(index);
        Class<?> loaded = load(original, point("enter", InjectKind.ADVICE_ENTER, index, null));
        Object result = loaded.getMethod("ping", int.class).invoke(null, 41);
        TestSupport.checkEquals(42, result, "advice-enter: поведение метода сохранено");
        TestSupport.checkEquals(before + 1, Hooks.countOf(index), "advice-enter сработал ровно один раз");

        Object instance = loaded.getDeclaredConstructor().newInstance();
        TestSupport.checkEquals(42, loaded.getMethod("bump", int.class).invoke(instance, 21),
                "advice-enter: метод вне точек не задет");
        TestSupport.checkEquals(before + 1, Hooks.countOf(index), "advice-enter: счётчик не сдвинулся");
    }

    private static void adviceExit(byte[] original) throws Exception {
        int index = 8;
        long before = Hooks.exits();
        Class<?> loaded = load(original, point("exit", InjectKind.ADVICE_EXIT, index, null));
        Object result = loaded.getMethod("ping", int.class).invoke(null, 10);
        TestSupport.checkEquals(11, result, "advice-exit: результат не изменён");
        TestSupport.checkEquals(before + 1, Hooks.exits(), "advice-exit сработал на выходе метода");
    }

    private static void wrapReturn(byte[] original) throws Exception {
        int index = 9;
        Hooks.EventSink bus = new Hooks.EventSink() {
            @Override
            public void onPoint(int pointIndex) {
            }

            @Override
            public Object onWrap(int pointIndex, Object value) {
                return value instanceof Integer number ? number + 100 : value;
            }
        };
        Hooks.installSink(bus);
        try {
            Class<?> loaded = load(original, point("wrap", InjectKind.WRAP_RETURN, index, null));
            Object result = loaded.getMethod("ping", int.class).invoke(null, 41);
            TestSupport.checkEquals(142, result, "wrap-return: значение подменено обработчиком");
            TestSupport.check(Hooks.wrapped() > 0, "wrap-return: обёртка вызвана");
        } finally {
            Hooks.installSink(null);
        }
    }

    private static ResolvedPoint point(String name, InjectKind kind, int index, RedirectSpec redirect) {
        PointSpec spec = new PointSpec(
                "fixture.ping." + name,
                List.of("client"),
                kind,
                List.of(new Candidate(DOTTED, "ping", "(I)I", List.of())),
                true,
                "fail-load",
                "none",
                List.of("lifecycle"),
                "",
                "",
                redirect,
                null);
        return new ResolvedPoint("fixture.ping." + name, spec, spec.candidates().get(0), "(I)I", kind, redirect, index);
    }

    private static Class<?> load(byte[] original, ResolvedPoint point) throws Exception {
        PointIndex index = PointIndex.of(List.of(point));
        WmTransformer transformer = new WmTransformer(index, false);
        byte[] transformed = transformer.transform(
                null, AdviceExecutionTest.class.getClassLoader(), CLASS_NAME.replace('.', '/'), null, null, original);
        TestSupport.checkNotNull(transformed, "Fixture трансформирован для " + point.pointId());
        SingleClassLoader loader = new SingleClassLoader(DOTTED, transformed);
        Class<?> loaded = loader.loadClass(DOTTED);
        TestSupport.checkEquals(loader, loaded.getClassLoader(), "класс загружен отдельным загрузчиком");
        TestSupport.checkEquals(Object.class, loaded.getSuperclass(), "суперкласс разрешён штатно");
        return loaded;
    }

    private static byte[] resource(String dotted) throws IOException {
        try (InputStream in = AdviceExecutionTest.class.getClassLoader()
                .getResourceAsStream(dotted.replace('.', '/') + ".class")) {
            return in == null ? null : in.readAllBytes();
        }
    }

    /** Грузит ровно один подменённый класс, остальное отдаёт родителю. */
    private static final class SingleClassLoader extends ClassLoader {
        private final String target;
        private final byte[] bytes;

        SingleClassLoader(String target, byte[] bytes) {
            super(AdviceExecutionTest.class.getClassLoader());
            this.target = target;
            this.bytes = bytes;
        }

        @Override
        protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
            if (!name.equals(target)) {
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
