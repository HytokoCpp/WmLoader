// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "install.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace wmprofile {

namespace {

bool isFile(const std::string& path) {
    struct stat info {};
    return ::stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

bool isDir(const std::string& path) {
    struct stat info {};
    return ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

std::string dirName(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
}

bool mkdirs(const std::string& path) {
    return std::system(("mkdir -p \"" + path + "\"").c_str()) == 0;
}

bool copyFile(const std::string& from, const std::string& to, std::string& error) {
    if (!mkdirs(dirName(to))) {
        error = "не удалось создать каталог для " + to;
        return false;
    }
    std::ifstream in(from, std::ios::binary);
    if (!in) {
        error = "не читается " + from;
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    std::ofstream out(to, std::ios::binary);
    if (!out) {
        error = "не записывается " + to;
        return false;
    }
    out << buffer.str();
    return static_cast<bool>(out);
}

bool writeFile(const std::string& path, const std::string& text, std::string& error) {
    if (!mkdirs(dirName(path))) {
        error = "не удалось создать каталог для " + path;
        return false;
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        error = "не записывается " + path;
        return false;
    }
    out << text;
    return static_cast<bool>(out);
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

std::string trim(const std::string& text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\n' || text[begin] == '\t')) ++begin;
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\n' || text[end - 1] == '\t')) --end;
    return text.substr(begin, end - begin);
}

std::string findInPath(const std::string& name) {
    const std::string output = runCapture("command -v " + name);
    return trim(output);
}

std::vector<std::string> listDirFiles(const std::string& path) {
    std::vector<std::string> files;
    const std::string output = runCapture("ls -1 \"" + path + "\"");
    std::stringstream stream(output);
    std::string line;
    while (std::getline(stream, line)) {
        line = trim(line);
        if (!line.empty() && isFile(path + "/" + line)) files.push_back(line);
    }
    return files;
}

// Профиль загрузчика (schema 1) — не то же самое, что профиль лаунчера: первый читает
// WmPremain (`-Dwmloader.profile=<id>`), второй нужен лаунчеру. Ищем рядом с бинарником:
// dist (share/wmloader/profiles), дерево сборки (java/profiles), затем пользовательский путь.
std::string findLoaderProfile(const std::string& baseId, const std::string& explicitPath,
                              const std::string& executablePath) {
    if (!explicitPath.empty()) return isFile(explicitPath) ? explicitPath : std::string();
    const std::string fileName = "/minecraft-" + baseId + ".json";
    std::vector<std::string> roots;
    if (!executablePath.empty()) {
        const std::string binDir = dirName(executablePath);
        const std::string prefix = dirName(binDir);
        roots.push_back(prefix + "/share/wmloader/profiles");
        roots.push_back(prefix + "/java/profiles");
        roots.push_back(binDir + "/../java/profiles");
    }
    const char* home = std::getenv("HOME");
    if (home != nullptr) roots.push_back(std::string(home) + "/Documents/wm-loader/WmLoader/java/profiles");
    for (const std::string& root : roots) {
        if (isFile(root + fileName)) return root + fileName;
    }
    return std::string();
}

void step(InstallReport& report, const std::string& action, const std::string& target,
          const std::string& detail) {
    InstallStep entry;
    entry.action = action;
    entry.target = target;
    entry.detail = detail;
    report.steps.push_back(entry);
}

}  // namespace

void discoverArtifacts(const std::string& executablePath, InstallOptions& options) {
    // dist/bin/wmprofile → dist/lib/libwmloader.dylib, dist/share/wmloader/*.jar
    const std::string binDir = dirName(executablePath);
    const std::string prefix = dirName(binDir);
    if (options.agentJar.empty() && isFile(prefix + "/share/wmloader/wmloader-agent.jar")) {
        options.agentJar = prefix + "/share/wmloader/wmloader-agent.jar";
    }
    if (options.loaderJar.empty() && isFile(prefix + "/share/wmloader/wmloader.jar")) {
        options.loaderJar = prefix + "/share/wmloader/wmloader.jar";
    }
    if (options.nativeLib.empty() && isFile(prefix + "/lib/libwmloader.dylib")) {
        options.nativeLib = prefix + "/lib/libwmloader.dylib";
    }
}

bool installLoader(const InstallOptions& options, InstallReport& report, std::string& error) {
    report = InstallReport();
    const std::string home =
        options.loaderHome.empty() ? options.minecraftHome + "/wmloader" : options.loaderHome;
    const std::string dry = options.dryRun ? "[dry-run] " : "";

    // ── предусловия ──
    Minecraft minecraft(options.minecraftHome);
    if (!minecraft.exists()) {
        error = "каталог Minecraft не найден: " + options.minecraftHome +
                " (укажите --minecraft-home)";
        return false;
    }
    std::string baseId = options.baseVersion;
    std::string why;
    GenerateOptions selection;
    selection.minecraftHome = options.minecraftHome;
    selection.baseVersion = baseId;
    if (!chooseBaseVersion(minecraft, selection, baseId, why, error)) {
        return false;
    }
    VersionInfo base;
    if (!minecraft.load(baseId, base, error)) return false;

    std::string javaVersion;
    const std::string javaPath = findJava(base.javaMajor, options.javaPath, javaVersion);
    if (javaPath.empty()) {
        error = "не найдена Java " + std::to_string(base.javaMajor) + " (нужна для Minecraft " +
                baseId + ")";
        return false;
    }
    step(report, "check", "java", javaPath + " (" + javaVersion + ")");

    const std::string wrkmine = std::getenv("WRKMINE_BIN") != nullptr
                                    ? std::string(std::getenv("WRKMINE_BIN"))
                                    : findInPath("wrkmine");
    if (wrkmine.empty() || !isFile(wrkmine)) {
        ++report.warnings;
        step(report, "skip", "wrkmine",
             "компилятор не найден в PATH/WRKMINE_BIN — готовые моды (.dylib + .wmMeta) грузиться "
             "будут, исходники собирать нечем");
    } else {
        step(report, "check", "wrkmine", wrkmine + ": " + trim(runCapture("\"" + wrkmine + "\" --version")));
        const char* stdlib = std::getenv("WRKMINE_STDLIB");
        if (stdlib == nullptr || !isDir(stdlib)) {
            ++report.warnings;
            step(report, "skip", "WRKMINE_STDLIB", "не задан или не каталог — моды с use std.* не соберутся");
        } else {
            step(report, "check", "WRKMINE_STDLIB", stdlib);
        }
    }

    if (options.loaderJar.empty() || !isFile(options.loaderJar)) {
        error = "не найден jar загрузчика: " + options.loaderJar +
                " (соберите -DWMLOADER_BUILD_JAVA=ON или возьмите из dist/share/wmloader)";
        return false;
    }
    const std::string agentJar = options.agentJar.empty() ? options.loaderJar : options.agentJar;

    if (options.dryRun) {
        step(report, "copy", home + "/wmloader.jar", agentJar);
        step(report, "copy", home + "/wmloader-core.jar", options.loaderJar);
        if (!options.nativeLib.empty()) {
            step(report, "copy", home + "/lib/libwmloader.dylib", options.nativeLib);
        }
        step(report, "write", home + "/wmloader.json", "конфиг загрузчика");
        if (!options.modsSource.empty()) {
            step(report, "copy", home + "/mods/", options.modsSource);
        }
        step(report, "generate", "профиль запуска", "wmloader-" + baseId + " (" +
                                                        modeName(options.mode) + ")");
        report.profileId = "wmloader-" + baseId;
        report.ok = true;
        return true;
    }

    // ── артефакты ──
    if (!mkdirs(home)) {
        error = "не удалось создать " + home;
        return false;
    }
    const std::string installedAgent = home + "/wmloader.jar";
    const std::string installedCore = home + "/wmloader-core.jar";
    if (!copyFile(agentJar, installedAgent, error)) return false;
    report.written.push_back(installedAgent);
    step(report, "copy", installedAgent, agentJar);
    if (agentJar != options.loaderJar) {
        if (!copyFile(options.loaderJar, installedCore, error)) return false;
        report.written.push_back(installedCore);
        step(report, "copy", installedCore, options.loaderJar);
    }
    if (!options.nativeLib.empty()) {
        const std::string installedLib = home + "/lib/libwmloader.dylib";
        if (!copyFile(options.nativeLib, installedLib, error)) return false;
        report.written.push_back(installedLib);
        step(report, "copy", installedLib, options.nativeLib);
    }

    // ── моды ──
    if (!options.modsSource.empty()) {
        if (!isDir(options.modsSource)) {
            error = "не каталог с модами: " + options.modsSource;
            return false;
        }
        for (const std::string& name : listDirFiles(options.modsSource)) {
            const std::string target = home + "/mods/" + name;
            if (!copyFile(options.modsSource + "/" + name, target, error)) return false;
            report.written.push_back(target);
            step(report, "copy", target, options.modsSource + "/" + name);
        }
    }

    // ── профиль запуска ──
    GenerateOptions generate;
    generate.minecraftHome = options.minecraftHome;
    generate.baseVersion = baseId;
    generate.loaderJar = installedCore;
    generate.agentJar = installedAgent;
    generate.javaPath = options.javaPath;
    generate.outDir = home;
    generate.prismHome = options.prismHome.empty()
                             ? homeOfUser() + "/Library/Application Support/PrismLauncher"
                             : options.prismHome;
    generate.instanceName = options.instanceName;
    generate.mode = options.mode;
    generate.targetStandard = true;
    generate.targetPrism = options.targetPrism;
    generate.install = options.installToLauncher;

    ProfilePlan plan;
    if (!planProfile(generate, plan, error)) return false;
    GenerateResult result;
    if (!writeProfile(plan, generate, result, error)) return false;
    for (const std::string& path : result.written) {
        report.written.push_back(path);
        step(report, "generate", path, "профиль wmloader-" + baseId);
    }
    report.profileId = plan.id;
    report.versionJsonPath = result.versionJsonPath;

    // ── профиль загрузчика (schema 1): его читает WmPremain, а не лаунчер ──
    const std::string loaderProfilePath =
        findLoaderProfile(baseId, options.loaderProfile, options.executablePath);
    std::string loaderProfileId = "minecraft-" + baseId;
    if (!loaderProfilePath.empty()) {
        const std::string stem = loaderProfilePath.substr(loaderProfilePath.find_last_of('/') + 1);
        if (stem.size() > 5) loaderProfileId = stem.substr(0, stem.size() - 5);
        const std::string target = home + "/profiles/" + loaderProfileId + ".json";
        if (!copyFile(loaderProfilePath, target, error)) return false;
        report.written.push_back(target);
        step(report, "copy", target, loaderProfilePath + " (профиль загрузчика, schema 1)");
    } else {
        ++report.warnings;
        step(report, "skip", "профиль загрузчика",
             "не найден рядом (share/wmloader/profiles или java/profiles) — задайте --loader-profile");
    }
    report.loaderProfileId = loaderProfileId;

    // ── конфиг загрузчика ──
    const std::string configPath = home + "/wmloader.json";
    if (isFile(configPath) && !options.force) {
        ++report.warnings;
        step(report, "skip", configPath, "уже существует (перезапись — с --force)");
    } else {
        Json config = Json::object();
        config.set("profile", Json::string(report.loaderProfileId.empty()
                                               ? "minecraft-" + baseId
                                               : report.loaderProfileId));
        config.set("profilesDir", Json::string("profiles"));
        config.set("modsDir", Json::string("mods"));
        config.set("nativeLib", Json::string("lib/libwmloader.dylib"));
        config.set("mode", Json::string(modeName(options.mode)));
        config.set("side", Json::string("client"));
        config.set("strict", Json::boolean(false));
        config.set("verify", Json::boolean(true));
        config.set("contentProviders", Json::array());
        if (!writeFile(configPath, config.dump(2), error)) return false;
        report.written.push_back(configPath);
        step(report, "write", configPath, "profile=" + loaderProfileId);
    }

    // Лаунчерный профиль нужен лаунчеру, а не агенту: он лежит в <home>/versions/<id>/ и,
    // при --install, в versions/ установки. В profiles/ его не кладём — там профиль загрузчика.

    // ── манифест для --uninstall ──
    // Объединяем с прежним манифестом (повторная установка не должна «терять» уже
    // поставленные файлы) и всегда включаем конфиг, даже если он не перезаписывался.
    const std::string manifestPath = home + "/installed.json";
    std::vector<std::string> manifestFiles = report.written;
    auto addUnique = [&manifestFiles](const std::string& path) {
        for (const std::string& known : manifestFiles) {
            if (known == path) return;
        }
        manifestFiles.push_back(path);
    };
    if (isFile(configPath)) addUnique(configPath);
    {
        std::ifstream previous(manifestPath, std::ios::binary);
        if (previous) {
            std::ostringstream buffer;
            buffer << previous.rdbuf();
            std::string parseError;
            const Json old = Json::parse(buffer.str(), parseError);
            const Json& oldFiles = old.at("files");
            if (parseError.empty() && oldFiles.isArray()) {
                for (const Json& item : oldFiles.items()) {
                    if (item.isString() && isFile(item.asString())) addUnique(item.asString());
                }
            }
        }
    }
    Json manifest = Json::object();
    Json files = Json::array();
    for (const std::string& path : manifestFiles) files.push(Json::string(path));
    manifest.set("files", files);
    manifest.set("profile", Json::string(plan.id));
    if (!writeFile(manifestPath, manifest.dump(2), error)) return false;
    report.written.push_back(manifestPath);
    step(report, "write", manifestPath, "манифест установки");
    (void)dry;

    report.ok = true;
    return true;
}

bool uninstallLoader(const std::string& loaderHome, bool purge, std::vector<std::string>& removed,
                     std::string& error) {
    removed.clear();
    const std::string manifestPath = loaderHome + "/installed.json";
    std::ifstream manifest(manifestPath, std::ios::binary);
    if (!manifest) {
        error = "нет манифеста установки: " + manifestPath;
        return false;
    }
    std::ostringstream buffer;
    buffer << manifest.rdbuf();
    std::string parseError;
    const Json json = Json::parse(buffer.str(), parseError);
    if (!parseError.empty()) {
        error = manifestPath + ": " + parseError;
        return false;
    }
    const Json& files = json.at("files");
    std::vector<std::string> paths;
    if (files.isArray()) {
        for (const Json& item : files.items()) {
            if (item.isString()) paths.push_back(item.asString());
        }
    }
    // Профиль, поставленный в versions/ и Prism, тоже убираем.
    const Json& profile = json.at("profile");
    if (profile.isString()) {
        const std::string installed = loaderHome + "/../versions/" + profile.asString() + "/" +
                                      profile.asString() + ".json";
        if (isFile(installed)) paths.push_back(installed);
    }
    for (const std::string& path : paths) {
        if (!isFile(path)) continue;
        if (std::remove(path.c_str()) == 0) removed.push_back(path);
    }
    // Манифест убираем сам: он перечисляет файлы, но не себя.
    if (std::remove(manifestPath.c_str()) == 0) removed.push_back(manifestPath);

    if (purge) {
        // Пустые каталоги, которые мы создавали, — снизу вверх.
        std::vector<std::string> dirs;
        for (const std::string& path : removed) dirs.push_back(dirName(path));
        for (const std::string& dir : dirs) {
            std::system(("rmdir \"" + dir + "\" 2>/dev/null").c_str());
            std::system(("rmdir \"" + dirName(dir) + "\" 2>/dev/null").c_str());
        }
        // Остатки пустых каталогов (libraries/org/wmloader/..., versions/<id>) — одним проходом.
        std::system(("find \"" + loaderHome + "\" -type d -empty -delete 2>/dev/null").c_str());
    }
    return true;
}

}  // namespace wmprofile
