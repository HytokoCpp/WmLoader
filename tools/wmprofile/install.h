// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#pragma once

#include <string>
#include <vector>

#include "json.h"
#include "minecraft.h"
#include "profile.h"

namespace wmprofile {

struct InstallOptions {
    std::string minecraftHome;
    std::string loaderHome;       // по умолчанию <minecraft-home>/wmloader
    std::string loaderJar;        // ядро (по умолчанию берём из dist рядом с wmprofile)
    std::string agentJar;         // агент для -javaagent
    std::string nativeLib;        // libwmloader.dylib
    std::string modsSource;       // каталог с модами для копирования (необязательно)
    std::string loaderProfile;    // профиль загрузчика (schema 1); пусто — ищем рядом
    std::string executablePath;   // путь к wmprofile (для поиска профиля рядом)
    std::string baseVersion;      // версия Minecraft (по умолчанию — самая свежая полная)
    std::string javaPath;
    std::string prismHome;
    std::string instanceName;
    Mode mode = Mode::Agent;
    bool targetStandard = true;
    bool targetPrism = false;
    bool installToLauncher = true;   // класть профиль в versions/ и Prism; иначе только в <home>
    bool dryRun = false;
    bool force = false;           // перезаписать существующий wmloader.json
};

struct InstallStep {
    std::string action;   // "copy", "write", "generate", "check", "skip"
    std::string target;
    std::string detail;
};

struct InstallReport {
    std::vector<InstallStep> steps;
    std::vector<std::string> written;   // абсолютные пути созданных файлов
    std::string profileId;
    std::string loaderProfileId;
    std::string versionJsonPath;
    int warnings = 0;
    bool ok = false;
};

// Устанавливает загрузчик в <loader-home>: артефакты, конфиг, профиль запуска, моды.
bool installLoader(const InstallOptions& options, InstallReport& report, std::string& error);

// Удаляет то, что поставил installLoader (по манифесту <loader-home>/installed.json).
bool uninstallLoader(const std::string& loaderHome, bool purge, std::vector<std::string>& removed,
                     std::string& error);

// Что нашлось рядом с бинарником: dist-раскладка (bin/, lib/, share/wmloader/).
void discoverArtifacts(const std::string& executablePath, InstallOptions& options);

}  // namespace wmprofile
