// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0
// Снимок мира для модов: Java обновляет его в тике, моды читают из кеша.
//
// Никаких синхронных вызовов «нативно → Java»: игра пишет значения снимка
// (wml_snapshot_set_i64/f64) в неактивный буфер и публикует его одной атомарной
// операцией (wml_snapshot_commit). Читатель (wml_query) берёт активный буфер и
// видит либо старый снимок целиком, либо новый — «рваных» значений нет.
//
// Ключи — u32, диапазон фиксирован (kKeyCount), поэтому таблица плоская и без
// аллокаций: важно, что чтение из мода идёт в том числе из обработчиков событий.
#pragma once

#include <cstdint>

namespace wml {

constexpr std::uint32_t kSnapshotKeys = 1024;

struct SnapshotState {
    std::int64_t frames[2][kSnapshotKeys];
    double reals[2][kSnapshotKeys];
    std::uint32_t writeSlot = 0;
    std::uint64_t epoch = 0;
    std::uint64_t tick = 0;
    std::uint32_t setters = 0;
};

// Начать новый кадр: писать будем в неактивный слот (значения прошлого кадра
// не теряются до commit).
void snapshotBegin();
int32_t snapshotSetI64(std::uint32_t key, std::int64_t value);
int32_t snapshotSetF64(std::uint32_t key, double value);
// Публикация: активным становится только что заполненный слот, epoch растёт.
int32_t snapshotCommit(std::uint64_t tick);
// Чтение из активного слота. WML_ERR_STATE, если снимок ещё не публиковался.
int32_t snapshotGetI64(std::uint32_t key, std::int64_t* out);
int32_t snapshotGetF64(std::uint32_t key, double* out);
std::uint64_t snapshotTick();
std::uint64_t snapshotEpoch();

}  // namespace wml
