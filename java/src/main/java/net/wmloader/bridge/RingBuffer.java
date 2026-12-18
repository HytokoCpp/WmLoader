// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.bridge;

import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;
import java.lang.invoke.VarHandle;

/**
 * Java-вид кольцевого буфера ядра. Байтовая раскладка — спецификация WMLO-3 §5.2/§5.3,
 * здесь она только отражена, ни одного поля не добавляем и не переставляем.
 *
 * <pre>
 * HDR (192 B): 0x00 capacity u32 | 0x04 maxRecord u32 | 0x08 recordsIn u64 | 0x10 bytesIn u64
 *              0x18 droppedRecords u64 | 0x20 droppedBytes u64 | 0x28 consumerLagMax u64
 *              0x30 producerThreadId u32 | 0x34 consumerThreadId u32 | 0x38 reserved
 *              0x40 head u64 (линия producer'а) | 0x80 tail u64 (линия consumer'а)
 * REC:         u32 bytes | u32 kind_flags | u64 seq | payload (выровнен на 16)
 * </pre>
 *
 * Порядок памяти: producer пишет payload обычными store, затем {@code releaseFence} и {@code head};
 * consumer читает {@code head}, {@code acquireFence}, читает запись и двигает {@code tail}
 * с {@code releaseFence}. CAS не нужен: у каждого счётчика один писатель.
 */
public final class RingBuffer {

    public static final int HDR_CAPACITY = 0x00;
    public static final int HDR_MAX_RECORD = 0x04;
    public static final int HDR_RECORDS_IN = 0x08;
    public static final int HDR_BYTES_IN = 0x10;
    public static final int HDR_DROPPED_RECORDS = 0x18;
    public static final int HDR_DROPPED_BYTES = 0x20;
    public static final int HDR_CONSUMER_LAG_MAX = 0x28;
    public static final int HDR_PRODUCER_THREAD = 0x30;
    public static final int HDR_CONSUMER_THREAD = 0x34;
    public static final int HDR_HEAD = 0x40;
    public static final int HDR_TAIL = 0x80;
    public static final int HDR_SIZE = 192;

    public static final int REC_HEADER = 16;
    public static final int MARKER_KIND = 0xFFFF;

    private static final VarHandle LONG = ValueLayout.JAVA_LONG.varHandle();
    private static final VarHandle INT = ValueLayout.JAVA_INT.varHandle();

    private final MemorySegment segment;
    private final long header;
    private final long data;
    private final int capacity;
    private final int mask;
    private final int maxRecord;

    /** {@code segment} — весь блок от ядра, {@code ringOffset} — смещение заголовка этого кольца. */
    public RingBuffer(MemorySegment segment, long ringOffset) {
        this.segment = segment;
        this.header = ringOffset;
        this.capacity = (int) (long) INT.get(segment, ringOffset + HDR_CAPACITY);
        this.maxRecord = (int) (long) INT.get(segment, ringOffset + HDR_MAX_RECORD);
        if (capacity <= 0 || Integer.bitCount(capacity) != 1) {
            throw new IllegalArgumentException("capacity должна быть степенью двойки, получено " + capacity);
        }
        this.mask = capacity - 1;
        this.data = ringOffset + HDR_SIZE;
    }

    /** Сообщение, прочитанное consumer'ом; {@link #release} двигает {@code tail}. */
    public record Message(int kind, int flags, long seq, int payloadLength, long payloadOffset, int totalBytes) {
    }

    public long head() {
        return (long) LONG.get(segment, header + HDR_HEAD);
    }

    public long tail() {
        return (long) LONG.get(segment, header + HDR_TAIL);
    }

    public int capacity() {
        return capacity;
    }

    public int maxRecord() {
        return maxRecord;
    }

    public long freeBytes() {
        return capacity - (head() - tail());
    }

    public long recordsIn() {
        return (long) LONG.get(segment, header + HDR_RECORDS_IN);
    }

    public long droppedRecords() {
        return (long) LONG.get(segment, header + HDR_DROPPED_RECORDS);
    }

    public void bindProducerThread() {
        INT.set(segment, header + HDR_PRODUCER_THREAD, currentThreadId());
    }

    public void bindConsumerThread() {
        INT.set(segment, header + HDR_CONSUMER_THREAD, currentThreadId());
    }

    private static int currentThreadId() {
        return (int) Thread.currentThread().threadId();
    }

    /**
     * Публикация записи. Никогда не блокируется: если места нет — возвращает false и увеличивает
     * счётчики отброса (тик игры не должен вставать из-за полного кольца).
     */
    public boolean publish(int kind, int flags, byte[] payload, int offset, int length) {
        int need = align(REC_HEADER + length);
        if (need > maxRecord) {
            dropRecord(need);
            return false;
        }

        long head = head();
        long tail = tail();
        int position = (int) (head & mask);
        int remainder = capacity - position;
        // если запись не влезает в хвост, нужен ещё и маркер переноса: спрашиваем remainder + need
        int required = remainder < need ? remainder + need : need;
        if (tail + capacity - head < required) {
            dropRecord(need);
            return false;
        }

        if (remainder < need) {
            // маркер переноса: consumer, увидев bytes == 0, прыгает на начало
            long markerSeq = (long) LONG.get(segment, header + HDR_RECORDS_IN) + 1;
            writeMarker(position, markerSeq);
            VarHandle.releaseFence();
            head += remainder;
            LONG.set(segment, header + HDR_HEAD, head);
            position = 0;
        }

        long seq = (long) LONG.get(segment, header + HDR_RECORDS_IN) + 1;
        long recordStart = data + position;
        INT.set(segment, recordStart, need);
        INT.set(segment, recordStart + 4, (kind & 0xFFFF) | ((flags & 0xFFFF) << 16));
        LONG.set(segment, recordStart + 8, seq);
        MemorySegment.copy(payload, offset, segment, ValueLayout.JAVA_BYTE, recordStart + REC_HEADER, length);

        VarHandle.releaseFence();
        LONG.set(segment, header + HDR_HEAD, head + need);
        LONG.set(segment, header + HDR_RECORDS_IN, seq);
        LONG.set(segment, header + HDR_BYTES_IN, (long) LONG.get(segment, header + HDR_BYTES_IN) + need);
        return true;
    }

    /** Чтение без сдвига {@code tail}: сначала {@link #poll}, затем обработка, затем {@link #release}. */
    public Message poll() {
        long tail = tail();
        long head = head();
        if (head - tail < REC_HEADER) {
            return null;
        }
        int position = (int) (tail & mask);
        long recordStart = data + position;
        int bytes = (int) (long) INT.get(segment, recordStart);
        VarHandle.acquireFence();
        if (bytes == 0) {
            int remainder = capacity - position;
            advanceTail(tail + remainder);
            return poll();
        }
        if (bytes < REC_HEADER || bytes > maxRecord) {
            throw new IllegalStateException("повреждён заголовок записи: bytes=" + bytes + " на смещении " + position);
        }
        int kindFlags = (int) (long) INT.get(segment, recordStart + 4);
        long seq = (long) LONG.get(segment, recordStart + 8);
        int kind = kindFlags & 0xFFFF;
        int flags = (kindFlags >>> 16) & 0xFFFF;
        return new Message(kind, flags, seq, bytes - REC_HEADER, recordStart + REC_HEADER, bytes);
    }

    /** Освобождение прочитанной записи: единственное место, где двигается {@code tail}. */
    public void release(Message message) {
        advanceTail(tail() + message.totalBytes());
        long lag = head() - tail();
        long previous = (long) LONG.get(segment, header + HDR_CONSUMER_LAG_MAX);
        if (lag > previous) {
            LONG.set(segment, header + HDR_CONSUMER_LAG_MAX, lag);
        }
    }

    /** Копия всей области записи после заголовка (может включать выравнивающий хвост). */
    public byte[] copyPayload(Message message) {
        return copyPayload(message, message.payloadLength());
    }

    /** Копия первых {@code length} байт payload: истинную длину задаёт сам формат сообщения. */
    public byte[] copyPayload(Message message, int length) {
        if (length < 0 || length > message.payloadLength()) {
            throw new IllegalArgumentException("длина " + length + " вне payload " + message.payloadLength());
        }
        byte[] payload = new byte[length];
        MemorySegment.copy(segment, message.payloadOffset(), MemorySegment.ofArray(payload), 0L, length);
        return payload;
    }

    private void dropRecord(int bytes) {
        LONG.set(segment, header + HDR_DROPPED_RECORDS, (long) LONG.get(segment, header + HDR_DROPPED_RECORDS) + 1);
        LONG.set(segment, header + HDR_DROPPED_BYTES, (long) LONG.get(segment, header + HDR_DROPPED_BYTES) + bytes);
    }

    private void advanceTail(long newTail) {
        VarHandle.releaseFence();
        LONG.set(segment, header + HDR_TAIL, newTail);
    }

    private void writeMarker(int position, long seq) {
        long recordStart = data + position;
        INT.set(segment, recordStart, 0);
        INT.set(segment, recordStart + 4, MARKER_KIND);
        LONG.set(segment, recordStart + 8, seq);
    }

    /** Записи и полезная нагрузка выравниваются на 16 байт: тогда маркер переноса всегда влезает. */
    private static int align(int size) {
        return (size + 15) & ~15;
    }

    /** Инициализация заголовка: нужна тестам и стенду, в игре это делает ядро. */
    public static void initHeader(MemorySegment segment, long ringOffset, int capacity, int maxRecord) {
        INT.set(segment, ringOffset + HDR_CAPACITY, capacity);
        INT.set(segment, ringOffset + HDR_MAX_RECORD, maxRecord);
        LONG.set(segment, ringOffset + HDR_HEAD, 0L);
        LONG.set(segment, ringOffset + HDR_TAIL, 0L);
    }
}
