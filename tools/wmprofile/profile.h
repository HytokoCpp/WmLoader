// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "json.h"
#include "minecraft.h"

namespace wmprofile {

enum class Mode { Agent, ClassLoader };

std::string modeName(Mode mode);
bool parseMode(const std::string& text, Mode& mode);

struct GenerateOptions {
    std::string minecraftHome;
    std::string baseVersion;          // пусто — выбрать автоматически
    std::string loaderJar;            // путь к wmloader.jar (ядро, идёт в libraries)
    std::string agentJar;             // путь к wmloader-agent.jar (нужен режиму A); пусто = loaderJar
    std::string loaderVersion = "1.0.0";
    std::string javaPath;             // пусто — найти по javaVersion.majorVersion
    std::string outDir;               // куда писать профиль
    std::string prismHome;            // каталог PrismLauncher (для --target prism)
    std::string instanceName;         // имя Prism-инстанса (по умолчанию wmloader-<base>)
    Mode mode = Mode::Agent;
    bool targetStandard = true;
    bool targetPrism = false;
    bool install = false;             // копировать в реальные versions/ и Prism-каталог
    bool allowMissing = false;        // генерировать даже при отсутствующих библиотеках
    bool localHint = false;           // добавить MMC-hint: local к библиотеке Prism
};

struct ProfilePlan {
    std::string baseId;
    std::string id;                   // wmloader-<base>
    std::string loaderName;           // org.wmloader:wmloader:<version>
    std::string loaderLibraryPath;    // org/wmloader/wmloader/<version>/wmloader-<version>.jar
    std::string jarSha1;
    std::uint64_t jarSize = 0;
    std::string agentJar;             // фактический путь агента
    std::string agentSha1;
    std::uint64_t agentSize = 0;
    VersionInfo base;
    Json document;
    std::string javaPath;
    std::string javaVersion;
    std::vector<std::string> notes;   // что генератор сделал/заметил
};

struct GenerateResult {
    ProfilePlan plan;
    std::string versionJsonPath;
    std::string gameJarPath;          // ${game_directory}/wmloader/wmloader.jar
    std::string prismMetaPath;
    std::string prismInstanceDir;
    std::string launchScriptPath;
    std::vector<std::string> written;
};

// Выбор базовой версии: явная, иначе самая свежая полная, иначе самая свежая вообще.
bool chooseBaseVersion(const Minecraft& minecraft, const GenerateOptions& options,
                       std::string& baseId, std::string& why, std::string& error);

bool planProfile(const GenerateOptions& options, ProfilePlan& plan, std::string& error);
bool writeProfile(const ProfilePlan& plan, const GenerateOptions& options,
                  GenerateResult& result, std::string& error);

// Склейка: базовые аргументы и библиотеки + наши правки из дочернего json.
void mergeGenerated(const VersionInfo& base, const Json& child, VersionInfo& out);

}  // namespace wmprofile
