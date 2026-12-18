// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0
// Сгенерировано tools/gen_commands.py из api/snapshot.tsv — не править.
package org.wmloader.core;

/** Ключи снимка мира: значения совпадают с wml::snapshot в ядре. */
public final class WmlSnapshot {
    public static final String SOURCE_DIGEST = "f4b96c44b2db67d9947766c6e56c4538723113f64f5bcfcc7d6fbe477b674478";
    public static final int TICK = 1;  // счётчик тиков сервера/клиента
    public static final int GAME_TIME = 2;  // level.getGameTime()
    public static final int DAY_TIME = 3;  // время суток в тиках (0..23999)
    public static final int DAY_COUNT = 4;  // номер игрового дня
    public static final int DIMENSION = 5;  // номер измерения из профиля
    public static final int DEDICATED = 6;  // 1 — dedicated-сервер
    public static final int PAUSED = 7;  // 1 — игра на паузе
    public static final int PLAYER_PRESENT = 8;  // 1 — есть локальный игрок (иначе поля игрока нули)
    public static final int PX = 20;  // позиция игрока X
    public static final int PY = 21;  // позиция игрока Y
    public static final int PZ = 22;  // позиция игрока Z
    public static final int YAW = 23;  // поворот игрока (рыскание)
    public static final int PITCH = 24;  // наклон игрока
    public static final int HEALTH = 25;  // здоровье
    public static final int MAX_HEALTH = 26;  // максимальное здоровье
    public static final int FOOD = 27;  // уровень сытости
    public static final int XP_LEVEL = 28;  // уровень опыта
    public static final int ON_GROUND = 29;  // 1 — игрок на земле
    public static final int SELECTED_SLOT = 30;  // выбранный слот хотбара
    public static final int PLAYER_COUNT = 40;  // игроков в мире
    public static final int ENTITY_COUNT = 41;  // сущностей в загруженных чанках
    public static final int RAIN_LEVEL = 42;  // уровень дождя (0..1)
    public static final int MOON_PHASE = 43;  // фаза луны
    public static final int FIELD_COUNT = 23;

    private WmlSnapshot() {}
}
