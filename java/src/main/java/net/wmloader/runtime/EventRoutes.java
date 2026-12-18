// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.runtime;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.atomic.AtomicLong;
import java.util.stream.Stream;
import net.wmloader.bridge.WmBridge;
import net.wmloader.meta.WmMeta;
import net.wmloader.profile.ResolutionReport;
import net.wmloader.profile.ResolvedPoint;

/**
 * События взаимодействий: точки профиля, которые уже резолвятся
 * ({@code item.use}, {@code block.attack}, {@code player.interact-on} …), публикуются в
 * нативное ядро записью {@code EVENT}.
 *
 * Номер события и тип его значения — данные: номер из {@code wmloader.json} ({@code events}),
 * тип и его поля — из {@code .wmMeta} того мода, который объявил событие. Поэтому ни одна
 * точка не «вшита» в код: непрофильная сборка игры останется без точки, а мод со своим
 * payload'ом получит его поля по именам (см. {@link EventPayload}).
 */
public final class EventRoutes {

    /** Привязка события из конфига: номер, тип значения и точка профиля. */
    public record Binding(int id, String fqn, String point) {
    }

    private record Route(Binding binding, ResolvedPoint resolved, EventPayload payload) {
    }

    private final EventBus bus;
    private final List<Route> routes;
    private final AtomicLong published = new AtomicLong();
    private final Map<Integer, AtomicLong> perEvent = new LinkedHashMap<>();

    private EventRoutes(EventBus bus, List<Route> routes) {
        this.bus = bus;
        this.routes = routes;
    }

    public long published() {
        return published.get();
    }

    public int size() {
        return routes.size();
    }

    /**
     * Строит маршруты по конфигу и мете. Возвращает {@code null}, если публиковать нечего.
     * Пропуски называются в журнале построчно: молча неработающее событие — худший вид дефекта.
     */
    public static EventRoutes build(
            WmBridge bridge, EventBus bus, Path modsDir, List<Binding> bindings, ResolutionReport report) {
        if (bridge == null || bindings.isEmpty()) {
            return null;
        }
        int maxRecord = bridge.layout() == null ? 64 * 1024 : bridge.layout().maxRecord();
        Map<String, WmMeta> metas = readMeta(modsDir);
        List<Route> routes = new ArrayList<>();
        for (Binding binding : bindings) {
            if (binding.point() == null || binding.point().isBlank()) {
                continue;
            }
            ResolvedPoint resolved = report.resolved().get(binding.point());
            if (resolved == null) {
                WmLog.warn("событие " + binding.id() + " (" + binding.fqn() + "): точка '"
                        + binding.point() + "' в этой сборке игры не резолвится — публиковать не из чего");
                continue;
            }
            String owner = null;
            WmMeta.Type type = null;
            for (Map.Entry<String, WmMeta> entry : metas.entrySet()) {
                WmMeta.Type found = entry.getValue().findType(binding.fqn());
                if (found != null) {
                    owner = entry.getKey();
                    type = found;
                    break;
                }
            }
            if (type == null) {
                WmLog.warn("событие " + binding.id() + ": тип " + binding.fqn()
                        + " не объявлен ни в одном .wmMeta каталога " + modsDir + " — публиковать нечего");
                continue;
            }
            EventPayload payload = EventPayload.plan(binding.id(), binding.point(), type, maxRecord);
            if (payload == null) {
                WmLog.warn("событие " + binding.id() + ": тип " + binding.fqn() + " пустой или больше записи кольца ("
                        + type.size() + "+8 > " + maxRecord + ")");
                continue;
            }
            routes.add(new Route(binding, resolved, payload));
            WmLog.info("событие " + binding.id() + " ← " + binding.point() + " (" + resolved.candidate().className()
                    + "#" + resolved.methodName() + "), тип " + binding.fqn() + " " + type.size() + " байт из "
                    + owner + ", заполняем поля: " + String.join(",", payload.filledNames()));
        }
        if (routes.isEmpty()) {
            return null;
        }
        EventRoutes matrix = new EventRoutes(bus, List.copyOf(routes));
        for (Route route : routes) {
            matrix.perEvent.put(route.binding().id(), new AtomicLong());
        }
        return matrix;
    }

    /** Подписать маршруты на точки: способ захвата аргументов берётся из профиля. */
    public void bind() {
        for (Route route : routes) {
            ResolvedPoint resolved = route.resolved();
            String capture = resolved.spec().capture();
            int index = resolved.index();
            if ("args".equals(capture)) {
                bus.bindEnterArgs(index, (self, args) -> publish(route, self, args));
            } else if ("this".equals(capture)) {
                bus.bindEnterWithSelf(index, self -> publish(route, self, null));
            } else {
                bus.bindEnter(index, () -> publish(route, null, null));
            }
        }
        WmLog.info("маршрутов событий: " + routes.size() + " ("
                + String.join(", ", routes.stream().map(route -> route.binding().point()).toList()) + ")");
    }

    private void publish(Route route, Object self, Object[] args) {
        try {
            byte[] payload = route.payload().build(self, args, bus.ticks());
            if (bus.publishEvent(route.binding().id(), payload)) {
                long count = published.incrementAndGet();
                AtomicLong counter = perEvent.get(route.binding().id());
                long eventCount = counter == null ? 0 : counter.incrementAndGet();
                if (eventCount <= 3) {
                    WmLog.info("событие " + route.binding().point() + " → id " + route.binding().id() + ", "
                            + payload.length + " байт, поля: " + describe(route));
                }
                if (count % 1000 == 0) {
                    WmLog.fine("событий опубликовано: " + count);
                }
            }
        } catch (Throwable t) {
            // обработчик мода падать не должен, но и Java-сторона не имеет права уронить игру
            WmLog.warn("событие " + route.binding().point() + " не опубликовано: " + t);
        }
    }

    private static String describe(Route route) {
        return route.payload().typeFqn() + " [" + String.join(",", route.payload().filledNames()) + "]";
    }

    /** {@code .wmMeta} всех модов каталога: имя каталога → разобранная мета. */
    private static Map<String, WmMeta> readMeta(Path modsDir) {
        Map<String, WmMeta> metas = new LinkedHashMap<>();
        try (Stream<Path> entries = Files.list(modsDir)) {
            for (Path entry : entries.sorted().toList()) {
                if (!Files.isDirectory(entry)) {
                    continue;
                }
                try (Stream<Path> files = Files.list(entry)) {
                    for (Path file : files.sorted().toList()) {
                        if (!file.getFileName().toString().endsWith(".wmMeta")) {
                            continue;
                        }
                        try {
                            metas.put(entry.getFileName() + "/" + file.getFileName(), WmMeta.read(file));
                        } catch (IOException e) {
                            WmLog.warn("мета " + file + " не прочитана: " + e.getMessage());
                        }
                    }
                }
            }
        } catch (IOException e) {
            WmLog.warn("каталог модов " + modsDir + " не прочитан: " + e.getMessage());
        }
        return metas;
    }

    /** Для отчёта и журнала: какие события и сколько раз ушли. */
    public String describe() {
        StringBuilder text = new StringBuilder("маршрутов " + routes.size() + ", публикаций " + published.get());
        perEvent.forEach((id, count) -> text.append(", ").append(id).append(':').append(count.get()));
        return text.toString();
    }
}
