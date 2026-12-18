package net.wmloader.runtime;

import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;
import java.util.concurrent.atomic.AtomicLong;
import net.wmloader.bridge.RingBuffer;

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
    private final byte[] scratch = new byte[16];
    private final MemorySegment scratchSegment = MemorySegment.ofArray(scratch);
    private final AtomicLong[] enterCounts = new AtomicLong[MAX_POINTS];
    private final AtomicLong[] exitCounts = new AtomicLong[MAX_POINTS];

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

    public boolean hasNativeRings() {
        return toNative != null;
    }

    /** Тик игры: одна запись TICK на тик, без блокировок и без аллокаций. */
    public void publishTick() {
        long tick = ticks.incrementAndGet();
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

    public String stats() {
        return "тиков " + ticks.get() + ", записей в натив " + published.get()
                + ", ответов вычитано " + repliesDrained.get()
                + (hasNativeRings() ? "" : " (нативных колец нет)");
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
        return bound;
    }
}
