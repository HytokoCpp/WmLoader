// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "profile.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "sha1.h"

namespace wmprofile {

namespace {

bool writeFile(const std::string& path, const std::string& text, std::string& error) {
    const std::size_t slash = path.find_last_of('/');
    if (slash != std::string::npos) {
        const std::string dir = path.substr(0, slash);
        if (!dir.empty()) {
            std::string command = "mkdir -p \"" + dir + "\"";
            if (std::system(command.c_str()) != 0) {
                error = "не удалось создать каталог " + dir;
                return false;
            }
        }
    }
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        error = "не удалось записать " + path;
        return false;
    }
    file << text;
    return static_cast<bool>(file);
}

bool copyFile(const std::string& from, const std::string& to, std::string& error) {
    const std::size_t slash = to.find_last_of('/');
    if (slash != std::string::npos) {
        std::string command = "mkdir -p \"" + to.substr(0, slash) + "\"";
        if (std::system(command.c_str()) != 0) {
            error = "не удалось создать каталог для " + to;
            return false;
        }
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

bool fileExists(const std::string& path) {
    struct stat info {};
    return ::stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

bool dirExists(const std::string& path) {
    struct stat info {};
    return ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

bool mkdirs(const std::string& path) {
    return std::system(("mkdir -p \"" + path + "\"").c_str()) == 0;
}

}  // namespace

std::string modeName(Mode mode) {
    return mode == Mode::Agent ? "agent" : "classloader";
}

bool parseMode(const std::string& text, Mode& mode) {
    if (text == "agent") {
        mode = Mode::Agent;
        return true;
    }
    if (text == "classloader") {
        mode = Mode::ClassLoader;
        return true;
    }
    return false;
}

bool chooseBaseVersion(const Minecraft& minecraft, const GenerateOptions& options,
                       std::string& baseId, std::string& why, std::string& error) {
    if (!options.baseVersion.empty()) {
        if (!minecraft.hasVersion(options.baseVersion)) {
            error = "версия " + options.baseVersion + " не установлена в " + minecraft.home();
            return false;
        }
        baseId = options.baseVersion;
        why = "задана явно (--version)";
        return true;
    }
    const std::vector<std::string> ids = minecraft.versionIds();
    if (ids.empty()) {
        error = "в " + minecraft.versionsDir() + " нет ни одной версии";
        return false;
    }
    VersionInfo best;
    VersionInfo newest;
    std::string newestId;
    for (const std::string& id : ids) {
        VersionInfo info;
        std::string loadError;
        if (!minecraft.load(id, info, loadError)) continue;
        if (newestId.empty() || info.releaseTime > newest.releaseTime) {
            newest = info;
            newestId = id;
        }
        // Полнота версии — это библиотеки. Ресурсы (assets) лаунчер докачает сам, поэтому
        // их отсутствие не мешает выбрать версию по умолчанию.
        if (info.missingLibraries == 0) {
            if (baseId.empty() || info.releaseTime > best.releaseTime) {
                best = info;
                baseId = id;
            }
        }
    }
    if (!baseId.empty()) {
        why = "самая свежая полная версия (все библиотеки и asset index на диске)";
        return true;
    }
    if (newestId.empty()) {
        error = "ни один versions/*/*.json не разобрался";
        return false;
    }
    baseId = newestId;
    why = "самая свежая версия, но у неё отсутствуют библиотеки — профиль будет неполным";
    return true;
}

void mergeGenerated(const VersionInfo& base, const Json& child, VersionInfo& out) {
    out = base;
    const Json& mainClass = child.at("mainClass");
    if (mainClass.isString()) out.mainClass = mainClass.asString();
    const Json& jar = child.at("jar");
    if (jar.isString()) out.jar = jar.asString();
    const Json& assets = child.at("assets");
    if (assets.isString()) out.assets = assets.asString();

    const Json& libraries = child.at("libraries");
    if (libraries.isArray()) {
        for (const Json& item : libraries.items()) {
            LibraryEntry entry;
            entry.name = item.at("name").asString();
            const Json& artifact = item.at("downloads").at("artifact");
            if (artifact.isObject()) {
                entry.path = artifact.at("path").asString();
                entry.sha1 = artifact.at("sha1").asString();
                entry.size = static_cast<std::uint64_t>(artifact.at("size").asInt());
                entry.url = artifact.at("url").asString();
                entry.onClasspath = true;
            }
            if (entry.path.empty()) entry.path = libraryPathFromName(entry.name);
            const std::string key = libraryKey(entry.name);
            bool replaced = false;
            for (LibraryEntry& existing : out.libraries) {
                if (libraryKey(existing.name) == key) {
                    existing = entry;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) out.libraries.insert(out.libraries.begin(), entry);
        }
    }

    const Json& arguments = child.at("arguments");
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
}

bool planProfile(const GenerateOptions& options, ProfilePlan& plan, std::string& error) {
    plan = ProfilePlan();
    if (options.outDir.empty()) {
        error = "не задан каталог вывода (--out)";
        return false;
    }
    if (options.loaderJar.empty() || !fileExists(options.loaderJar)) {
        error = "не найден jar загрузчика (--loader-jar): " + options.loaderJar;
        return false;
    }
    Minecraft minecraft(options.minecraftHome);
    if (!minecraft.exists()) {
        error = "каталог Minecraft не найден: " + options.minecraftHome;
        return false;
    }
    std::string why;
    if (!chooseBaseVersion(minecraft, options, plan.baseId, why, error)) return false;
    plan.notes.push_back("базовая версия: " + plan.baseId + " (" + why + ")");

    if (!minecraft.load(plan.baseId, plan.base, error)) return false;
    if (plan.base.missingLibraries > 0 && !options.allowMissing) {
        error = "у версии " + plan.baseId + " отсутствуют библиотеки (" +
                std::to_string(plan.base.missingLibraries) +
                "), профиль получится нерабочим; используйте --allow-missing для отчёта";
        return false;
    }
    if (plan.base.missingLibraries > 0) {
        plan.notes.push_back("внимание: отсутствует библиотек " +
                             std::to_string(plan.base.missingLibraries));
    }

    std::string sha1;
    std::string shaError;
    if (!sha1File(options.loaderJar, sha1, shaError)) {
        error = shaError;
        return false;
    }
    plan.jarSha1 = sha1;
    struct stat info {};
    plan.jarSize = ::stat(options.loaderJar.c_str(), &info) == 0
                       ? static_cast<std::uint64_t>(info.st_size)
                       : 0;

    plan.agentJar = options.agentJar.empty() ? options.loaderJar : options.agentJar;
    std::string agentSha1;
    std::string agentError;
    if (!fileExists(plan.agentJar) || !sha1File(plan.agentJar, agentSha1, agentError)) {
        error = "не читается jar агента: " + plan.agentJar;
        return false;
    }
    plan.agentSha1 = agentSha1;
    plan.agentSize = ::stat(plan.agentJar.c_str(), &info) == 0
                         ? static_cast<std::uint64_t>(info.st_size)
                         : 0;

    plan.id = "wmloader-" + plan.baseId;
    plan.loaderName = "org.wmloader:wmloader:" + options.loaderVersion;
    plan.loaderLibraryPath = "org/wmloader/wmloader/" + options.loaderVersion + "/wmloader-" +
                             options.loaderVersion + ".jar";

    plan.javaPath = findJava(plan.base.javaMajor, options.javaPath, plan.javaVersion);
    if (plan.javaPath.empty()) {
        plan.notes.push_back("Java " + std::to_string(plan.base.javaMajor) +
                             " не найдена — профиль собран, но запуск не пройдёт проверку P7");
    } else {
        plan.notes.push_back("Java: " + plan.javaPath + " (" + plan.javaVersion + ")");
    }

    Json document = Json::object();
    document.set("id", Json::string(plan.id));
    document.set("inheritsFrom", Json::string(plan.baseId));
    document.set("type", Json::string(plan.base.type.empty() ? "release" : plan.base.type));
    if (!plan.base.releaseTime.empty()) {
        document.set("releaseTime", Json::string(plan.base.releaseTime));
    }
    document.set("mainClass", Json::string(options.mode == Mode::Agent
                                               ? plan.base.mainClass
                                               : "net.wmloader.bootstrap.WmBootstrap"));
    if (!plan.base.jar.empty()) document.set("jar", Json::string(plan.base.jar));
    document.set("assets", Json::string(plan.base.assets));

    Json jvm = Json::array();
    if (options.mode == Mode::Agent) {
        jvm.push(Json::string("-javaagent:${game_directory}/wmloader/wmloader.jar"));
    }
    jvm.push(Json::string("-Dwmloader.home=${game_directory}/wmloader"));
    jvm.push(Json::string("-Dwmloader.mods=${game_directory}/mods"));
    jvm.push(Json::string("-Dwmloader.profile=${version_name}"));
    jvm.push(Json::string(std::string("-Dwmloader.mode=") + modeName(options.mode)));
    if (options.mode == Mode::ClassLoader) {
        jvm.push(Json::string(std::string("-Dwmloader.targetMainClass=") + plan.base.mainClass));
    }
    jvm.push(Json::string("-XX:+CreateCoredumpOnCrash"));

    Json arguments = Json::object();
    arguments.set("game", Json::array());
    arguments.set("jvm", jvm);
    document.set("arguments", arguments);

    Json library = Json::object();
    library.set("name", Json::string(plan.loaderName));
    Json artifact = Json::object();
    artifact.set("path", Json::string(plan.loaderLibraryPath));
    artifact.set("sha1", Json::string(plan.jarSha1));
    artifact.set("size", Json::number(static_cast<double>(plan.jarSize)));
    artifact.set("url", Json::string(""));
    Json downloads = Json::object();
    downloads.set("artifact", artifact);
    library.set("downloads", downloads);
    Json libraries = Json::array();
    libraries.push(library);
    document.set("libraries", libraries);

    plan.document = document;
    return true;
}

bool writeProfile(const ProfilePlan& plan, const GenerateOptions& options,
                  GenerateResult& result, std::string& error) {
    result = GenerateResult();
    result.plan = plan;

    const std::string versionDir = options.outDir + "/versions/" + plan.id;
    result.versionJsonPath = versionDir + "/" + plan.id + ".json";
    if (!writeFile(result.versionJsonPath, plan.document.dump(2), error)) return false;
    result.written.push_back(result.versionJsonPath);

    // jar для -javaagent живёт рядом с игрой: ${game_directory}/wmloader/wmloader.jar
    result.gameJarPath = options.outDir + "/wmloader/wmloader.jar";
    if (!copyFile(plan.agentJar, result.gameJarPath, error)) return false;
    result.written.push_back(result.gameJarPath);

    // библиотечная копия нужна режиму B (её лаунчер положит в -cp)
    const std::string libraryPath =
        options.outDir + "/libraries/" + plan.loaderLibraryPath;
    if (!copyFile(options.loaderJar, libraryPath, error)) return false;
    result.written.push_back(libraryPath);

    if (options.targetPrism && !options.prismHome.empty()) {
        const std::string prismHome = options.prismHome;
        const std::string instanceName =
            options.instanceName.empty() ? plan.id : options.instanceName;
        result.prismMetaPath =
            prismHome + "/meta/org.wmloader/" + options.loaderVersion + ".json";
        result.prismInstanceDir = prismHome + "/instances/" + instanceName;

        Json component = Json::object();
        component.set("formatVersion", Json::number(1));
        component.set("uid", Json::string("org.wmloader"));
        component.set("version", Json::string(options.loaderVersion));
        component.set("name", Json::string("WmLoader"));
        component.set("order", Json::number(100));
        component.set("type", Json::string("release"));
        component.set("releaseTime", Json::string(plan.base.releaseTime));
        Json requiresList = Json::array();   // `requires` — зарезервировано в C++20
        Json requireItem = Json::object();
        requireItem.set("equals", Json::string(plan.baseId));
        requireItem.set("uid", Json::string("net.minecraft"));
        requiresList.push(requireItem);
        component.set("requires", requiresList);
        if (options.mode == Mode::ClassLoader) {
            component.set("mainClass", Json::string("net.wmloader.bootstrap.WmBootstrap"));
        }

        const std::string prismLibrary =
            prismHome + "/libraries/" + plan.loaderLibraryPath;
        Json prismArtifact = Json::object();
        prismArtifact.set("path", Json::string(plan.loaderLibraryPath));
        prismArtifact.set("sha1", Json::string(plan.jarSha1));
        prismArtifact.set("size", Json::number(static_cast<double>(plan.jarSize)));
        prismArtifact.set("url", Json::string(""));
        Json prismLibraryEntry = Json::object();
        prismLibraryEntry.set("name", Json::string(plan.loaderName));
        Json prismDownloads = Json::object();
        prismDownloads.set("artifact", prismArtifact);
        prismLibraryEntry.set("downloads", prismDownloads);
        if (options.localHint) prismLibraryEntry.set("MMC-hint", Json::string("local"));
        Json componentLibraries = Json::array();
        componentLibraries.push(prismLibraryEntry);
        component.set("libraries", componentLibraries);

        Json jvmArgs = Json::array();
        jvmArgs.push(Json::string("-javaagent:" + prismLibrary));
        jvmArgs.push(Json::string("-Dwmloader.home=${instance_root}/wmloader"));
        jvmArgs.push(Json::string("-Dwmloader.mods=${instance_root}/mods"));
        jvmArgs.push(Json::string(std::string("-Dwmloader.mode=") + modeName(options.mode)));
        jvmArgs.push(Json::string("-XX:+CreateCoredumpOnCrash"));
        component.set("+jvmArgs", jvmArgs);

        if (!writeFile(result.prismMetaPath, component.dump(2), error)) return false;
        result.written.push_back(result.prismMetaPath);

        Json pack = Json::object();
        pack.set("formatVersion", Json::number(1));
        Json components = Json::array();
        Json vanilla = Json::object();
        vanilla.set("uid", Json::string("net.minecraft"));
        vanilla.set("version", Json::string(plan.baseId));
        vanilla.set("important", Json::boolean(true));
        components.push(vanilla);
        Json ours = Json::object();
        ours.set("uid", Json::string("org.wmloader"));
        ours.set("version", Json::string(options.loaderVersion));
        components.push(ours);
        pack.set("components", components);
        const std::string packPath = result.prismInstanceDir + "/mmc-pack.json";
        if (!writeFile(packPath, pack.dump(2), error)) return false;
        result.written.push_back(packPath);

        std::ostringstream cfg;
        cfg << "[General]\n"
            << "ConfigVersion=1.3\n"
            << "InstanceType=OneSix\n"
            << "name=WmLoader " << plan.baseId << "\n"
            << "OverrideMemory=true\n"
            << "MinMemAlloc=2048\n"
            << "MaxMemAlloc=8192\n";
        if (!plan.javaPath.empty()) {
            cfg << "JavaPath=" << plan.javaPath << "\n"
                << "OverrideJavaLocation=true\n";
        }
        const std::string cfgPath = result.prismInstanceDir + "/instance.cfg";
        if (!writeFile(cfgPath, cfg.str(), error)) return false;
        result.written.push_back(cfgPath);

        if (!copyFile(options.loaderJar, prismLibrary, error)) return false;
        result.written.push_back(prismLibrary);
    }

    // launch.sh — проверочный запуск без лаунчера (и единственный способ проверить режим B,
    // которому нужен свой classpath без client.jar). Пути берём из реальной раскладки:
    // агент лежит рядом со скриптом (<out>/wmloader/wmloader.jar), библиотеки и jar игры —
    // из установленного Minecraft. Скрипт сам проверяет наличие файлов и объясняет отказ.
    {
        const std::string agentPath = options.outDir + "/wmloader/wmloader.jar";
        const std::string corePath =
            options.outDir + "/libraries/" + plan.loaderLibraryPath;
        Minecraft jarMinecraft(options.minecraftHome);
        std::string clientJar = jarMinecraft.clientJarPath(plan.base.jar);
        if (clientJar.empty()) {
            clientJar = options.minecraftHome + "/versions/" + plan.base.jar + "/" +
                        plan.base.jar + ".jar";
        }

        std::ostringstream script;
        script << "#!/usr/bin/env bash\n"
               << "# SPDX-FileCopyrightText: 2026 Hytoko_cpp\n"
               << "# SPDX-License-Identifier: PolyForm-Strict-1.0.0\n"
               << "# Сгенерировано wmprofile для " << plan.id << " (режим "
               << modeName(options.mode) << ").\n"
               << "# Запускает игру с загрузчиком без лаунчера. `--dry-run` проверяет раскладку\n"
               << "# и печатает команду, не запуская клиент.\n"
               << "set -u\n"
               << "HERE=\"$(cd \"$(dirname \"$0\")\" && pwd)\"\n"
               << "DRY=0\n"
               << "if [ \"${1:-}\" = \"--dry-run\" ]; then DRY=1; shift; fi\n"
               << "die() { echo \"launch: $*\" >&2; exit 2; }\n"
               << "JAVA=\"" << (plan.javaPath.empty() ? "java" : plan.javaPath) << "\"\n"
               << "if [ ! -x \"$JAVA\" ]; then JAVA=$(command -v java || true); fi\n"
               << "if [ -z \"$JAVA\" ]; then die \"нет Java 25 — задайте JAVA_HOME или --java\"; fi\n"
               << "AGENT=\"" << agentPath << "\"\n"
               << "CORE=\"" << corePath << "\"\n"
               << "CLIENT_JAR=\"" << clientJar << "\"\n"
               << "CP=\"\"\n"
               << "add_cp() { if [ ! -f \"$1\" ]; then die \"нет библиотеки: $1\"; fi; "
                  "CP=\"$CP:$1\"; }\n";
        if (options.mode == Mode::ClassLoader) script << "add_cp \"$CORE\"\n";
        for (const LibraryEntry& library : plan.base.libraries) {
            if (!library.onClasspath) continue;
            if (library.path.find("natives") != std::string::npos) continue;   // только classpath
            script << "add_cp \"" << options.minecraftHome << "/libraries/" << library.path
                   << "\"\n";
        }
        if (options.mode == Mode::Agent) script << "add_cp \"$CLIENT_JAR\"\n";
        script << "CP=\"${CP#:}\"\n"
               << "if [ ! -f \"$AGENT\" ]; then die \"нет jar агента: $AGENT "
                  "(соберите java/build.sh или запустите wmprofile install)\"; fi\n"
               << "if [ ! -f \"$CLIENT_JAR\" ]; then die \"нет client.jar: $CLIENT_JAR "
                  "(сначала запустите версию из лаунчера, чтобы клиент скачался)\"; fi\n";

        if (options.mode == Mode::Agent) {
            script << "ARGS=(\"-javaagent:$AGENT\" \"-Dwmloader.home=$HERE\""
                      " \"-Dwmloader.mode=agent\" \"-XX:+CreateCoredumpOnCrash\")\n";
        } else {
            script << "ARGS=(\"-Dwmloader.home=$HERE\" \"-Dwmloader.mode=classloader\""
                      " \"-Dwmloader.targetMainClass=" << plan.base.mainClass << "\""
                      " \"-XX:+CreateCoredumpOnCrash\")\n";
        }
        script << "if [ \"$DRY\" -eq 1 ]; then\n"
               << "    echo \"launch: раскладка на месте, classpath собран ("
               << (plan.base.libraries.size()) << " библиотек + client.jar)\"\n"
               << "    echo \"  java ${ARGS[*]} --enable-native-access=ALL-UNNAMED "
                  "-cp <classpath> " << plan.base.mainClass << "\"\n"
               << "    exit 0\n"
               << "fi\n"
               << "exec \"$JAVA\" \"${ARGS[@]}\" --enable-native-access=ALL-UNNAMED"
                  " -cp \"$CP\" " << plan.base.mainClass << " \"$@\"\n";

        result.launchScriptPath = options.outDir + "/launch-" + plan.id + ".sh";
        if (!writeFile(result.launchScriptPath, script.str(), error)) return false;
        std::system(("chmod +x \"" + result.launchScriptPath + "\"").c_str());
        result.written.push_back(result.launchScriptPath);
    }

    if (options.install) {
        if (!dirExists(options.minecraftHome)) {
            error = "для --install нужен существующий каталог: " + options.minecraftHome;
            return false;
        }
        const std::string targetDir = options.minecraftHome + "/versions/" + plan.id;
        mkdirs(targetDir);
        if (!copyFile(result.versionJsonPath, targetDir + "/" + plan.id + ".json", error)) {
            return false;
        }
        result.written.push_back(targetDir + "/" + plan.id + ".json");
        const std::string gameJar = options.minecraftHome + "/wmloader/wmloader.jar";
        if (!copyFile(plan.agentJar, gameJar, error)) return false;
        result.written.push_back(gameJar);
        const std::string installedLibrary =
            options.minecraftHome + "/libraries/" + plan.loaderLibraryPath;
        if (!copyFile(options.loaderJar, installedLibrary, error)) return false;
        result.written.push_back(installedLibrary);
    }

    return true;
}

}  // namespace wmprofile
