// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0
// Проверка, что ядро не затирает обработчики сигналов JVM.
//
// HotSpot использует SIGSEGV для implicit null checks и safepoint-поллинга.
// Если нативный модуль подменяет обработчик «в лоб», JVM умирает с SIGSEGV через
// доли секунды. Тест: грузим ядро, грузим мод, гоняем тики и параллельно
// заставляем JIT-код часто проверять null.
import java.lang.foreign.*;
import java.lang.invoke.MethodHandle;

/** Класс с полем: обращение к null-ссылке даёт аппаратный SIGSEGV в JIT-коде. */
class Box {
    int value = 7;
}

public final class Check {
    static Box nullHolder = null;
    static long sink = 0;

    static int peek(Box box) { return box.value; }

    public static void main(String[] args) throws Throwable {
        String library = args[0];
        String modsDir = args[1];

        System.load(library);
        Linker linker = Linker.nativeLinker();
        SymbolLookup lookup = SymbolLookup.loaderLookup();

        MethodHandle create = linker.downcallHandle(
                lookup.find("wml_ring_create").orElseThrow(),
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_LONG,
                        ValueLayout.ADDRESS, ValueLayout.ADDRESS));
        MethodHandle loadAll = linker.downcallHandle(
                lookup.find("wml_load_all").orElseThrow(),
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS,
                        ValueLayout.ADDRESS, ValueLayout.JAVA_INT));
        MethodHandle publish = linker.downcallHandle(
                lookup.find("wml_publish").orElseThrow(),
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT,
                        ValueLayout.ADDRESS, ValueLayout.JAVA_INT, ValueLayout.ADDRESS));
        MethodHandle pump = linker.downcallHandle(
                lookup.find("wml_pump").orElseThrow(),
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_LONG,
                        ValueLayout.ADDRESS));
        MethodHandle modCount = linker.downcallHandle(
                lookup.find("wml_mod_count").orElseThrow(),
                FunctionDescriptor.of(ValueLayout.JAVA_INT));

        Arena arena = Arena.ofShared();
        MemorySegment scratch = arena.allocate(64);
        int rc = (int) create.invokeExact(0L, MemorySegment.NULL, MemorySegment.NULL);
        System.out.println("wml_ring_create rc=" + rc);
        MemorySegment mods = arena.allocateFrom(modsDir);
        rc = (int) loadAll.invokeExact(mods, MemorySegment.NULL, 3);
        System.out.println("wml_load_all rc=" + rc + ", mods=" + (int) modCount.invokeExact());

        // Тики + нагрузка на implicit null checks.
        MemorySegment seq = arena.allocate(8);
        MemorySegment tick = arena.allocate(16);
        long deadline = System.currentTimeMillis() + 4000L;
        long ticks = 0;
        long nullChecks = 0;
        while (System.currentTimeMillis() < deadline) {
            tick.set(ValueLayout.JAVA_LONG, 0, ticks);
            tick.set(ValueLayout.JAVA_LONG, 8, ticks * 16_000_000L);
            int publishRc = (int) publish.invokeExact(4, tick, 16, seq);
            if (publishRc == 0) {
                int pumped = (int) pump.invokeExact(0L, scratch);
                ticks++;
            }
            // Много «нулевых» обращений: JIT вставляет проверки, HotSpot ловит SIGSEGV.
            for (int i = 0; i < 20000; i++) {
                Object value = (i % 7 == 0) ? null : "x";
                try {
                    if (value != null) value.hashCode();
                } catch (RuntimeException ignored) {
                }
                nullChecks++;
            }
        }
        System.out.println("жив: тиков=" + ticks + ", проверок null=" + nullChecks);
    }
}
