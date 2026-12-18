// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.runtime;

import java.util.concurrent.atomic.AtomicLong;
import java.util.concurrent.atomic.AtomicLongArray;

/**
 * Точки входа, которые вызывает инъецированный байткод. Это единственный класс, на который
 * ссылаются трансформированные классы игры, поэтому он обязан быть пуленепробиваемым:
 * любое исключение отсюда уронит игру внутри чужого метода.
 *
 * В M1 — счётчики и трассировка; в M2 сюда встанет публикация событий в кольцо (WMLO-3).
 */
public final class Hooks {

    /** Внутреннее имя владельца для байткода — держим в одном месте с трансформером. */
    public static final String OWNER = "net/wmloader/runtime/Hooks";

    private static final AtomicLong TOTAL = new AtomicLong();
    private static final AtomicLongArray PER_POINT = new AtomicLongArray(256);
    private static final AtomicLong EXITS = new AtomicLong();
    private static final AtomicLongArray EXITS_PER_POINT = new AtomicLongArray(256);
    private static final AtomicLong WRAPPED = new AtomicLong();
    private static final AtomicLong FIELD_GETS = new AtomicLong();
    private static final AtomicLong FIELD_SETS = new AtomicLong();
    private static volatile boolean trace;
    private static volatile EventSink sink;

    private Hooks() {
    }

    /** Приёмник событий: подключается ядром, когда нативный мост готов (M2). */
    public interface EventSink {
        void onPoint(int pointIndex);

        default void onPointExit(int pointIndex) {
        }

        /** Вернуть подменённое значение или то же самое. */
        default Object onWrap(int pointIndex, Object value) {
            return value;
        }

        /** Прочитанное поле; вернуть ненулевое, чтобы подменить значение. */
        default Object onFieldGet(int pointIndex, Object owner) {
            return null;
        }

        default void onFieldSet(int pointIndex, Object owner, Object value) {
        }

        default void onPointWithSelf(int pointIndex, Object self) {
            onPoint(pointIndex);
        }

        default void onPointExitWithSelf(int pointIndex, Object self) {
            onPointExit(pointIndex);
        }

        /** Вход метода вместе с аргументами: нужен точкам вида {@code item.use} (Level, Player, hand). */
        default void onPointArgs(int pointIndex, Object self, Object[] args) {
            onPointWithSelf(pointIndex, self);
        }
    }

    public static void installSink(EventSink eventSink) {
        sink = eventSink;
    }

    public static void setTrace(boolean enabled) {
        trace = enabled;
    }

    public static void enter(int pointIndex) {
        try {
            TOTAL.incrementAndGet();
            if (pointIndex >= 0 && pointIndex < PER_POINT.length()) {
                PER_POINT.incrementAndGet(pointIndex);
            }
            EventSink current = sink;
            if (current != null) {
                current.onPoint(pointIndex);
            }
            if (trace) {
                System.out.println("[WmLoader] point " + pointIndex + " hit");
            }
        } catch (Throwable ignored) {
            // вызов из чужого метода: не имеем права порождать исключения
        }
    }

    /** Advice на вход метода с получателем: нужен точкам вроде buildContents. */
    public static void enterThis(int pointIndex, Object self) {
        try {
            TOTAL.incrementAndGet();
            if (pointIndex >= 0 && pointIndex < PER_POINT.length()) {
                PER_POINT.incrementAndGet(pointIndex);
            }
            EventSink current = sink;
            if (current != null) {
                current.onPointWithSelf(pointIndex, self);
            }
        } catch (Throwable ignored) {
            // из чужого метода исключения не выпускаем
        }
    }

    /**
     * Advice на вход метода с аргументами: {@code capture: args} в профиле.
     * {@code self} — получатель или {@code null} у статического метода.
     */
    public static void enterArgs(int pointIndex, Object self, Object[] args) {
        try {
            TOTAL.incrementAndGet();
            if (pointIndex >= 0 && pointIndex < PER_POINT.length()) {
                PER_POINT.incrementAndGet(pointIndex);
            }
            EventSink current = sink;
            if (current != null) {
                current.onPointArgs(pointIndex, self, args);
            }
        } catch (Throwable ignored) {
            // из чужого метода исключения не выпускаем
        }
    }

    /** Advice на выход метода с получателем. */
    public static void exitThis(int pointIndex, Object self) {
        try {
            EXITS.incrementAndGet();
            if (pointIndex >= 0 && pointIndex < EXITS_PER_POINT.length()) {
                EXITS_PER_POINT.incrementAndGet(pointIndex);
            }
            EventSink current = sink;
            if (current != null) {
                current.onPointExitWithSelf(pointIndex, self);
            }
        } catch (Throwable ignored) {
            // из чужого метода исключения не выпускаем
        }
    }

    /** Advice на выход метода. */
    public static void exit(int pointIndex) {
        try {
            EXITS.incrementAndGet();
            if (pointIndex >= 0 && pointIndex < EXITS_PER_POINT.length()) {
                EXITS_PER_POINT.incrementAndGet(pointIndex);
            }
            EventSink current = sink;
            if (current != null) {
                current.onPointExit(pointIndex);
            }
        } catch (Throwable ignored) {
            // из чужого метода исключения не выпускаем
        }
    }

    /**
     * Обёртка возвращаемого значения: пока шины нет — значение проходит без изменений.
     * ВозвращаемObject, а не значение, потому что точка может быть любой по типу.
     */
    public static Object wrap(int pointIndex, Object value) {
        try {
            WRAPPED.incrementAndGet();
            EventSink current = sink;
            return current == null ? value : current.onWrap(pointIndex, value);
        } catch (Throwable ignored) {
            return value;
        }
    }

    /**
     * Хендлер fallback-подмены: регистрация контента и последующий настоящий {@code freeze()}.
     * Нужен только если основная точка {@code registry.before-freeze} не нашлась в jar.
     */
    public static void beforeBootstrapFreeze() {
        net.wmloader.registry.RegistryBridge.runForBootstrap();
    }

    /** Чтение поля: значение возвращается без изменений, если приёмник не установлен. */
    public static Object fieldGet(int pointIndex, Object owner) {
        try {
            FIELD_GETS.incrementAndGet();
            EventSink current = sink;
            return current == null ? null : current.onFieldGet(pointIndex, owner);
        } catch (Throwable ignored) {
            return null;
        }
    }

    /** Запись поля: приёмник видит пару «владелец, значение» до фактической записи. */
    public static void fieldSet(int pointIndex, Object owner, Object value) {
        try {
            FIELD_SETS.incrementAndGet();
            EventSink current = sink;
            if (current != null) {
                current.onFieldSet(pointIndex, owner, value);
            }
        } catch (Throwable ignored) {
            // из чужого метода исключения не выпускаем
        }
    }

    public static long fieldGets() {
        return FIELD_GETS.get();
    }

    public static long fieldSets() {
        return FIELD_SETS.get();
    }

    public static long exits() {
        return EXITS.get();
    }

    public static long wrapped() {
        return WRAPPED.get();
    }

    public static long total() {
        return TOTAL.get();
    }

    public static long countOf(int pointIndex) {
        return pointIndex >= 0 && pointIndex < PER_POINT.length() ? PER_POINT.get(pointIndex) : 0L;
    }

    public static long[] snapshot() {
        long[] copy = new long[PER_POINT.length()];
        for (int i = 0; i < copy.length; i++) {
            copy[i] = PER_POINT.get(i);
        }
        return copy;
    }
}
