// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.lang.foreign.MemorySegment;
import java.nio.file.Files;
import java.nio.file.Path;
import net.wmloader.bridge.RingLayout;
import net.wmloader.bridge.WmBridge;

/**
 * Мост против настоящего {@code libwmloader.dylib}: ABI, кольцо, публикация, pump, барьер,
 * загрузка модов на пустом каталоге и останов. Никаких заглушек — только реальная библиотека.
 *
 * Путь: {@code -Dwmloader.native=<dylib>} или {@code /tmp/wmloader-build/libwmloader.dylib}.
 */
public final class NativeBridgeTest {

    /** Экспортируемые библиотекой символы wml_* (macOS: nm -gU; иначе пусто). */
    private static java.util.List<String> exportedSymbols(Path lib) {
        try {
            Process process = new ProcessBuilder("nm", "-gU", lib.toString())
                    .redirectErrorStream(true)
                    .start();
            String out = new String(process.getInputStream().readAllBytes());
            if (!process.waitFor(30, java.util.concurrent.TimeUnit.SECONDS)) {
                process.destroyForcibly();
                return java.util.List.of();
            }
            java.util.List<String> names = new java.util.ArrayList<>();
            for (String line : out.split("\n")) {
                String[] parts = line.trim().split("\\s+");
                if (parts.length < 3) {
                    continue;
                }
                String name = parts[2].replaceFirst("^_", "");
                if (name.startsWith("wml_") && !name.startsWith("wml_test_")) {
                    names.add(name);
                }
            }
            return names;
        } catch (Exception e) {
            return java.util.List.of();
        }
    }

    public static void main(String[] args) throws Exception {
        Path lib = Path.of(System.getProperty("wmloader.native", "/tmp/wmloader-build/libwmloader.dylib"));
        if (!Files.isRegularFile(lib)) {
            System.out.println("NativeBridgeTest: пропуск — нет " + lib
                    + " (соберите: cmake -G Ninja -S ../native -B /tmp/wmloader-build && cmake --build /tmp/wmloader-build)");
            System.exit(0);
        }
        System.out.println("dylib: " + lib);

        // #pragma pack(8) без хвостового выравнивания: sizeof(wml_mod_info) == 906
        TestSupport.checkEquals(906, (int) WmBridge.MOD_INFO.byteSize(),
                "wml_mod_info в Java совпадает по размеру с C-структурой");

        // Правило: REQUIRED обязан покрывать всё, что объявлено в заголовке И реально
        // экспортируется библиотекой. Расхождения в обе стороны печатаются как состояния
        // нативной стороны (заголовок опережает сборку / внутренние экспорты), а не как провал.
        java.util.List<String> exported = exportedSymbols(lib);
        java.nio.file.Path header = TestSupport.repoRoot().getParent().resolve("native/include/wmloader/wml_api.h");
        java.util.List<String> declared = new java.util.ArrayList<>();
        if (Files.isRegularFile(header)) {
            for (String raw : Files.readAllLines(header)) {
                String trimmed = raw.strip();
                boolean declaration = trimmed.startsWith("int32_t ")
                        || trimmed.startsWith("void ")
                        || trimmed.startsWith("int64_t ")
                        || trimmed.startsWith("const char");
                if (!declaration || !trimmed.contains("wml_") || !trimmed.contains("(")) {
                    continue;
                }
                int start = trimmed.indexOf("wml_");
                int end = trimmed.indexOf('(', start);
                if (end > start) {
                    declared.add(trimmed.substring(start, end).trim());
                }
            }
        }
        if (!exported.isEmpty()) {
            java.util.List<String> mustHave = new java.util.ArrayList<>(declared);
            mustHave.retainAll(exported);
            java.util.List<String> missing = new java.util.ArrayList<>(mustHave);
            missing.removeAll(java.util.List.of(WmBridge.REQUIRED));
            TestSupport.check(missing.isEmpty(),
                    "все объявленные и собранные wml_* есть в WmBridge.REQUIRED, пропущено: " + missing);

            java.util.List<String> declaredOnly = new java.util.ArrayList<>(declared);
            declaredOnly.removeAll(exported);
            if (!declaredOnly.isEmpty()) {
                System.out.println("NativeBridgeTest: в заголовке есть, в библиотеке нет: " + declaredOnly);
            }
            java.util.List<String> exportedOnly = new java.util.ArrayList<>(exported);
            exportedOnly.removeAll(declared);
            if (!exportedOnly.isEmpty()) {
                System.out.println("NativeBridgeTest: экспорты вне заголовка: " + exportedOnly);
            }
        } else {
            System.out.println("NativeBridgeTest: nm недоступен — сверка символов пропущена");
        }

        WmBridge bridge = WmBridge.open(lib);
        try {
            TestSupport.checkEquals(WmBridge.ABI_VERSION, bridge.abi(), "ABI ядра совпадает с Java");
            System.out.println("build id: " + bridge.buildId() + ", " + bridge.describe());
            TestSupport.check(bridge.buildId().length() >= 8, "build id непустой: " + bridge.buildId());

            RingLayout layout = bridge.createRing(-1);
            System.out.println("ring: " + layout.describe());
            TestSupport.checkEquals(RingLayout.SUPPORTED_VERSION, layout.layoutVersion(), "версия раскладки кольца");
            TestSupport.check(Integer.bitCount(layout.capacityJ2n()) == 1, "ёмкость J2N — степень двойки: " + layout.capacityJ2n());
            TestSupport.check(Integer.bitCount(layout.capacityN2j()) == 1, "ёмкость N2J — степень двойки: " + layout.capacityN2j());
            TestSupport.check(layout.maxRecord() > 0, "maxRecord задан: " + layout.maxRecord());
            TestSupport.check(layout.totalBytes() > 0, "размер блока известен: " + layout.totalBytes());
            TestSupport.check(layout.dataOffsetJ2n() > 0 && layout.dataOffsetN2j() > 0, "смещения данных — из ядра");

            long[] before = bridge.ringStats();
            TestSupport.checkEquals(0, bridge.publish(WmBridge.KIND_TICK, new byte[16], 16), "публикация TICK принята");
            long[] after = bridge.ringStats();
            TestSupport.check(after[6] > before[6], "records_in_j2n вырос: " + before[6] + " -> " + after[6]);
            TestSupport.check(after[4] >= 1, "глубина J2N ненулевая: " + after[4]);

            byte[] tooBig = new byte[layout.maxRecord() + 64];
            TestSupport.checkEquals(-7, bridge.publish(WmBridge.KIND_TICK, tooBig, tooBig.length),
                    "запись больше maxRecord отклонена с WML_ERR_TOO_LARGE");

            long pumped = bridge.pump(2000);
            TestSupport.check(pumped >= 0, "wml_pump отработал, записей " + pumped);
            TestSupport.checkEquals(0, bridge.barrier(), "wml_barrier согласовал кольцо");
            TestSupport.check(bridge.takeReply() == null, "очередь ответов пуста");

            Path emptyMods = Files.createTempDirectory("wm-empty-mods-");
            int loadStatus = bridge.loadAll(emptyMods, WmBridge.LOAD_VERIFY);
            System.out.println("wml_load_all(пустой каталог) = " + loadStatus + " (" + bridge.lastErrorText() + ")");
            // С ядра 2026-12-18 пустой (и отсутствующий) каталог модов — не ошибка: WML_OK
            // и нулевой реестр. Ошибкой остаётся только незагруженный набор при strict.
            TestSupport.check(loadStatus == WmBridge.OK, "пустой каталог модов — не ошибка (WML_OK)");
            TestSupport.checkEquals(0, bridge.modCount(), "реестр модов пуст");

            // wml_execute: прямой путь команды без кольца (описание 1 = wml.echo(a, b))
            int[] status = new int[1];
            long[] value = new long[1];
            int echo = bridge.execute(1, 7L, 3L, status, value);
            System.out.println("wml_execute(1, 7, 3) -> rc=" + echo + " status=" + status[0] + " value=" + value[0]);
            TestSupport.check(echo >= 0 && status[0] == 0, "wml_execute выполнил команду: rc=" + echo);
            TestSupport.checkEquals(10L, value[0], "wml.echo(7, 3) вернул сумму 10");

            // wml_complete: ответ на несуществующую последовательность не должен ронять процесс
            int completed = bridge.complete(999999L, 0, 1L);
            System.out.println("wml_complete(999999) -> " + completed);
            TestSupport.check(completed <= 0 || completed == 0, "wml_complete на неизвестный seq не падает (код " + completed + ")");

            bridge.shutdown();
            bridge.shutdown();
            TestSupport.check(true, "повторный wml_shutdown не падает");
        } finally {
            bridge.close();
        }

        System.exit(TestSupport.finish("NativeBridgeTest"));
    }
}
