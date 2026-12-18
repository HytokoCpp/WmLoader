// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.stream.Stream;
import net.minecraft.core.BlockPos;
import net.minecraft.world.InteractionHand;
import net.minecraft.world.item.ItemStack;
import net.wmloader.bridge.WmBridge;
import net.wmloader.meta.WmMeta;
import net.wmloader.runtime.EventBus;
import net.wmloader.runtime.EventPayload;

/**
 * Сквозной путь события взаимодействия на настоящем ядре:
 * мод собирается компилятором WrkMine, грузится, привязывает событие из {@code .wmMeta},
 * Java строит payload по именам полей ({@link EventPayload}), публикует {@code EVENT}
 * в кольцо, ядро отдаёт запись обработчику мода — и получает {@code EVENT_RESULT handled=1}.
 *
 * Обратная проверка чисел: обработчик отправляет пришедшие {@code itemId} и {@code hand}
 * командой {@code wml.echo}, и тест сверяет их с тем, что положил в payload. Так видно,
 * что мод получил именно наши значения на своих смещениях, а не «что-то ненулевое».
 */
public final class EventChainTest {

    private static final int EVENT_ID = 101;
    private static final String TYPE = "wmlo9.events/ItemEventPayload";
    private static final int ITEM_ID = 41;
    private static final int HAND = 1;

    public static void main(String[] args) throws Exception {
        Path lib = Path.of(System.getProperty("wmloader.native", "/tmp/wmloader-build/libwmloader.dylib"));
        Path wrkmine = Path.of(System.getenv().getOrDefault("WRKMINE", ""));
        if (!Files.isRegularFile(lib)) {
            System.out.println("EventChainTest: пропуск — нет " + lib);
            System.exit(0);
        }
        if (wrkmine.toString().isBlank() || !Files.isExecutable(wrkmine)) {
            System.out.println("EventChainTest: пропуск — WRKMINE не задан или не исполняемый: '" + wrkmine + "'");
            System.exit(0);
        }

        Path mods = prepareMods(lib);
        WmBridge bridge = WmBridge.open(lib);
        EventBus bus = new EventBus();
        try {
            bridge.createRing(-1);
            bus.bindBridge(bridge);
            int status = bridge.loadAll(mods, WmBridge.LOAD_VERIFY | WmBridge.LOAD_BUILD);
            TestSupport.checkEquals(WmBridge.OK, status,
                    "wml_load_all собрал и загрузил мод (" + bridge.lastErrorText() + ")");
            List<WmBridge.ModInfo> loaded = bridge.mods().stream()
                    .filter(mod -> mod.status() == WmBridge.MOD_LOADED)
                    .toList();
            TestSupport.check(!loaded.isEmpty(), "есть загруженный мод");
            for (WmBridge.ModInfo mod : loaded) {
                System.out.println("  мод: pkg=" + mod.packageName() + " meta v" + mod.metaFormat()
                        + " types=" + mod.typeCount() + " events=" + mod.eventCount());
            }

            WmMeta meta = readMeta(mods);
            WmMeta.Type type = meta.findType(TYPE);
            TestSupport.checkNotNull(type, "тип " + TYPE + " разобран из .wmMeta");
            if (type == null) {
                System.out.println(TestSupport.finish("EventChainTest") == 0 ? "EventChainTest: OK" : "");
                System.exit(1);
            }
            System.out.println("  тип " + type.fqn() + ": size=" + type.size() + " полей " + type.fields().size());
            for (WmMeta.Field field : type.fields()) {
                System.out.println("    " + field.name() + " : " + field.type() + " @" + field.offset()
                        + " (" + field.size() + ")");
            }

            TestSupport.checkEquals(WmBridge.OK, bridge.bindEvent(EVENT_ID, TYPE), "событие привязано к типу");

            EventPayload payload = EventPayload.plan(EVENT_ID, "item.finish-use", type, bridge.layout().maxRecord());
            TestSupport.checkNotNull(payload, "план payload'а построен");
            if (payload == null) {
                System.exit(TestSupport.finish("EventChainTest"));
            }
            byte[] bytes = payload.build(
                    new ItemStack("minecraft:potion", 3),
                    new Object[] {new BlockPos(12, 64, -7), InteractionHand.OFF_HAND},
                    4242L);
            TestSupport.checkEquals(type.size(), bytes.length, "payload размером с тип");

            TestSupport.check(bus.publishEvent(EVENT_ID, bytes), "EVENT ушёл в кольцо ядра");
            long pumped = bridge.pump(5000);
            System.out.println("  wml_pump обработал записей: " + pumped);

            boolean sawEventResult = false;
            Integer handlerItem = null;
            Integer handlerHand = null;
            for (int index = 0; index < 8; index++) {
                WmBridge.Reply reply = bridge.takeReply();
                if (reply == null) {
                    break;
                }
                System.out.println("  запись: kind=0x" + Integer.toHexString(reply.kind())
                        + " seq=" + reply.seq() + " bytes=" + reply.payload().length);
                if (reply.kind() == 0x0101) {
                    ByteBuffer view = ByteBuffer.wrap(reply.payload()).order(ByteOrder.nativeOrder());
                    int handled = view.getInt(8);
                    int eventStatus = view.getInt(12);
                    sawEventResult = true;
                    TestSupport.checkEquals(1, handled, "обработчик мода отработал (status " + eventStatus + ")");
                } else if (reply.kind() == WmBridge.KIND_CALL) {
                    ByteBuffer view = ByteBuffer.wrap(reply.payload()).order(ByteOrder.nativeOrder());
                    int desc = view.getInt(0);
                    handlerItem = (int) view.getLong(8);
                    handlerHand = (int) view.getLong(16);
                    System.out.println("  команда из обработчика: desc=" + desc + " a=" + handlerItem + " b=" + handlerHand);
                    TestSupport.checkEquals(1, desc, "обработчик позвал wml.echo (дескриптор 1)");
                    bridge.complete(reply.seq(), 0, 0);
                }
            }
            TestSupport.check(sawEventResult, "ядро ответило EVENT_RESULT на опубликованное событие");
            TestSupport.checkEquals(ITEM_ID, handlerItem, "мод прочитал номер предмета из payload'а");
            TestSupport.checkEquals(HAND, handlerHand, "мод прочитал руку из payload'а");
            // Команда от мода доходит до Java и закрывается тем же путём, что в игре.
            TestSupport.checkEquals(WmBridge.OK, bridge.barrier(), "барьер перед остановом");
            TestSupport.checkEquals(WmBridge.OK, bridge.unloadAll(), "wml_unload_all");
        } finally {
            bridge.shutdown();
            bridge.close();
        }
        System.exit(TestSupport.finish("EventChainTest"));
    }

    /** Каталог модов: фикстура из java/testdata с подставленным путём к ядру. */
    private static Path prepareMods(Path lib) throws Exception {
        Path target = Files.createTempDirectory("wm-events-");
        Path source = TestSupport.repoRoot().resolve("testdata/eventprobe");
        TestSupport.check(Files.isDirectory(source), "фикстура на месте: " + source);
        try (Stream<Path> walk = Files.walk(source)) {
            for (Path path : walk.toList()) {
                Path destination = target.resolve(source.relativize(path).toString());
                if (Files.isDirectory(path)) {
                    Files.createDirectories(destination);
                    continue;
                }
                Files.createDirectories(destination.getParent());
                String text = Files.readString(path);
                Files.writeString(destination, text.replace("@WMLOADER_LIB@", lib.toAbsolutePath().toString()));
            }
        }
        return target;
    }

    private static WmMeta readMeta(Path mods) throws Exception {
        try (Stream<Path> files = Files.walk(mods)) {
            for (Path file : files.toList()) {
                if (file.getFileName().toString().endsWith(".wmMeta")) {
                    return WmMeta.read(file);
                }
            }
        }
        throw new IllegalStateException("в " + mods + " нет .wmMeta после сборки");
    }
}
