// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "json.h"

namespace wmprofile {

struct LibraryEntry {
    std::string name;      // group:artifact:version
    std::string path;      // путь относительно libraries/
    std::string url;
    std::string sha1;
    std::uint64_t size = 0;
    bool onClasspath = false;   // есть artifact (а не только natives-классификатор)
    bool present = false;       // файл лежит на диске
    bool hashOk = true;         // сверять sha1 (только для P5, заполняется по флагу)
};

struct VersionInfo {
    std::string id;
    std::string type;
    std::string releaseTime;
    std::string mainClass;
    std::string inheritsFrom;
    std::string jar;                 // id версии, чей jar грузим
    int javaMajor = 0;
    std::string javaComponent;
    int minimumLauncherVersion = 0;
    std::string assets;
    std::string assetIndexFile;
    int assetObjectFiles = 0;
    std::int64_t assetObjectCount = 0;
    Json jvmArgs = Json::array();
    Json gameArgs = Json::array();
    std::vector<LibraryEntry> libraries;
    bool jarPresent = false;
    int missingLibraries = 0;
    int hashMismatches = 0;
    int classpathEntries = 0;
};

class Minecraft {
public:
    explicit Minecraft(std::string home);

    const std::string& home() const { return home_; }
    bool exists() const;
    std::string versionsDir() const;
    std::string librariesDir() const;
    std::string assetsDir() const;

    std::vector<std::string> versionIds() const;
    // Разрешает inheritsFrom, склеивает библиотеки и аргументы, считает полноту.
    bool load(const std::string& id, VersionInfo& out, std::string& error) const;
    bool hasVersion(const std::string& id) const;
    // Путь к клиентскому jar: versions/<id>/<id>.jar, для раскладки runtime/<id>/ —
    // <home>/client.jar. Пустая строка, если файла нет.
    std::string clientJarPath(const std::string& jarId) const;

private:
    bool loadRaw(const std::string& id, Json& out, std::string& error) const;
    void apply(const Json& json, const std::string& id, VersionInfo& out) const;
    void finish(VersionInfo& out) const;
    void verifyLibraries(VersionInfo& out, bool withHashes) const;

    std::string home_;
};

std::string defaultMinecraftHome();
std::string homeOfUser();

// Совпадение group:artifact для переопределения библиотек дочерней версией.
std::string libraryKey(const std::string& name);
std::string libraryPathFromName(const std::string& name);

// Java: явный путь → JAVA_HOME → /usr/libexec/java_home -v <major> → Prism runtime → PATH.
// Возвращает путь к java или пустую строку; versionOut — строка "25.0.2".
std::string findJava(int requiredMajor, const std::string& explicitPath, std::string& versionOut);

}  // namespace wmprofile
