// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.stream.Stream;
import net.wmloader.bridge.WmBridge;

/**
 * Сквозной путь событий через настоящее ядро: сборка мода компилятором WrkMine, загрузка
 * ({@code wml_load_all}), публикация {@code EVENT} в кольцо, {@code wml_pump}, чтение
 * {@code EVENT_RESULT} из обратного кольца.
 *
 * Требует собранный {@code libwmloader.dylib} и компилятор WrkMine в PATH; иначе тест
 * помечает себя пропущенным с внятной причиной, а не «зелёным».
 */
public final class NativeEventTest {

    public static void main(String[] args) throws Exception {
        Path lib = Path.of(System.getProperty("wmloader.native", "/tmp/wmloader-build/libwmloader.dylib"));
        Path wrkmine = Path.of(System.getenv().getOrDefault("WRKMINE", ""));
        if (!Files.isRegularFile(lib)) {
            System.out.println("NativeEventTest: пропуск — нет " + lib);
            System.exit(0);
        }
        if (wrkmine.toString().isBlank() || !Files.isExecutable(wrkmine)) {
            System.out.println("NativeEventTest: пропуск — WRKMINE не задан или не исполняемый: '" + wrkmine + "'");
            System.exit(0);
        }

        Path mods = prepareMods();
        WmBridge bridge = WmBridge.open(lib);
        try {
            bridge.createRing(-1);
            int status = bridge.loadAll(mods, WmBridge.LOAD_VERIFY | WmBridge.LOAD_BUILD);
            TestSupport.checkEquals(WmBridge.OK, status, "wml_load_all собрал и загрузил хотя бы один мод (" + bridge.lastErrorText() + ")");
            TestSupport.check(bridge.modCount() >= 1, "реестр модов непуст: " + bridge.modCount());

            List<WmBridge.ModInfo> loaded = bridge.mods().stream()
                    .filter(mod -> mod.status() == WmBridge.MOD_LOADED)
                    .toList();
            TestSupport.check(!loaded.isEmpty(), "есть загруженные моды");
            for (WmBridge.ModInfo mod : loaded) {
                System.out.println("  загружен: pkg=" + mod.packageName() + " mod=" + mod.modName()
                        + " meta v" + mod.metaFormat() + " callAbi=" + mod.callAbi()
                        + " types=" + mod.typeCount() + " events=" + mod.eventCount());
                TestSupport.check(mod.metaFormat() >= 2, "формат меты распознан: v" + mod.metaFormat());
            }
            TestSupport.check(loaded.stream().anyMatch(mod -> mod.metaFormat() == 3),
                    "новый компилятор даёт WMTA/3, и Java-сторона его принимает");

            // привязка события: либо успех, либо внятный отказ «нет обработчиков»
            int bind = bridge.bindEvent(1, "org.wmloader.api/GameEvent");
            System.out.println("wml_bind_event -> " + bind + " (" + bridge.lastErrorText() + ")");
            TestSupport.check(bind == WmBridge.OK || bind == -12,
                    "привязка события отвечает OK либо WML_ERR_META с текстом, получено " + bind);

            // публикация события: payload GameEvent {i32 kind; i64 value; i32 cancelled}
            ByteBuffer payload = ByteBuffer.allocate(16).order(ByteOrder.nativeOrder());
            payload.putInt(0, 1);
            payload.putLong(4, 41L);
            byte[] record = new byte[8 + 16];
            record[0] = 1; // eventId = 1 (LE)
            record[4] = 16; // payloadBytes = 16 (LE)
            System.arraycopy(payload.array(), 0, record, 8, 16);

            TestSupport.checkEquals(WmBridge.OK, bridge.publish(WmBridge.KIND_EVENT, record, record.length),
                    "EVENT принят в кольцо");
            long pumped = bridge.pump(5000);
            System.out.println("wml_pump обработал записей: " + pumped);

            boolean sawEventResult = false;
            for (int i = 0; i < 8; i++) {
                WmBridge.Reply reply = bridge.takeReply();
                if (reply == null) {
                    break;
                }
                System.out.println("  ответ: kind=0x" + Integer.toHexString(reply.kind())
                        + " seq=" + reply.seq() + " bytes=" + reply.payload().length);
                if (reply.kind() == 0x0101) {
                    sawEventResult = true;
                    byte[] data = reply.payload();
                    TestSupport.check(data.length >= 16, "EVENT_RESULT несёт {eventId, cancelled, handled, status}");
                    java.nio.ByteBuffer view = java.nio.ByteBuffer.wrap(data).order(ByteOrder.nativeOrder());
                    int eventId = view.getInt(0);
                    int handled = view.getInt(8);
                    int eventStatus = view.getInt(12);
                    System.out.println("  EVENT_RESULT: eventId=" + eventId + " handled=" + handled + " status=" + status);
                    TestSupport.checkEquals(1, eventId, "EVENT_RESULT про наше событие");
                    TestSupport.check(handled >= 1, "обработчик мода действительно вызван: handled=" + handled
                            + ", status=" + eventStatus);
                }
            }
            TestSupport.check(sawEventResult, "ядро ответило EVENT_RESULT на опубликованное событие");

            TestSupport.checkEquals(WmBridge.OK, bridge.barrier(), "барьер перед остановом");
            TestSupport.checkEquals(WmBridge.OK, bridge.unloadAll(), "wml_unload_all");
        } finally {
            bridge.shutdown();
            bridge.close();
        }

        System.exit(TestSupport.finish("NativeEventTest"));
    }

    /** Каталог модов: свой пробный мод + публичный API из native/api (только чтение). */
    private static Path prepareMods() throws Exception {
        Path target = Files.createTempDirectory("wm-mods-");
        copyRecursive(TestSupport.repoRoot().resolve("testdata/probemod"), target);
        Path api = TestSupport.repoRoot().getParent().resolve("native/api/org.wmloader.api");
        if (Files.isDirectory(api)) {
            copyRecursive(api, target.resolve("org.wmloader.api"));
        } else {
            System.out.println("NativeEventTest: нет " + api + " — мод останется без зависимости org.wmloader.api");
        }
        return target;
    }

    private static void copyRecursive(Path from, Path to) throws Exception {
        try (Stream<Path> walk = Files.walk(from)) {
            for (Path path : walk.toList()) {
                Path destination = to.resolve(from.relativize(path).toString());
                if (Files.isDirectory(path)) {
                    Files.createDirectories(destination);
                } else {
                    Files.createDirectories(destination.getParent());
                    Files.copy(path, destination, java.nio.file.StandardCopyOption.REPLACE_EXISTING);
                }
            }
        }
    }
}
