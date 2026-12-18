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
            TestSupport.check(loadStatus != WmBridge.OK, "пустой каталог не может дать загруженных модов");
            TestSupport.checkEquals(0, bridge.modCount(), "реестр модов пуст");

            bridge.shutdown();
            bridge.shutdown();
            TestSupport.check(true, "повторный wml_shutdown не падает");
        } finally {
            bridge.close();
        }

        System.exit(TestSupport.finish("NativeBridgeTest"));
    }
}
