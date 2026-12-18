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
    private final Map<String, List<ResolvedPoint>> byMethod = new HashMap<>();

    private PointIndex() {
    }

    public static PointIndex of(Iterable<ResolvedPoint> points) {
        PointIndex index = new PointIndex();
        Map<String, List<ResolvedPoint>> grouped = new HashMap<>();
        for (ResolvedPoint point : points) {
            grouped.computeIfAbsent(point.className(), key -> new java.util.ArrayList<>()).add(point);
            index.byMethod
                    .computeIfAbsent(methodKey(point.className(), point.methodName(), point.actualDesc()), key -> new java.util.ArrayList<>())
                    .add(point);
        }
        for (Map.Entry<String, List<ResolvedPoint>> entry : grouped.entrySet()) {
            index.byClass.put(entry.getKey(), List.copyOf(entry.getValue()));
        }
        // порядок применения к одному методу: вход, затем обёртка результата, затем выход
        for (Map.Entry<String, List<ResolvedPoint>> entry : index.byMethod.entrySet()) {
            entry.getValue().sort(java.util.Comparator.comparingInt(p -> p.actualKind().ordinal()));
            index.byMethod.put(entry.getKey(), List.copyOf(entry.getValue()));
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

    public List<ResolvedPoint> forMethod(String className, String name, String desc) {
        return byMethod.getOrDefault(methodKey(className, name, desc), List.of());
    }

    public int methodCount() {
        return byMethod.size();
    }

    public int pointCount() {
        return byMethod.values().stream().mapToInt(List::size).sum();
    }

    public int size() {
        return byMethod.values().stream().mapToInt(List::size).sum();
    }

    public Set<String> classes() {
        return byClass.keySet();
    }

    private static String methodKey(String className, String name, String desc) {
        return className + "#" + name + desc;
    }
}
