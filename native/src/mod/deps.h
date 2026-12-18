// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Резолв зависимостей модов из нашего store и проверка контракта.
//
// Store — та же раскладка, что у WrkMine: `<store>/<pkg>/<version>/` внутри
// `<Mod>.wmMeta`, `lib<Mod>.dylib` и `wrkmine.pkg`. Ядро не полагается на то,
// что dyld сам подтянет зависимость по LC_LOAD_DYLIB: библиотека зависимостей
// грузится явно, до потребителя, и её контракт проверяется по .wmMeta.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "meta/wmta2.h"
#include "wml_internal.h"

namespace wml {

struct DepEntry {
    std::string package;
    std::string range;
    std::string resolvedVersion;
    std::string dir;
    std::string metaPath;
    std::string libraryPath;
    Hash32 expectedAbi{};
    Hash32 actualAbi{};
    bool pinned = false;   // версия взята как pinned из resolvedRequires
    bool ok = false;
    bool libraryLoaded = false;
    std::string reason;
    Meta meta;
};

// Сравнение версий как в WrkMine (v1.2 < v1.10, отсутствующие части = 0).
int compareVersions(const std::string& a, const std::string& b);
// Диапазоны WrkMine: "any", "pinned X", "A..B", иначе caret-семантика (тот же major).
bool versionSatisfies(const std::string& version, const std::string& range);

// Резолв и проверка всех зависимостей, которые заявлены в метаданных модов,
// плюс загрузка их библиотек и вызов wm_init (если это не мод из набора).
int32_t resolveDependencies(const std::vector<std::string>& packagesInSet);

}  // namespace wml
