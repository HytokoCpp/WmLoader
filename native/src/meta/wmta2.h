// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Парсер `.wmMeta` WMTA/2 — собственная реализация по факту формата
// (см. reports/WMLO-3.md §1). Никаких зависимостей от исходников WrkMine.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "wml_internal.h"

namespace wml {

struct MetaField {
    std::string name;
    std::string type;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

struct MetaType {
    std::uint32_t kind = 0;  // 1 struct, 2 class, 3 interface, 4 event, 5 native, 6 enum
    std::string fqn;         // "<pkg>/<Type>"
    std::uint64_t size = 0;
    std::uint64_t align = 1;
    std::uint64_t instanceSize = 0;
    std::string flags;
    std::vector<MetaField> fields;
    std::vector<std::string> members;
    std::vector<std::string> vtable;

    std::string pkg() const { return fqn.substr(0, fqn.find('/')); }
    std::string name() const {
        std::size_t slash = fqn.find_last_of('/');
        return slash == std::string::npos ? fqn : fqn.substr(slash + 1);
    }
};

struct MetaFunc {
    std::string symbol;
    std::string signature;
    std::string effects;
    std::string names;
    bool isResult = false;
    // WMTA/4: 0 — функция WrkMine, 1 — обёртка над C-символом; тогда symbol —
    // каноническое имя в мете, а звать надо `cSymbol` из библиотеки `library`.
    std::int32_t kind = 0;
    std::string cSymbol;
    std::string library;

    bool isNative() const { return kind == 1; }
};

struct MetaEvent {
    std::string fqn;
    std::string on;
    std::int32_t prio = 0;
    bool cancel = false;
    std::string handler;
    std::string effects;
};

struct MetaResolved {
    std::string pkg;
    std::string range;
    std::string resolvedVersion;
    Hash32 abiHash{};
    std::vector<std::string> symbols;
};

struct Meta {
    std::uint16_t formatVersion = 0;
    std::uint16_t compiler = 0;
    std::uint32_t flags = 0;
    std::string target;
    std::string library;
    std::string modName;   // WMTA/3: имя `mod`-объявления для wm_init/wm_unload
    Hash32 abiHash{};
    Hash32 binaryHash{};
    Hash32 trailer{};
    std::string packageName;
    std::string packageVersion;
    std::vector<std::pair<std::string, std::string>> requiresList;
    std::vector<std::pair<std::string, std::string>> provides;
    std::vector<MetaResolved> resolved;
    std::vector<MetaType> types;
    std::vector<std::pair<std::string, std::string>> consts;
    std::vector<MetaFunc> funcs;
    std::vector<std::pair<std::string, std::vector<std::string>>> vtables;
    std::vector<MetaEvent> events;
    std::size_t bytes = 0;

    bool trailerMatchesAbi() const { return trailer == abiHash; }
    // Бит 0 flags (WMTA/3): агрегаты пересекают C-границу только указателем.
    bool aggregatesByPointer() const { return (flags & 1u) != 0; }
    bool hasModName() const { return !modName.empty(); }
    // Поиск типа по "<pkg>/<Type>", "<Type>" или "Box$i32".
    const MetaType* findType(const std::string& query) const;
    const MetaFunc* findFunc(const std::string& symbol) const;
};

// Разбор из памяти. `error` — текст; `out.bytes` = сколько байт прочитано
// (должно совпасть с размером файла, иначе WML_ERR_META).
bool parseMeta(const std::uint8_t* data, std::size_t size, Meta& out, std::string& error);
bool readMeta(const std::string& path, Meta& out, std::string& error);

}  // namespace wml
