// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.runtime;

import java.util.List;
import java.util.Set;
import java.util.concurrent.ConcurrentSkipListSet;
import net.wmloader.bridge.WmBridge;

/**
 * Снимок мира: раз в тик собирает кадр из состояния игры и публикует его в кольцо
 * ({@code wml_snapshot_begin} → {@code set_*} → {@code commit}).
 *
 * Игру читаем отражением по именам, а не по классам на компиляции: агент собирается
 * без jar игры, а профиль версии не должен требовать правок Java-кода. Любое поле,
 * которое в этой сборке игры не нашлось или не прочиталось, публикуется нулём —
 * кадр при этом всё равно уходит, и мод видит «есть кадр, значения нулевые», а в
 * журнал один раз попадает список того, чего не хватило.
 *
 * Никаких аллокаций в тике: методы и поля ищутся один раз и кешируются,
 * массивы кадра переиспользуются.
 */
public final class WorldSnapshot {

    /** Ключи полей f64 в таблице: позиция, поворот, здоровье, дождь. Остальные — i64. */
    private static final Set<Integer> FLOAT_KEYS = Set.of(
            SnapshotKeys.PX, SnapshotKeys.PY, SnapshotKeys.PZ, SnapshotKeys.YAW,
            SnapshotKeys.PITCH, SnapshotKeys.HEALTH, SnapshotKeys.MAX_HEALTH, SnapshotKeys.RAIN_LEVEL);

    /** Сколько сущностей считаем максимум: защита от патологического мира, не контракт. */
    private static final int ENTITY_COUNT_CAP = 1_000_000;

    private final WmBridge bridge;
    private final boolean serverSide;
    private final Set<String> missing = new ConcurrentSkipListSet<>();
    private final long[] i64 = new long[64];
    private final double[] f64 = new double[64];
    private long frames;
    private long tick;
    private boolean loggedProbe;

    private WorldSnapshot(WmBridge bridge, boolean serverSide) {
        this.bridge = bridge;
        this.serverSide = serverSide;
    }

    /**
     * Проверяет схему снимка и открывает публикацию.
     * {@code null} — схема разъехалась, публиковать нельзя (ядро и Java разной сборки).
     */
    public static WorldSnapshot attach(WmBridge bridge, String side) {
        long schema = bridge.snapshotSchema();
        long ctrl = bridge.ctrlSnapshotHash();
        if (schema < 0) {
            WmLog.warn("в ядре нет wml_snapshot_schema — снимок мира не публикуется");
            return null;
        }
        if (schema != SnapshotKeys.SCHEMA_WORD) {
            WmLog.warn("схема снимка мира разъехалась: ядро " + hex(schema) + ", Java ждёт "
                    + hex(SnapshotKeys.SCHEMA_WORD) + " (SOURCE_DIGEST "
                    + SnapshotKeys.SOURCE_DIGEST.substring(0, 8) + "…)"
                    + " — снимок мира не публикуется; пересоберите ядро и java-часть вместе");
            return null;
        }
        if (ctrl != SnapshotKeys.SCHEMA_WORD) {
            if (ctrl == 0) {
                // Дефект ядра: wml_ring_create пишет CTRL+0x48 до setSnapshotHash и не
                // переписывает слово, поэтому там ноль. Сверка идёт по wml_snapshot_schema().
                WmLog.warn("CTRL+0x48 пуст (ядро выставляет хеш схемы после создания кольца) —"
                        + " сверяюсь по wml_snapshot_schema()=" + hex(schema));
            } else {
                WmLog.warn("схема снимка мира разъехалась: CTRL+0x48 " + hex(ctrl) + ", Java ждёт "
                        + hex(SnapshotKeys.SCHEMA_WORD) + " — снимок мира не публикуется");
                return null;
            }
        } else {
            WmLog.info("схема снимка мира сошлась: CTRL+0x48 = " + hex(ctrl) + " = Java SCHEMA_WORD");
        }
        WmLog.info("снимок мира включён: полей " + SnapshotKeys.FIELD_COUNT);
        return new WorldSnapshot(bridge, "server".equals(side));
    }

    private static String hex(long value) {
        return "0x" + String.format("%08x", value & 0xFFFFFFFFL);
    }

    public long frames() {
        return frames;
    }

    public long lastTick() {
        return tick;
    }

    /**
     * Один кадр. {@code source} — объект точки тика ({@code MinecraftServer} на сервере,
     * {@code null} на клиенте, где точка тика идёт без получателя).
     */
    public void publish(Object source) {
        try {
            Object server = serverSide ? source : null;
            Object level;
            if (serverSide) {
                level = Mirror.call(server, "overworld");
            } else {
                server = Mirror.staticCall("net.minecraft.client.Minecraft", "getInstance");
                level = Mirror.field(server, "level");
            }

            long gameTime = 0;
            long clockTime = 0;
            if (level != null) {
                gameTime = asLong(Mirror.call(Mirror.call(level, "getLevelData"), "getGameTime"));
                clockTime = asLong(Mirror.call(level, "getOverworldClockTime"));
            }
            long dayTime = clockTime == 0 ? 0 : Math.floorMod(clockTime, 24_000L);
            long dayCount = clockTime / 24_000L;

            long serverTick = serverSide ? asLong(Mirror.call(server, "getTickCount")) : 0;
            tick = serverTick > 0 ? serverTick : frames + 1;
            Object player = serverSide ? firstPlayer(level) : Mirror.field(server, "player");

            i64[SnapshotKeys.TICK] = tick;
            i64[SnapshotKeys.GAME_TIME] = gameTime;
            i64[SnapshotKeys.DAY_TIME] = dayTime;
            i64[SnapshotKeys.DAY_COUNT] = dayCount;
            i64[SnapshotKeys.DIMENSION] = 0;
            i64[SnapshotKeys.DEDICATED] = serverSide ? 1 : 0;
            i64[SnapshotKeys.PAUSED] = asLong(Mirror.call(server, "isPaused"));
            i64[SnapshotKeys.PLAYER_PRESENT] = player == null ? 0 : 1;
            i64[SnapshotKeys.PLAYER_COUNT] = serverSide
                    ? asLong(Mirror.call(server, "getPlayerCount"))
                    : (player == null ? 0 : 1);
            i64[SnapshotKeys.ENTITY_COUNT] = entityCount(level, player);
            i64[SnapshotKeys.MOON_PHASE] = Math.floorMod(dayCount, 8L);
            f64[SnapshotKeys.RAIN_LEVEL] = level == null ? 0.0 : rainLevel(level);

            if (player != null) {
                f64[SnapshotKeys.PX] = asDouble(Mirror.call(player, "getX"));
                f64[SnapshotKeys.PY] = asDouble(Mirror.call(player, "getY"));
                f64[SnapshotKeys.PZ] = asDouble(Mirror.call(player, "getZ"));
                f64[SnapshotKeys.YAW] = asDouble(Mirror.call(player, "getYRot"));
                f64[SnapshotKeys.PITCH] = asDouble(Mirror.call(player, "getXRot"));
                f64[SnapshotKeys.HEALTH] = asDouble(Mirror.call(player, "getHealth"));
                f64[SnapshotKeys.MAX_HEALTH] = asDouble(Mirror.call(player, "getMaxHealth"));
                i64[SnapshotKeys.FOOD] = asLong(Mirror.call(Mirror.call(player, "getFoodData"), "getFoodLevel"));
                i64[SnapshotKeys.XP_LEVEL] = asLong(Mirror.field(player, "experienceLevel"));
                i64[SnapshotKeys.ON_GROUND] = asLong(Mirror.call(player, "onGround"));
                i64[SnapshotKeys.SELECTED_SLOT] = asLong(Mirror.call(Mirror.call(player, "getInventory"), "getSelectedSlot"));
            }

            if (bridge.snapshotBegin() != WmBridge.OK) {
                return;
            }
            for (int key = 1; key <= SnapshotKeys.MOON_PHASE; key++) {
                if (!published(key)) {
                    continue;
                }
                if (FLOAT_KEYS.contains(key)) {
                    bridge.snapshotSetF64(key, f64[key]);
                } else {
                    bridge.snapshotSetI64(key, i64[key]);
                }
            }
            if (bridge.snapshotCommit(tick) == WmBridge.OK) {
                frames++;
            }
            logProbeOnce();
        } catch (Throwable t) {
            // кадр не должен пробивать guard тика: мод остаётся без свежего кадра, игра живёт
            if (frames == 0) {
                WmLog.warn("снимок мира не собрался: " + t);
            }
        }
    }

    /** Публикуем только ключи из таблицы: дырки между группами (9..19, 31..39) — не поля. */
    private static boolean published(int key) {
        return key >= 1 && key <= 8 || key >= 20 && key <= 30 || key >= 40 && key <= 43;
    }

    private void logProbeOnce() {
        if (loggedProbe) {
            return;
        }
        loggedProbe = true;
        int[] status = new int[1];
        long present = bridge.query(SnapshotKeys.PLAYER_PRESENT, status);
        WmLog.info("первый кадр снимка мира: тик " + tick + ", player_present=" + present
                + " (статус " + status[0] + "), game_time=" + i64[SnapshotKeys.GAME_TIME]
                + ", day_time=" + i64[SnapshotKeys.DAY_TIME]
                + ", сущностей " + i64[SnapshotKeys.ENTITY_COUNT]
                + ", полей " + SnapshotKeys.FIELD_COUNT);
        if (!missing.isEmpty()) {
            WmLog.warn("поля кадра, которых нет в этой сборке игры (публикуются нулём): " + missing);
        }
    }

    private double rainLevel(Object level) {
        try {
            return Mirror.asDouble(Mirror.call(level, "getRainLevel", float.class, 1.0f));
        } catch (Throwable t) {
            missing.add("rain_level");
            return 0.0;
        }
    }

    /** Сущности в загруженных чанках: игрок в загруженном чанке тоже сущность. */
    private long entityCount(Object level, Object player) {
        if (level == null) {
            return 0;
        }
        try {
            Object getter = Mirror.call(level, "getEntities");
            if (getter == null) {
                return 0;
            }
            Object all = Mirror.call(getter, "getAll");
            if (!(all instanceof Iterable<?> iterable)) {
                return 0;
            }
            long count = 0;
            for (Object ignored : iterable) {
                if (++count >= ENTITY_COUNT_CAP) {
                    break;
                }
            }
            return count;
        } catch (Throwable t) {
            missing.add("entity_count");
            return player == null ? 0 : 1;
        }
    }

    private Object firstPlayer(Object level) {
        try {
            if (Mirror.call(level, "players") instanceof List<?> players && !players.isEmpty()) {
                return players.get(0);
            }
        } catch (Throwable t) {
            missing.add("players");
        }
        return null;
    }

    private static long asLong(Object value) {
        return Mirror.asLong(value);
    }

    private static double asDouble(Object value) {
        return Mirror.asDouble(value);
    }
}
