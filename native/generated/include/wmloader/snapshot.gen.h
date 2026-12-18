// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0
// Сгенерировано tools/gen_commands.py из api/snapshot.tsv — не править.
#pragma once

#include <cstdint>

namespace wml {
namespace snapshot {

inline constexpr const char* kSourceDigest = "f4b96c44b2db67d9947766c6e56c4538723113f64f5bcfcc7d6fbe477b674478";

inline constexpr std::uint32_t kTick = 1;  // счётчик тиков сервера/клиента
inline constexpr std::uint32_t kGameTime = 2;  // level.getGameTime()
inline constexpr std::uint32_t kDayTime = 3;  // время суток в тиках (0..23999)
inline constexpr std::uint32_t kDayCount = 4;  // номер игрового дня
inline constexpr std::uint32_t kDimension = 5;  // номер измерения из профиля
inline constexpr std::uint32_t kDedicated = 6;  // 1 — dedicated-сервер
inline constexpr std::uint32_t kPaused = 7;  // 1 — игра на паузе
inline constexpr std::uint32_t kPlayerPresent = 8;  // 1 — есть локальный игрок (иначе поля игрока нули)
inline constexpr std::uint32_t kPx = 20;  // позиция игрока X
inline constexpr std::uint32_t kPy = 21;  // позиция игрока Y
inline constexpr std::uint32_t kPz = 22;  // позиция игрока Z
inline constexpr std::uint32_t kYaw = 23;  // поворот игрока (рыскание)
inline constexpr std::uint32_t kPitch = 24;  // наклон игрока
inline constexpr std::uint32_t kHealth = 25;  // здоровье
inline constexpr std::uint32_t kMaxHealth = 26;  // максимальное здоровье
inline constexpr std::uint32_t kFood = 27;  // уровень сытости
inline constexpr std::uint32_t kXpLevel = 28;  // уровень опыта
inline constexpr std::uint32_t kOnGround = 29;  // 1 — игрок на земле
inline constexpr std::uint32_t kSelectedSlot = 30;  // выбранный слот хотбара
inline constexpr std::uint32_t kPlayerCount = 40;  // игроков в мире
inline constexpr std::uint32_t kEntityCount = 41;  // сущностей в загруженных чанках
inline constexpr std::uint32_t kRainLevel = 42;  // уровень дождя (0..1)
inline constexpr std::uint32_t kMoonPhase = 43;  // фаза луны
inline constexpr std::uint32_t kFieldCount = 23;

}  // namespace snapshot
}  // namespace wml
