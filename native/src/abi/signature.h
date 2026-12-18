// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Разбор текстовой сигнатуры из .wmMeta в план вызова C-ABI WrkMine.
//
// Контракт (см. abi/values.h — там же обоснование и проверки):
//  * примитивы и enum — в общие регистры ('I'); f64 — 'F', f32 — 'f';
//  * ЛЮБОЙ агрегат (struct, массив, кортеж, Result, T?) — указателем ('I'),
//    без варианта «по значению», включая структуры <= 16 байт;
//  * классы, события, интерфейсы, List/Map/channel/ref/handle — указателем;
//  * str — двумя словами (ptr, len);
//  * возврат: скаляр/указатель — в регистре, любой агрегат — через скрытый
//    буфер, который идёт ПЕРВЫМ параметром (до self), функция возвращает void.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "meta/wmta2.h"

namespace wml {

struct CallPlan {
    // Pair — два машинных слова в регистрах (так возвращается `str`: {ptr, len}).
    enum class Ret { Void, Int, Float64, Float32, Pair, Sret, Unsupported };
    std::vector<char> slots;  // 'I' (int64/ptr), 'F' (double), 'f' (float)
    Ret ret = Ret::Unsupported;
    std::uint64_t sretSize = 0;
    std::uint64_t sretAlign = 1;
    std::uint64_t retSize = 0;   // размер значения результата (для проверок)
    std::uint64_t retAlign = 1;
    int retWords = 1;            // сколько машинных слов вернёт вызов
    bool needsSelf = false;  // ядро подставит self (методы класса/события)
};

// signature — текст из .wmMeta («(Small, u32) -> i32»), meta — метаданные мода
// для разрешения имён типов. needsSelf задаёт вызывающий (по символу).
//
// WMTA/2 поддержан на чтение (структуры, события без instanceSize), но правило
// вызова одно: агрегаты указателем. Мод с WMTA/2, собранный до WRKM-17,
// передавал мелкие агрегаты по полям — такие моды нужно пересобрать, ядро
// пишет об этом предупреждение при загрузке.
bool buildCallPlan(const Meta& meta, const std::string& signature, bool needsSelf,
                   CallPlan& out, std::string& error);

}  // namespace wml
