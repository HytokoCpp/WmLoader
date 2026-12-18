package net.wmloader.transform;

import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import net.wmloader.profile.InjectKind;
import net.wmloader.profile.ResolvedPoint;

/**
 * Обратный индекс «класс -> точки». Трансформер не читает классы, которых нет в индексе:
 * из ~11 тысяч классов игры нас интересуют единицы.
 */
public final class PointIndex {

    private final Map<String, List<ResolvedPoint>> byClass = new HashMap<>();
    private final Map<String, ResolvedPoint> byMethod = new HashMap<>();

    private PointIndex() {
    }

    public static PointIndex of(Iterable<ResolvedPoint> points) {
        PointIndex index = new PointIndex();
        Map<String, List<ResolvedPoint>> grouped = new HashMap<>();
        for (ResolvedPoint point : points) {
            grouped.computeIfAbsent(point.className(), key -> new java.util.ArrayList<>()).add(point);
            index.byMethod.put(methodKey(point.className(), point.methodName(), point.actualDesc()), point);
        }
        for (Map.Entry<String, List<ResolvedPoint>> entry : grouped.entrySet()) {
            index.byClass.put(entry.getKey(), List.copyOf(entry.getValue()));
        }
        return index;
    }

    public static Set<InjectKind> supportedKinds() {
        return Set.of(
                InjectKind.ADVICE_ENTER,
                InjectKind.ADVICE_EXIT,
                InjectKind.WRAP_RETURN,
                InjectKind.REDIRECT_CALL);
    }

    public List<ResolvedPoint> forClass(String className) {
        return byClass.get(className);
    }

    public ResolvedPoint forMethod(String className, String name, String desc) {
        return byMethod.get(methodKey(className, name, desc));
    }

    public int size() {
        return byMethod.size();
    }

    public Set<String> classes() {
        return byClass.keySet();
    }

    private static String methodKey(String className, String name, String desc) {
        return className + "#" + name + desc;
    }
}
