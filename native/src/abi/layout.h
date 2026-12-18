// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Раскладка значений WrkMine по метаданным мода — нужна ядру, чтобы:
//  * посчитать размер/выравнивание `Result<T,E>`, `T?`, кортежей, массивов;
//  * знать, где лежит tag и полезная нагрузка, когда агрегат возвращается через
//    скрытый буфер;
//  * проверить, хватает ли буфера вызывающего.
//
// Правила повторяют `TypeSystem::layoutInstance` WrkMine (reports/WMLO-3.md §1.9,
// §3.6): tag — 1 байт, значение — по своему выравниванию, размер округляется до
// выравнивания агрегата. Ссылочные типы (class/event/interface/List/Map/channel)
// в слоте занимают 8 байт — указатель.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "meta/wmta2.h"

namespace wml {

struct LayoutField {
    std::string name;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint64_t align = 1;
};

struct ValueLayout {
    bool known = false;
    bool isPointer = false;   // слот — указатель (8 байт)
    bool isReference = false; // тип ссылочный (class/event/List/Map/…) — `T?` тоже указатель
    bool isTagged = false;    // есть tag (Result, T? для не-указательных)
    bool isAggregate = true;  // передаётся указателем / возвращается через буфер
    std::uint64_t size = 0;
    std::uint64_t align = 1;
    std::uint64_t tagOffset = 0;
    std::uint64_t okOffset = 0;    // Result: ok; T?: value
    std::uint64_t failOffset = 0;  // Result: fail
    std::vector<LayoutField> fields;
};

// Раскладка по тексту типа из `.wmMeta` («Result<u32, Fault>», «Rod[8]», «T?»).
bool layoutOf(const Meta& meta, const std::string& typeText, ValueLayout& out,
              std::string& error);

}  // namespace wml
