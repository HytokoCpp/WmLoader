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
 * Честная проверка инъекции: трансформируем класс, загружаем его в отдельный загрузчик и вызываем
 * метод. Так проверяется не «байты похожи», а то, что JVM приняла байткод и advice действительно сработал.
 */
public final class AdviceExecutionTest {

    private static final int POINT_INDEX = 7;

    public static void main(String[] args) throws Exception {
        String className = "wmfixture.Fixture";
        String dotted = "wmfixture.Fixture";

        PointSpec spec = new PointSpec(
                "fixture.ping",
                List.of("client"),
                InjectKind.ADVICE_ENTER,
                List.of(new Candidate(dotted, "ping", "(I)I", List.of())),
                true,
                "fail-load",
                "none",
                List.of("lifecycle"),
                "",
                "",
                null,
                null);
        ResolvedPoint point = new ResolvedPoint(
                "fixture.ping", spec, spec.candidates().get(0), "(I)I", InjectKind.ADVICE_ENTER, null, POINT_INDEX);

        PointIndex index = PointIndex.of(List.of(point));
        WmTransformer transformer = new WmTransformer(index, false);

        byte[] original = resource(className);
        TestSupport.checkNotNull(original, "класс Fixture найден в classpath");

        byte[] transformed = transformer.transform(null, AdviceExecutionTest.class.getClassLoader(),
                className.replace('.', '/'), null, null, original);
        TestSupport.checkNotNull(transformed, "Fixture трансформирован");

        long before = Hooks.countOf(POINT_INDEX);
        SingleClassLoader fixtureLoader = new SingleClassLoader(className, transformed);
        Class<?> loaded = fixtureLoader.loadClass(className);
        TestSupport.checkEquals(fixtureLoader, loaded.getClassLoader(), "класс загружен отдельным загрузчиком");
        TestSupport.checkEquals(Object.class, loaded.getSuperclass(), "суперкласс разрешён штатно");

        Object result = loaded.getMethod("ping", int.class).invoke(null, 41);
        TestSupport.checkEquals(42, result, "поведение метода сохранено");
        TestSupport.checkEquals(before + 1, Hooks.countOf(POINT_INDEX), "advice сработал ровно один раз");

        Object instance = loaded.getDeclaredConstructor().newInstance();
        Object bump = loaded.getMethod("bump", int.class).invoke(instance, 21);
        TestSupport.checkEquals(42, bump, "метод без точки работает как раньше");
        TestSupport.checkEquals(before + 1, Hooks.countOf(POINT_INDEX), "advice не задел метод вне точек");

        System.exit(TestSupport.finish("AdviceExecutionTest"));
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
