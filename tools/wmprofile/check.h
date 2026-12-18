// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#pragma once

#include <string>
#include <vector>

#include "json.h"
#include "minecraft.h"

namespace wmprofile {

struct CheckItem {
    std::string code;     // WP1001..WP1011
    std::string title;
    std::string detail;
    bool fatal = true;    // в strict-режиме провал = ошибка
    bool ok = false;
    bool skipped = false;
};

struct CheckReport {
    std::string versionId;
    std::string baseId;
    std::string mode;
    std::string javaLine;
    std::vector<CheckItem> items;
    Json json = Json::object();
    int failures = 0;
    int warnings = 0;

    bool ok() const { return failures == 0; }
};

struct CheckOptions {
    std::string profileJson;      // <out>/versions/<id>/<id>.json
    std::string minecraftHome;
    std::string javaPath;
    std::string prismInstance;    // каталог Prism-инстанса (для P10)
    std::string gameRoot;         // корень игры (libraries/, assets/); по умолчанию — рядом с профилем
    bool strict = false;
    bool jvmCheck = false;
    bool verbose = false;
};

// P1…P11 (отчёт WMLO-5 §3.5). Возвращает false только при невозможности прочитать профиль.
bool runChecks(const CheckOptions& options, CheckReport& report, std::string& error);

}  // namespace wmprofile
