// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.lang.foreign.Arena;
import java.lang.foreign.MemorySegment;
import net.wmloader.bridge.RingBuffer;

/** Кольцо по раскладке WMLO-3: публикация, чтение, перенос, переполнение и отброс. */
public final class RingBufferTest {

    private static final int CAPACITY = 1024;
    private static final int MAX_RECORD = 256;

    public static void main(String[] args) {
        try (Arena arena = Arena.ofShared()) {
            MemorySegment block = arena.allocate(RingBuffer.HDR_SIZE + CAPACITY, 8);
            RingBuffer.initHeader(block, 0, CAPACITY, MAX_RECORD);
            RingBuffer ring = new RingBuffer(block, 0);

            TestSupport.checkEquals(CAPACITY, ring.capacity(), "capacity из заголовка");
            TestSupport.checkEquals(0L, ring.head(), "head стартует с нуля");
            TestSupport.checkEquals(0L, ring.tail(), "tail стартует с нуля");

            byte[] payload = new byte[] {1, 2, 3, 4, 5};
            TestSupport.check(ring.publish(0x0001, 0, payload, 0, payload.length), "первая запись принята");
            RingBuffer.Message first = ring.poll();
            TestSupport.checkNotNull(first, "запись читается");
            TestSupport.checkEquals(0x0001, first.kind(), "kind записи");
            TestSupport.check(first.payloadLength() >= payload.length, "payloadLength покрывает полезную нагрузку");
            TestSupport.checkEquals(5, ring.copyPayload(first, payload.length)[4], "содержимое payload");
            TestSupport.checkEquals(0L, ring.tail(), "tail не двигается до release");
            ring.release(first);
            TestSupport.checkEquals(ring.head(), ring.tail(), "после release буфер пуст");
            TestSupport.check(ring.poll() == null, "пустой буфер не отдаёт записей");

            TestSupport.check(!ring.publish(0x0002, 0, new byte[MAX_RECORD + 32], 0, MAX_RECORD + 32),
                    "запись больше maxRecord отклоняется");
            TestSupport.checkEquals(1L, ring.droppedRecords(), "отброс учтён");

            // перенос через край: много мелких записей в кольце, где помещается немного
            int sent = 0;
            while (ring.publish(0x0003, 0, new byte[40], 0, 40)) {
                sent++;
                TestSupport.check(sent < 1000, "кольцо заполняется за конечное число записей");
            }
            TestSupport.check(ring.freeBytes() < 256, "свободное место меньше maxRecord: " + ring.freeBytes());

            int received = 0;
            RingBuffer.Message message;
            while ((message = ring.poll()) != null) {
                TestSupport.checkEquals(0x0003, message.kind(), "порядок записей не нарушен");
                ring.release(message);
                received++;
            }
            TestSupport.checkEquals(sent, received, "все принятые записи прочитаны");
            TestSupport.checkEquals(ring.head(), ring.tail(), "буфер пуст после вычитывания");
            TestSupport.checkEquals((long) sent + 1, ring.recordsIn(), "recordsIn считает только принятые записи");

            // после опустошения кольцо снова работоспособно (маркер переноса не блокирует)
            TestSupport.check(ring.publish(0x0004, 1, payload, 0, payload.length), "кольцо работает после переноса");
            RingBuffer.Message last = ring.poll();
            TestSupport.checkNotNull(last, "запись после переноса читается");
            TestSupport.checkEquals(0x0004, last.kind(), "kind после переноса");
            TestSupport.checkEquals(1, last.flags(), "flags после переноса");
            ring.release(last);
        }
        System.exit(TestSupport.finish("RingBufferTest"));
    }
}
