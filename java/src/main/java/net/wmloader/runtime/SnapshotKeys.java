// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.runtime;

/**
 * Поля кадра снимка мира — зеркало {@code native/api/snapshot.tsv}.
 *
 * Таблица — единственный источник правды, и её хеш ядро кладёт в {@code CTRL+0x48};
 * здесь только то, что нужно Java-стороне, чтобы собрать кадр. Паритет с таблицей
 * проверяется тестом {@code SnapshotParityTest} (читает tsv из дерева репозитория и
 * сверяет ключи, имена и типы), поэтому расхождение ловится до живой игры, а не в ней.
 */
public final class SnapshotKeys {

    /** Хеш текста таблицы (blake3, 64 hex) — тот же, что в snapshot.gen.h и WmlSnapshot.java. */
    public static final String SOURCE_DIGEST =
            "f4b96c44b2db67d9947766c6e56c4538723113f64f5bcfcc7d6fbe477b674478";

    /**
     * Первые 4 байта blake3 от {@link #SOURCE_DIGEST} как little-endian u32 — ровно то,
     * что {@code wml_snapshot_schema()} возвращает и ядро пишет в {@code CTRL+0x48}.
     * Считать blake3 в Java незачем: константа проверяется тестом на реальном ядре
     * ({@code wml_hash_file} от файла с текстом дайджеста).
     */
    public static final long SCHEMA_WORD = 0x5e561dc6L;

    public static final int TICK = 1;
    public static final int GAME_TIME = 2;
    public static final int DAY_TIME = 3;
    public static final int DAY_COUNT = 4;
    public static final int DIMENSION = 5;
    public static final int DEDICATED = 6;
    public static final int PAUSED = 7;
    public static final int PLAYER_PRESENT = 8;
    public static final int PX = 20;
    public static final int PY = 21;
    public static final int PZ = 22;
    public static final int YAW = 23;
    public static final int PITCH = 24;
    public static final int HEALTH = 25;
    public static final int MAX_HEALTH = 26;
    public static final int FOOD = 27;
    public static final int XP_LEVEL = 28;
    public static final int ON_GROUND = 29;
    public static final int SELECTED_SLOT = 30;
    public static final int PLAYER_COUNT = 40;
    public static final int ENTITY_COUNT = 41;
    public static final int RAIN_LEVEL = 42;
    public static final int MOON_PHASE = 43;

    public static final int FIELD_COUNT = 23;

    private SnapshotKeys() {
    }
}
