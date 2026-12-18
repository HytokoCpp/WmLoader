// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "minecraft.h"

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

#include "sha1.h"

namespace wmprofile {

namespace {

bool readFile(const std::string& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::ostringstream buffer;
    buffer << file.rdbuf();
    out = buffer.str();
    return true;
}

bool isDirectory(const std::string& path) {
    struct stat info {};
    return ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

bool isFile(const std::string& path) {
    struct stat info {};
    return ::stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

std::vector<std::string> listDir(const std::string& path) {
    std::vector<std::string> out;
    std::string command = "ls -1 \"" + path + "\" 2>/dev/null";
    if (FILE* pipe = ::popen(command.c_str(), "r")) {
        char line[512];
        while (std::fgets(line, sizeof(line), pipe) != nullptr) {
            std::string entry(line);
            while (!entry.empty() && (entry.back() == '\n' || entry.back() == '\r')) {
                entry.pop_back();
            }
            if (!entry.empty()) out.push_back(entry);
        }
        ::pclose(pipe);
    }
    return out;
}

std::string runCapture(const std::string& command) {
    std::string out;
    if (FILE* pipe = ::popen((command + " 2>&1").c_str(), "r")) {
        char buffer[4096];
        while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) out += buffer;
        ::pclose(pipe);
    }
    return out;
}

}  // namespace

std::string homeOfUser() {
    if (const char* home = std::getenv("HOME")) return std::string(home);
    return std::string();
}

std::string defaultMinecraftHome() {
    if (const char* custom = std::getenv("WMLOADER_MINECRAFT_HOME")) {
        if (*custom != '\0') return std::string(custom);
    }
    return homeOfUser() + "/Library/Application Support/minecraft";
}

std::string libraryKey(const std::string& name) {
    const std::size_t first = name.find(':');
    if (first == std::string::npos) return name;
    const std::size_t second = name.find(':', first + 1);
    if (second == std::string::npos) return name.substr(0, first + 1);
    return name.substr(0, second);
}

std::string libraryPathFromName(const std::string& name) {
    std::vector<std::string> parts;
    std::stringstream stream(name);
    std::string piece;
    while (std::getline(stream, piece, ':')) parts.push_back(piece);
    if (parts.size() < 3) return std::string();
    std::string group = parts[0];
    for (char& c : group) {
        if (c == '.') c = '/';
    }
    const std::string& artifact = parts[1];
    std::string version = parts[2];
    std::string classifier;
    if (parts.size() >= 4) classifier = parts[3];
    std::string file = artifact + "-" + version;
    if (!classifier.empty()) file += "-" + classifier;
    file += ".jar";
    return group + "/" + artifact + "/" + version + "/" + file;
}

Minecraft::Minecraft(std::string home) : home_(std::move(home)) {}

bool Minecraft::exists() const {
    // Две раскладки: обычный .minecraft с versions/<id>/<id>.json и «каталог версии»
    // (runtime/26.3 из tools/fetch-vanilla.sh), где json лежит прямо в каталоге.
    if (isDirectory(versionsDir())) return true;
    for (const std::string& entry : listDir(home_)) {
        if (entry.size() > 5 && entry.compare(entry.size() - 5, 5, ".json") == 0 &&
            entry != "version_manifest_v2.json") {
            return true;
        }
    }
    return false;
}

std::string Minecraft::versionsDir() const { return home_ + "/versions"; }
std::string Minecraft::librariesDir() const { return home_ + "/libraries"; }
std::string Minecraft::assetsDir() const { return home_ + "/assets"; }

std::vector<std::string> Minecraft::versionIds() const {
    std::vector<std::string> ids;
    if (isDirectory(versionsDir())) {
        for (const std::string& entry : listDir(versionsDir())) {
            if (isFile(versionsDir() + "/" + entry + "/" + entry + ".json")) ids.push_back(entry);
        }
    }
    if (ids.empty()) {
        // Плоская раскладка: каталог версии (runtime/26.3).
        for (const std::string& entry : listDir(home_)) {
            if (entry.size() > 5 && entry.compare(entry.size() - 5, 5, ".json") == 0 &&
                entry != "version_manifest_v2.json") {
                ids.push_back(entry.substr(0, entry.size() - 5));
            }
        }
    }
    return ids;
}

std::string Minecraft::clientJarPath(const std::string& jarId) const {
    const std::string nested = versionsDir() + "/" + jarId + "/" + jarId + ".jar";
    if (isFile(nested)) return nested;
    const std::string flat = home_ + "/client.jar";
    if (isFile(flat)) return flat;
    const std::string flatNamed = home_ + "/" + jarId + ".jar";
    if (isFile(flatNamed)) return flatNamed;
    return std::string();
}

bool Minecraft::hasVersion(const std::string& id) const {
    return isFile(versionsDir() + "/" + id + "/" + id + ".json") ||
           isFile(home_ + "/" + id + ".json");
}

bool Minecraft::loadRaw(const std::string& id, Json& out, std::string& error) const {
    std::string path = versionsDir() + "/" + id + "/" + id + ".json";
    if (!isFile(path)) path = home_ + "/" + id + ".json";   // раскладка runtime/<id>/
    std::string text;
    if (!readFile(path, text)) {
        error = "нет файла версии: " + path;
        return false;
    }
    std::string parseError;
    out = Json::parse(text, parseError);
    if (!parseError.empty()) {
        error = path + ": " + parseError;
        return false;
    }
    if (!out.isObject()) {
        error = path + ": ожидался объект";
        return false;
    }
    return true;
}

void Minecraft::apply(const Json& json, const std::string& id, VersionInfo& out) const {
    if (out.id.empty()) out.id = id;
    const Json& type = json.at("type");
    if (type.isString() && out.type.empty()) out.type = type.asString();
    const Json& release = json.at("releaseTime");
    if (release.isString() && out.releaseTime.empty()) out.releaseTime = release.asString();
    const Json& mainClass = json.at("mainClass");
    if (mainClass.isString() && !mainClass.asString().empty()) out.mainClass = mainClass.asString();
    const Json& inherits = json.at("inheritsFrom");
    if (inherits.isString() && !inherits.asString().empty()) out.inheritsFrom = inherits.asString();
    const Json& jar = json.at("jar");
    if (jar.isString() && !jar.asString().empty()) out.jar = jar.asString();
    const Json& assets = json.at("assets");
    if (assets.isString() && !assets.asString().empty()) out.assets = assets.asString();
    const Json& assetIndex = json.at("assetIndex");
    if (assetIndex.isObject() && assetIndex.at("id").isString()) {
        out.assets = assetIndex.at("id").asString();
    }
    const Json& javaVersion = json.at("javaVersion");
    if (javaVersion.isObject()) {
        const int major = static_cast<int>(javaVersion.at("majorVersion").asInt());
        if (major > 0) out.javaMajor = major;
        const Json& component = javaVersion.at("component");
        if (component.isString()) out.javaComponent = component.asString();
    }
    const int minimum = static_cast<int>(json.at("minimumLauncherVersion").asInt());
    if (minimum > 0) out.minimumLauncherVersion = minimum;

    const Json& libraries = json.at("libraries");
    if (libraries.isArray()) {
        // Библиотеки дочерней версии идут первыми и переопределяют одноимённые (group:artifact).
        std::vector<LibraryEntry> child;
        for (const Json& item : libraries.items()) {
            LibraryEntry entry;
            const Json& name = item.at("name");
            if (!name.isString()) continue;
            entry.name = name.asString();
            const Json& downloads = item.at("downloads");
            const Json& artifact = downloads.at("artifact");
            if (artifact.isObject()) {
                if (artifact.at("path").isString()) entry.path = artifact.at("path").asString();
                if (artifact.at("url").isString()) entry.url = artifact.at("url").asString();
                if (artifact.at("sha1").isString()) entry.sha1 = artifact.at("sha1").asString();
                entry.size = static_cast<std::uint64_t>(artifact.at("size").asInt());
                entry.onClasspath = true;
            }
            if (entry.path.empty()) {
                entry.path = libraryPathFromName(entry.name);
                entry.onClasspath = !entry.path.empty() && entry.path.find("natives") == std::string::npos;
            }
            child.push_back(entry);
        }
        for (const LibraryEntry& entry : child) {
            const std::string key = libraryKey(entry.name);
            bool replaced = false;
            for (LibraryEntry& existing : out.libraries) {
                if (libraryKey(existing.name) == key) {
                    existing = entry;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) out.libraries.push_back(entry);
        }
    }

    const Json& arguments = json.at("arguments");
    if (arguments.isObject()) {
        const Json& jvm = arguments.at("jvm");
        if (jvm.isArray()) {
            for (const Json& item : jvm.items()) out.jvmArgs.push(item);
        }
        const Json& game = arguments.at("game");
        if (game.isArray()) {
            for (const Json& item : game.items()) out.gameArgs.push(item);
        }
    }
    const Json& legacy = json.at("minecraftArguments");
    if (legacy.isString() && out.gameArgs.size() == 0) {
        std::stringstream stream(legacy.asString());
        std::string token;
        while (stream >> token) out.gameArgs.push(Json::string(token));
    }
}

void Minecraft::verifyLibraries(VersionInfo& out, bool withHashes) const {
    out.missingLibraries = 0;
    out.hashMismatches = 0;
    out.classpathEntries = 0;
    for (LibraryEntry& entry : out.libraries) {
        if (!entry.onClasspath) continue;
        ++out.classpathEntries;
        const std::string path = librariesDir() + "/" + entry.path;
        entry.present = isFile(path);
        if (!entry.present) {
            ++out.missingLibraries;
            entry.hashOk = false;
            continue;
        }
        if (withHashes && !entry.sha1.empty()) {
            std::string hex;
            std::string error;
            if (sha1File(path, hex, error) && hex != entry.sha1) {
                entry.hashOk = false;
                ++out.hashMismatches;
            }
        }
    }
}

void Minecraft::finish(VersionInfo& out) const {
    if (out.jar.empty()) out.jar = out.id;
    out.jarPresent = !clientJarPath(out.jar).empty();

    if (!out.assets.empty()) {
        out.assetIndexFile = assetsDir() + "/indexes/" + out.assets + ".json";
        std::string text;
        if (readFile(out.assetIndexFile, text)) {
            std::string parseError;
            const Json index = Json::parse(text, parseError);
            if (parseError.empty()) {
                const Json& objects = index.at("objects");
                out.assetObjectCount = static_cast<std::int64_t>(objects.size());
                // Считаем по каталогу assets/objects: файлы разложены по двум hex-буквам.
                out.assetObjectFiles = 0;
                for (const std::string& prefix : listDir(assetsDir() + "/objects")) {
                    if (prefix.size() != 2) continue;
                    out.assetObjectFiles += static_cast<int>(listDir(assetsDir() + "/objects/" + prefix).size());
                }
            }
        }
    }
}

bool Minecraft::load(const std::string& id, VersionInfo& out, std::string& error) const {
    out = VersionInfo();
    Json json;
    if (!loadRaw(id, json, error)) return false;
    apply(json, id, out);

    // inheritsFrom: не глубже пяти уровней, циклы отсекаем.
    std::string parent = out.inheritsFrom;
    int depth = 0;
    std::vector<std::string> seen{id};
    while (!parent.empty()) {
        if (++depth > 5) {
            error = "слишком глубокая цепочка inheritsFrom у " + id;
            return false;
        }
        for (const std::string& visited : seen) {
            if (visited == parent) {
                error = "цикл inheritsFrom: " + id + " → " + parent;
                return false;
            }
        }
        seen.push_back(parent);
        Json parentJson;
        if (!loadRaw(parent, parentJson, error)) return false;
        apply(parentJson, parent, out);
        const Json& next = parentJson.at("inheritsFrom");
        parent = next.isString() ? next.asString() : std::string();
    }

    finish(out);
    verifyLibraries(out, false);
    return true;
}

std::string findJava(int requiredMajor, const std::string& explicitPath, std::string& versionOut) {
    versionOut.clear();
    auto probe = [&](const std::string& candidate) -> std::string {
        if (candidate.empty() || !isFile(candidate)) return std::string();
        const std::string output = runCapture("\"" + candidate + "\" -version");
        const std::size_t quote = output.find('"');
        if (quote == std::string::npos) return std::string();
        const std::size_t end = output.find('"', quote + 1);
        if (end == std::string::npos) return std::string();
        versionOut = output.substr(quote + 1, end - quote - 1);
        return candidate;
    };

    std::vector<std::string> candidates;
    if (!explicitPath.empty()) candidates.push_back(explicitPath);
    if (const char* javaHome = std::getenv("JAVA_HOME")) {
        candidates.push_back(std::string(javaHome) + "/bin/java");
    }
    if (requiredMajor > 0) {
        const std::string home = runCapture("/usr/libexec/java_home -v " +
                                            std::to_string(requiredMajor));
        std::string trimmed = home;
        while (!trimmed.empty() && (trimmed.back() == '\n' || trimmed.back() == ' ')) {
            trimmed.pop_back();
        }
        if (trimmed.find("Unable") == std::string::npos) {
            candidates.push_back(trimmed + "/bin/java");
        }
        // Prism держит свои рантаймы в каталоге установки.
        const std::string prismJava = homeOfUser() + "/Library/Application Support/PrismLauncher/java";
        for (const std::string& runtime : listDir(prismJava)) {
            candidates.push_back(prismJava + "/" + runtime + "/bin/java");
        }
    }
    candidates.push_back("/usr/bin/java");

    for (const std::string& candidate : candidates) {
        const std::string found = probe(candidate);
        if (found.empty()) continue;
        if (requiredMajor <= 0) return found;
        // "25.0.2", "1.8.0_412", "24" — major берём первым числом.
        int major = std::atoi(versionOut.c_str());
        if (major == 1) {
            const std::size_t dot = versionOut.find('.');
            if (dot != std::string::npos) major = std::atoi(versionOut.c_str() + dot + 1);
        }
        if (major == requiredMajor) return found;
    }
    return std::string();
}

}  // namespace wmprofile
