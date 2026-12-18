// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.runtime;

import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;
import java.util.concurrent.atomic.AtomicLong;
import net.wmloader.bridge.RingBuffer;
import net.wmloader.bridge.WmBridge;

/**
 * Диспетчер точек в Java-стороне.
 *
 * В M2 он маршрутизирует «точечные» действия (например, регистрацию контента перед заморозкой
 * реестров). В M3 сюда встанет публикация в кольцо нативного ядра: точки приходят как индексы,
 * поэтому маршрутизация — массив, без хеширования в горячем тике.
 */
public final class EventBus implements Hooks.EventSink {

    private static final int MAX_POINTS = 256;

    /** Типы записей J2N/N2J из спецификации кольца (WMLO-3 §5.4). */
    public static final int KIND_CALL = 0x0002;
    public static final int KIND_EVENT = 0x0003;
    public static final int KIND_TICK = 0x0004;
    public static final int KIND_LOG = 0x0005;
    public static final int KIND_SHUTDOWN = 0x0006;
    public static final int KIND_REPLY = 0x0100;

    private final Runnable[] onEnter = new Runnable[MAX_POINTS];
    private final AtomicLong ticks = new AtomicLong();
    private final AtomicLong published = new AtomicLong();
    private final AtomicLong repliesDrained = new AtomicLong();
    private volatile RingBuffer toNative;
    private volatile RingBuffer fromNative;
    private volatile WmBridge bridge;
    private volatile int tickEventId = -1;
    private volatile CommandDispatcher commands;
    private volatile long lastTickNanos;
    private final AtomicLong eventsPublished = new AtomicLong();
    private final AtomicLong commandsCompleted = new AtomicLong();
    private final AtomicLong nativeRecords = new AtomicLong();
    private final AtomicLong faults = new AtomicLong();
    private final byte[] scratch = new byte[16];
    private final MemorySegment scratchSegment = MemorySegment.ofArray(scratch);
    private final AtomicLong[] enterCounts = new AtomicLong[MAX_POINTS];
    private final AtomicLong[] exitCounts = new AtomicLong[MAX_POINTS];
    private final ArgsAction[] onArgs = new ArgsAction[MAX_POINTS];

    public EventBus() {
        for (int i = 0; i < MAX_POINTS; i++) {
            enterCounts[i] = new AtomicLong();
            exitCounts[i] = new AtomicLong();
        }
    }

    /**
     * Кольца нативного ядра. До появления {@code wml_api.h} не вызывается: ядро само отдаёт адреса
     * блоков через {@code wml_ring_create}, и до этого момента шина работает в режиме счётчиков.
     */
    public void bindRings(RingBuffer toNative, RingBuffer fromNative) {
        this.toNative = toNative;
        this.fromNative = fromNative;
    }

    /**
     * Номер события тика (из привязки {@code wml_bind_event}). Ядро не диспетчеризует
     * {@code WML_KIND_TICK}, поэтому тик доставляется в моды явным {@code wml_dispatch}.
     */
    public void bindTickEvent(int eventId) {
        this.tickEventId = eventId;
    }

    /** Мост к ядру: с этого момента публикация идёт через {@code wml_publish}/{@code wml_poll}. */
    public void bindBridge(WmBridge nativeBridge) {
        this.bridge = nativeBridge;
    }

    public WmBridge bridge() {
        return bridge;
    }

    public boolean hasNativeRings() {
        return bridge != null || toNative != null;
    }

    /** Событие мода: запись KIND_EVENT {u32 eventId; u32 payloadBytes; payload}. */
    public boolean publishEvent(int eventId, byte[] payload) {
        WmBridge target = bridge;
        if (target == null) {
            return false;
        }
        byte[] record = new byte[8 + payload.length];
        record[0] = (byte) eventId;
        record[1] = (byte) (eventId >>> 8);
        record[2] = (byte) (eventId >>> 16);
        record[3] = (byte) (eventId >>> 24);
        int length = payload.length;
        record[4] = (byte) length;
        record[5] = (byte) (length >>> 8);
        record[6] = (byte) (length >>> 16);
        record[7] = (byte) (length >>> 24);
        System.arraycopy(payload, 0, record, 8, length);
        int status = target.publish(WmBridge.KIND_EVENT, record, record.length);
        if (status == WmBridge.OK) {
            eventsPublished.incrementAndGet();
            return true;
        }
        return false;
    }

    /** Тик игры: одна запись TICK на тик, без блокировок и без аллокаций. */
    public void publishTick() {
        long tick = ticks.incrementAndGet();
        WmBridge target = bridge;
        long now = System.nanoTime();
        long previous = lastTickNanos;
        lastTickNanos = now;
        float dt = previous == 0 ? 0.05f : (now - previous) / 1_000_000_000.0f;
        // Тик доставляется ядром по записи WML_KIND_TICK (wml_set_tick_event);
        // прямой wml_dispatch здесь дал бы двойной вызов обработчика.
        if (target != null) {
            scratchSegment.set(ValueLayout.JAVA_LONG_UNALIGNED, 0L, tick);
            scratchSegment.set(ValueLayout.JAVA_LONG_UNALIGNED, 8L, System.nanoTime());
            if (target.publish(WmBridge.KIND_TICK, scratch, scratch.length) == WmBridge.OK) {
                published.incrementAndGet();
            }
            return;
        }
        RingBuffer ring = toNative;
        if (ring == null) {
            return;
        }
        scratchSegment.set(ValueLayout.JAVA_LONG_UNALIGNED, 0L, tick);
        scratchSegment.set(ValueLayout.JAVA_LONG_UNALIGNED, 8L, System.nanoTime());
        if (ring.publish(KIND_TICK, 0, scratch, 0, scratch.length)) {
            published.incrementAndGet();
        }
    }

    /** Вычитывание ответов натива в тике с бюджетом: не больше {@code budget} записей за тик. */
    public int drainReplies(int budget) {
        WmBridge target = bridge;
        if (target != null) {
            int drained = 0;
            while (drained < budget) {
                WmBridge.Reply reply = target.takeReply();
                if (reply == null) {
                    break;
                }
                drained++;
                nativeRecords.incrementAndGet();
                if (reply.kind() == 0x0104) {
                    faults.incrementAndGet();
                } else if (reply.kind() == KIND_CALL) {
                    completeCall(target, reply);
                }
            }
            repliesDrained.addAndGet(drained);
            return drained;
        }
        RingBuffer ring = fromNative;
        if (ring == null) {
            return 0;
        }
        int drained = 0;
        RingBuffer.Message message;
        while (drained < budget && (message = ring.poll()) != null) {
            ring.release(message);
            drained++;
            repliesDrained.incrementAndGet();
        }
        return drained;
    }

    /**
     * Команда мода: запись {@code CALL {u32 desc; u32 argc; i64 a; i64 b}} в обратном кольце.
     * Исполняем дескриптор и отвечаем {@code wml_complete(seq, status, value)} — по нему мод
     * забирает ответ через {@code wml_take_result}. Без {@link CommandDispatcher} команду не
     * исполняем: молча ответить нулём хуже, чем не ответить вовсе (мод увидит «ответа нет»).
     *
     * Ядро пишет аргументы только те, что объявлены у дескриптора: у {@code wml.snapshot_tick}
     * ({@code argc = 0}) запись — ровно 8 байт заголовка, поэтому длина payload'а сверяется с
     * {@code argc}, а не с «ожидаемым» максимумом: иначе команда без аргументов терялась бы молча.
     */
    private void completeCall(WmBridge target, WmBridge.Reply reply) {
        CommandDispatcher dispatcher = commands;
        byte[] payload = reply.payload();
        if (dispatcher == null) {
            return;
        }
        CommandDispatcher.Call call = CommandDispatcher.Call.parse(payload);
        if (call == null) {
            WmLog.warn("команда от мода: запись " + payload.length
                    + " байт не сходится с заголовком desc/argc — ответ не отправлен");
            return;
        }
        long[] out = new long[2];
        int status = dispatcher.execute(call.desc(), call.a(), call.b(), out);
        target.complete(reply.seq(), status, out[0]);
        commandsCompleted.incrementAndGet();
    }

    private static int readInt(byte[] payload, int offset) {
        return (payload[offset] & 0xFF)
                | (payload[offset + 1] & 0xFF) << 8
                | (payload[offset + 2] & 0xFF) << 16
                | (payload[offset + 3] & 0xFF) << 24;
    }

    private static long readLong(byte[] payload, int offset) {
        long value = 0;
        for (int index = 0; index < 8; index++) {
            value |= (long) (payload[offset + index] & 0xFF) << (8 * index);
        }
        return value;
    }

    public String stats() {
        return "тиков " + ticks.get() + ", записей в натив " + published.get()
                + ", событий " + eventsPublished.get()
                + (commandsCompleted.get() > 0 ? ", команд исполнено " + commandsCompleted.get() : "")
                + ", ответов вычитано " + repliesDrained.get() + "/" + nativeRecords.get()
                + (faults.get() > 0 ? ", FAULT " + faults.get() : "")
                + (tickEventId > 0 ? ", событие тика " + tickEventId : ", событие тика не привязано")
        + (hasNativeRings() ? "" : " (нативных колец нет)");
    }

    public long faults() {
        return faults.get();
    }

    public long ticks() {
        return ticks.get();
    }

    public long eventsPublished() {
        return eventsPublished.get();
    }

    public long commandsCompleted() {
        return commandsCompleted.get();
    }

    /** Исполнитель команд мода ({@code wml.echo}, …): отвечает {@code wml_complete}. */
    public void bindCommands(CommandDispatcher dispatcher) {
        this.commands = dispatcher;
    }

    @SuppressWarnings("unchecked")
    private final java.util.function.Consumer<Object>[] onExitWithSelf =
            (java.util.function.Consumer<Object>[]) new java.util.function.Consumer<?>[MAX_POINTS];
    @SuppressWarnings("unchecked")
    private final java.util.function.Consumer<Object>[] onEnterWithSelf =
            (java.util.function.Consumer<Object>[]) new java.util.function.Consumer<?>[MAX_POINTS];

    /** Маршрут «вход метода с получателем»: нужен fallback-точке креатива (getDisplayItems). */
    public void bindEnterWithSelf(int pointIndex, java.util.function.Consumer<Object> action) {
        if (pointIndex < 0 || pointIndex >= MAX_POINTS) {
            throw new IllegalArgumentException("индекс точки вне диапазона: " + pointIndex);
        }
        onEnterWithSelf[pointIndex] = action;
    }

    @Override
    public void onPointWithSelf(int pointIndex, Object self) {
        if (pointIndex < 0 || pointIndex >= MAX_POINTS) {
            return;
        }
        enterCounts[pointIndex].incrementAndGet();
        java.util.function.Consumer<Object> action = onEnterWithSelf[pointIndex];
        if (action != null) {
            action.accept(self);
        }
        Runnable plain = onEnter[pointIndex];
        if (plain != null) {
            plain.run();
        }
    }

    /** Маршрут «выход метода с получателем»: нужен пост-обработке вроде buildContents. */
    public void bindExitWithSelf(int pointIndex, java.util.function.Consumer<Object> action) {
        if (pointIndex < 0 || pointIndex >= MAX_POINTS) {
            throw new IllegalArgumentException("индекс точки вне диапазона: " + pointIndex);
        }
        onExitWithSelf[pointIndex] = action;
    }

    @Override
    public void onPointExitWithSelf(int pointIndex, Object self) {
        if (pointIndex < 0 || pointIndex >= MAX_POINTS) {
            return;
        }
        exitCounts[pointIndex].incrementAndGet();
        java.util.function.Consumer<Object> action = onExitWithSelf[pointIndex];
        if (action != null) {
            action.accept(self);
        }
    }

    /** Маршрут «вход метода с аргументами»: точки вида {@code item.use}, {@code block.attack}. */
    public void bindEnterArgs(int pointIndex, ArgsAction action) {
        if (pointIndex < 0 || pointIndex >= MAX_POINTS) {
            throw new IllegalArgumentException("индекс точки вне диапазона: " + pointIndex);
        }
        onArgs[pointIndex] = action;
    }

    @Override
    public void onPointArgs(int pointIndex, Object self, Object[] args) {
        if (pointIndex < 0 || pointIndex >= MAX_POINTS) {
            return;
        }
        enterCounts[pointIndex].incrementAndGet();
        ArgsAction action = onArgs[pointIndex];
        if (action != null) {
            action.accept(self, args);
        }
    }

    /** Действие с получателем и аргументами вызова. */
    @FunctionalInterface
    public interface ArgsAction {
        void accept(Object self, Object[] args);
    }

    public void bindEnter(int pointIndex, Runnable action) {
        if (pointIndex < 0 || pointIndex >= MAX_POINTS) {
            throw new IllegalArgumentException("индекс точки вне диапазона: " + pointIndex);
        }
        onEnter[pointIndex] = action;
    }

    @Override
    public void onPoint(int pointIndex) {
        if (pointIndex < 0 || pointIndex >= MAX_POINTS) {
            return;
        }
        enterCounts[pointIndex].incrementAndGet();
        Runnable action = onEnter[pointIndex];
        if (action != null) {
            action.run();
        }
    }

    @Override
    public void onPointExit(int pointIndex) {
        if (pointIndex >= 0 && pointIndex < MAX_POINTS) {
            exitCounts[pointIndex].incrementAndGet();
        }
    }

    @Override
    public Object onWrap(int pointIndex, Object value) {
        return value;
    }

    public long enterCount(int pointIndex) {
        return pointIndex >= 0 && pointIndex < MAX_POINTS ? enterCounts[pointIndex].get() : 0L;
    }

    public long exitCount(int pointIndex) {
        return pointIndex >= 0 && pointIndex < MAX_POINTS ? exitCounts[pointIndex].get() : 0L;
    }

    public int boundPoints() {
        int bound = 0;
        for (Runnable action : onEnter) {
            if (action != null) {
                bound++;
            }
        }
        for (java.util.function.Consumer<Object> action : onExitWithSelf) {
            if (action != null) {
                bound++;
            }
        }
        for (java.util.function.Consumer<Object> action : onEnterWithSelf) {
            if (action != null) {
                bound++;
            }
        }
        for (ArgsAction action : onArgs) {
            if (action != null) {
                bound++;
            }
        }
        return bound;
    }
}
