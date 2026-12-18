package net.wmloader.runtime;

import java.util.concurrent.atomic.AtomicLong;

/**
 * Диспетчер точек в Java-стороне.
 *
 * В M2 он маршрутизирует «точечные» действия (например, регистрацию контента перед заморозкой
 * реестров). В M3 сюда встанет публикация в кольцо нативного ядра: точки приходят как индексы,
 * поэтому маршрутизация — массив, без хеширования в горячем тике.
 */
public final class EventBus implements Hooks.EventSink {

    private static final int MAX_POINTS = 256;

    private final Runnable[] onEnter = new Runnable[MAX_POINTS];
    private final AtomicLong[] enterCounts = new AtomicLong[MAX_POINTS];
    private final AtomicLong[] exitCounts = new AtomicLong[MAX_POINTS];

    public EventBus() {
        for (int i = 0; i < MAX_POINTS; i++) {
            enterCounts[i] = new AtomicLong();
            exitCounts[i] = new AtomicLong();
        }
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
