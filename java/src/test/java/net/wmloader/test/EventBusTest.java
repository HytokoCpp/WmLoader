// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.lang.foreign.Arena;
import java.lang.foreign.MemorySegment;
import net.wmloader.bridge.RingBuffer;
import net.wmloader.runtime.EventBus;

/** Шина: тик публикуется в кольцо J2N, ответы натива вычитываются в N2J, переполнение не бросает. */
public final class EventBusTest {

    public static void main(String[] args) {
        try (Arena arena = Arena.ofShared()) {
            MemorySegment j2nBlock = arena.allocate(RingBuffer.HDR_SIZE + 4096, 8);
            MemorySegment n2jBlock = arena.allocate(RingBuffer.HDR_SIZE + 4096, 8);
            RingBuffer.initHeader(j2nBlock, 0, 4096, 512);
            RingBuffer.initHeader(n2jBlock, 0, 4096, 512);
            RingBuffer j2n = new RingBuffer(j2nBlock, 0);
            RingBuffer n2j = new RingBuffer(n2jBlock, 0);

            EventBus bus = new EventBus();
            TestSupport.check(!bus.hasNativeRings(), "до привязки колец шина работает без натива");
            bus.publishTick();
            TestSupport.check(bus.stats().contains("тиков 1"), "тик учтён без нативных колец: " + bus.stats());

            bus.bindRings(j2n, n2j);
            TestSupport.check(bus.hasNativeRings(), "кольца привязаны");
            bus.publishTick();
            bus.publishTick();

            RingBuffer.Message message = j2n.poll();
            TestSupport.checkNotNull(message, "запись тика в J2N");
            TestSupport.checkEquals(EventBus.KIND_TICK, message.kind(), "тип записи TICK");
            TestSupport.checkEquals(16, message.payloadLength(), "payload тика — 16 байт (tick, nanos)");
            j2n.release(message);

            byte[] n2jPayload = new byte[] {1, 2, 3, 4};
            TestSupport.check(n2j.publish(EventBus.KIND_REPLY, 0, n2jPayload, 0, n2jPayload.length), "ответ натива записан");
            TestSupport.checkEquals(1, bus.drainReplies(8), "ответ вычитан с бюджетом");
            TestSupport.checkEquals(0, bus.drainReplies(8), "повторное вычитывание пусто");

            int published = 0;
            while (j2n.publish(EventBus.KIND_TICK, 0, new byte[16], 0, 16)) {
                published++;
                TestSupport.check(published < 500, "кольцо заполняется конечно");
            }
            bus.publishTick();
            TestSupport.check(j2n.droppedRecords() > 0, "при полном кольце тик отброшен без исключения");
            TestSupport.check(bus.stats().contains("нативных колец нет") == false, "stats знает про кольца");
        }
        System.exit(TestSupport.finish("EventBusTest"));
    }
}
