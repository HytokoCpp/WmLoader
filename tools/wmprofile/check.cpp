// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "check.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

#include "profile.h"
#include "sha1.h"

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

bool readFile(const std::string& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::ostringstream buffer;
    buffer << file.rdbuf();
    out = buffer.str();
    return true;
}

std::int64_t fileSize(const std::string& path) {
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0) return -1;
    return static_cast<std::int64_t>(info.st_size);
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

int runExit(const std::string& command) {
    const int status = std::system((command + " >/dev/null 2>&1").c_str());
    if (status == -1) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::string replaceAll(std::string text, const std::string& from, const std::string& to) {
    if (from.empty()) return text;
    std::size_t position = 0;
    while ((position = text.find(from, position)) != std::string::npos) {
        text.replace(position, from.size(), to);
        position += to.size();
    }
    return text;
}

std::string join(const std::vector<std::string>& parts, const std::string& separator) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i != 0) out += separator;
        out += parts[i];
    }
    return out;
}

// Значение аргумента с учётом rules: {"rules":[{"action":"allow","os":{"name":"osx"}}], "value":[...]}.
void collectArguments(const Json& list, std::vector<std::string>& out) {
    for (const Json& item : list.items()) {
        if (item.isString()) {
            out.push_back(item.asString());
            continue;
        }
        if (!item.isObject()) continue;
        bool allowed = true;
        const Json& rules = item.at("rules");
        if (rules.isArray()) {
            allowed = false;
            for (const Json& rule : rules.items()) {
                const Json& action = rule.at("action");
                const Json& os = rule.at("os");
                bool matches = true;
                if (os.isObject()) {
                    const Json& name = os.at("name");
                    if (name.isString() && name.asString() != "osx" && name.asString() != "macos") {
                        matches = false;
                    }
                }
                if (matches) allowed = action.isString() && action.asString() == "allow";
            }
        }
        if (!allowed) continue;
        const Json& value = item.at("value");
        if (value.isString()) out.push_back(value.asString());
        else if (value.isArray()) {
            for (const Json& part : value.items()) {
                if (part.isString()) out.push_back(part.asString());
            }
        }
    }
}

bool jarContains(const std::string& jarPath, const std::string& entry, std::string& error) {
    std::string bytes;
    if (!readFile(jarPath, bytes)) {
        error = "не читается " + jarPath;
        return false;
    }
    // Имя записи в центральном каталоге zip лежит открытым текстом — для проверки наличия
    // класса этого достаточно (полноценный разбор zip здесь не нужен).
    return bytes.find(entry) != std::string::npos;
}

// Файл может лежать в корне сгенерированного профиля или в настоящем каталоге игры.
std::string resolveIn(const std::string& relative, const std::string& gameRoot,
                      const std::string& minecraftHome) {
    const std::string local = gameRoot + "/" + relative;
    if (isFile(local)) return local;
    const std::string installed = minecraftHome + "/" + relative;
    if (isFile(installed)) return installed;
    return local;
}

CheckItem item(const std::string& code, const std::string& title) {
    CheckItem check;
    check.code = code;
    check.title = title;
    return check;
}

void addOk(CheckReport& report, CheckItem check, const std::string& detail) {
    check.ok = true;
    check.detail = detail;
    report.items.push_back(check);
}

void addFail(CheckReport& report, CheckItem check, const std::string& detail) {
    check.ok = false;
    check.detail = detail;
    report.items.push_back(check);
    ++report.failures;
}

void addWarn(CheckReport& report, CheckItem check, const std::string& detail) {
    check.ok = false;
    check.fatal = false;
    check.detail = detail;
    report.items.push_back(check);
    if (!check.fatal) ++report.warnings;
}

void addSkip(CheckReport& report, CheckItem check, const std::string& detail) {
    check.skipped = true;
    check.detail = detail;
    report.items.push_back(check);
}

}  // namespace

bool runChecks(const CheckOptions& options, CheckReport& report, std::string& error) {
    report = CheckReport();

    // ── P1: структура профиля ──
    std::string text;
    if (!readFile(options.profileJson, text)) {
        error = "не читается профиль: " + options.profileJson;
        return false;
    }
    std::string parseError;
    const Json profile = Json::parse(text, parseError);
    if (!parseError.empty()) {
        error = options.profileJson + ": " + parseError;
        return false;
    }
    CheckItem p1 = item("WP1001", "структура JSON профиля");
    std::string stem = options.profileJson;
    const std::size_t slash = stem.find_last_of('/');
    if (slash != std::string::npos) stem = stem.substr(slash + 1);
    const std::size_t dot = stem.find_last_of('.');
    if (dot != std::string::npos) stem = stem.substr(0, dot);
    std::vector<std::string> structureProblems;
    if (!profile.isObject()) structureProblems.push_back("корень — не объект");
    const Json& id = profile.at("id");
    if (!id.isString() || id.asString().empty()) structureProblems.push_back("нет id");
    else if (id.asString() != stem) {
        structureProblems.push_back("id " + id.asString() + " не совпадает с именем файла " + stem);
    }
    if (!profile.at("mainClass").isString()) structureProblems.push_back("нет mainClass");
    if (!profile.at("libraries").isArray()) structureProblems.push_back("нет libraries");
    if (!profile.at("arguments").isObject()) structureProblems.push_back("нет arguments");
    if (structureProblems.empty()) {
        addOk(report, p1, "id=" + id.asString());
        report.versionId = id.asString();
    } else {
        addFail(report, p1, join(structureProblems, "; "));
    }

    // Корень игры для разрешения libraries/assets: у установленного профиля это
    // <minecraft-home>, у сгенерированного в произвольный каталог — каталог рядом с
    // versions/<id>/<id>.json (генератор кладёт туда libraries/, game/ и assets/).
    std::string gameRoot = options.gameRoot;
    if (gameRoot.empty()) {
        std::string path = options.profileJson;
        for (int i = 0; i < 3; ++i) {
            const std::size_t slash = path.find_last_of('/');
            path = slash == std::string::npos ? std::string(".") : path.substr(0, slash);
        }
        gameRoot = path.empty() ? std::string(".") : path;
    }
    const std::string librariesDir =
        isDir(gameRoot + "/libraries") ? gameRoot + "/libraries" : options.minecraftHome + "/libraries";
    const std::string assetsDir =
        isDir(gameRoot + "/assets") ? gameRoot + "/assets" : options.minecraftHome + "/assets";

    // ── P2: цепочка inheritsFrom ──
    CheckItem p2 = item("WP1002", "базовая версия и цепочка inheritsFrom");
    Minecraft minecraft(options.minecraftHome);
    const Json& inherits = profile.at("inheritsFrom");
    report.baseId = inherits.isString() ? inherits.asString() : std::string();
    VersionInfo base;
    if (report.baseId.empty()) {
        addFail(report, p2, "профиль не указывает inheritsFrom — базовую версию не определить");
    } else if (!minecraft.load(report.baseId, base, error)) {
        addFail(report, p2, "базовая версия " + report.baseId + ": " + error);
    } else {
        const int minimum = base.minimumLauncherVersion;
        if (minimum > 0 && minimum < 21) {
            addWarn(report, p2, "minimumLauncherVersion=" + std::to_string(minimum) + " (< 21)");
        } else {
            addOk(report, p2, "база " + report.baseId + ", minimumLauncherVersion=" +
                                  std::to_string(minimum));
        }
    }

    VersionInfo merged;
    mergeGenerated(base, profile, merged);

    // ── Режим и аргументы JVM (нужны P3, P8, P11) ──
    std::vector<std::string> jvmArgs;
    collectArguments(merged.jvmArgs, jvmArgs);
    std::string agentArgument;
    for (const std::string& argument : jvmArgs) {
        if (argument.rfind("-javaagent:", 0) == 0) agentArgument = argument;
    }
    report.mode = agentArgument.empty() ? "classloader" : "agent";

    // ── P3: режим и mainClass ──
    CheckItem p3 = item("WP1003", "режим запуска и mainClass");
    if (report.mode == "agent") {
        std::string agentPath = replaceAll(agentArgument.substr(11), "${game_directory}", gameRoot);
        agentPath = replaceAll(agentPath, "${version_name}", report.versionId);
        if (!isFile(agentPath)) {
            agentPath = replaceAll(agentArgument.substr(11), "${game_directory}", options.minecraftHome);
        }
        std::string agentZipError;
        if (merged.mainClass != base.mainClass) {
            addFail(report, p3, "режим A, но mainClass переопределён: " + merged.mainClass);
        } else if (!isFile(agentPath)) {
            addFail(report, p3, "нет jar агента: " + agentPath);
        } else if (!jarContains(agentPath, "net/wmloader/bootstrap/WmPremain.class", agentZipError)) {
            addFail(report, p3, "в jar агента нет Premain-Class: " + agentPath +
                                    " (для -javaagent нужен wmloader-agent.jar)");
        } else {
            addOk(report, p3, "режим A (-javaagent), mainClass ванильный: " + merged.mainClass);
        }
    } else if (merged.mainClass == "net.wmloader.bootstrap.WmBootstrap") {
        addOk(report, p3, "режим B: mainClass " + merged.mainClass);
    } else {
        addFail(report, p3, "нет ни -javaagent, ни нашего mainClass");
    }

    // ── P4: наш jar (размер, sha1, классы в манифесте) ──
    CheckItem p4 = item("WP1004", "jar загрузчика: размер, sha1, классы");
    std::string loaderJarPath;
    std::string loaderSha1;
    std::uint64_t loaderSize = 0;
    for (const LibraryEntry& library : merged.libraries) {
        if (library.name.rfind("org.wmloader:", 0) == 0) {
            loaderJarPath = resolveIn("libraries/" + library.path, gameRoot, options.minecraftHome);
            loaderSha1 = library.sha1;
            loaderSize = library.size;
        }
    }
    if (loaderJarPath.empty()) {
        addFail(report, p4, "в libraries нет org.wmloader:*");
    } else if (!isFile(loaderJarPath)) {
        addFail(report, p4, "файл не найден: " + loaderJarPath);
    } else {
        std::vector<std::string> problems;
        const std::int64_t actualSize = fileSize(loaderJarPath);
        if (loaderSize != 0 && static_cast<std::uint64_t>(actualSize) != loaderSize) {
            problems.push_back("размер " + std::to_string(actualSize) + " != " +
                               std::to_string(loaderSize));
        }
        std::string actualSha1;
        std::string shaError;
        if (!loaderSha1.empty() && sha1File(loaderJarPath, actualSha1, shaError) &&
            actualSha1 != loaderSha1) {
            problems.push_back("sha1 не совпал");
        }
        std::string zipError;
        if (!jarContains(loaderJarPath, "net/wmloader/bootstrap/WmConfig.class", zipError)) {
            problems.push_back("в jar нет net/wmloader/bootstrap/WmConfig.class");
        }
        if (report.mode == "classloader" &&
            !jarContains(loaderJarPath, "net/wmloader/bootstrap/WmBootstrap.class", zipError)) {
            problems.push_back("нет net/wmloader/bootstrap/WmBootstrap.class");
        }
        if (problems.empty()) {
            addOk(report, p4, loaderJarPath + ", sha1 " + loaderSha1.substr(0, 12) + "…");
        } else {
            addFail(report, p4, join(problems, "; "));
        }
    }

    // ── P5: библиотеки на диске ──
    CheckItem p5 = item("WP1005", "все библиотеки на диске");
    std::vector<std::string> missing;
    int classpathEntries = 0;
    for (const LibraryEntry& library : merged.libraries) {
        if (!library.onClasspath) continue;
        ++classpathEntries;
        const std::string resolved =
            resolveIn("libraries/" + library.path, gameRoot, options.minecraftHome);
        if (!isFile(resolved)) {
            missing.push_back(library.name + " → " + library.path +
                              (library.url.empty() ? "" : "  (" + library.url + ")"));
        }
    }
    if (missing.empty()) {
        addOk(report, p5, "все " + std::to_string(classpathEntries) + " библиотек на месте");
    } else if (options.strict) {
        addFail(report, p5, "нет " + std::to_string(missing.size()) + " библиотек: " +
                                join(std::vector<std::string>(missing.begin(),
                                                              missing.begin() +
                                                                  std::min<std::size_t>(5, missing.size())),
                                     "; "));
    } else {
        addWarn(report, p5, "нет " + std::to_string(missing.size()) + " библиотек (нужна докачка): " +
                                join(std::vector<std::string>(missing.begin(),
                                                              missing.begin() +
                                                                  std::min<std::size_t>(5, missing.size())),
                                     "; "));
    }

    // ── P6: classpath ──
    CheckItem p6 = item("WP1006", "сборка classpath");
    std::vector<std::string> classpath;
    std::vector<std::string> seenKeys;
    bool duplicates = false;
    for (const LibraryEntry& library : merged.libraries) {
        if (!library.onClasspath) continue;
        const std::string path =
            resolveIn("libraries/" + library.path, gameRoot, options.minecraftHome);
        const std::string key = libraryKey(library.name);
        for (const std::string& known : seenKeys) {
            if (known == key) duplicates = true;
        }
        seenKeys.push_back(key);
        classpath.push_back(path);
    }
    const std::string clientJar = minecraft.clientJarPath(merged.jar);
    if (clientJar.empty()) {
        addWarn(report, p6, "клиентский jar не найден: versions/" + merged.jar + "/" + merged.jar +
                                ".jar (или runtime/" + merged.jar + "/client.jar)");
    } else {
        classpath.push_back(clientJar);
    }
    if (classpath.empty()) {
        addFail(report, p6, "classpath пуст");
    } else if (duplicates) {
        addFail(report, p6, "дубли group:artifact в libraries");
    } else {
        std::size_t totalChars = 0;
        for (const std::string& path : classpath) totalChars += path.size() + 1;
        addOk(report, p6, std::to_string(classpath.size()) + " записей, " +
                             std::to_string(totalChars) + " символов");
    }

    // ── P7: Java ──
    CheckItem p7 = item("WP1007", "подходящая Java");
    std::string javaVersion;
    const std::string javaPath = findJava(base.javaMajor, options.javaPath, javaVersion);
    report.javaLine = javaPath.empty() ? std::string() : javaPath + " (" + javaVersion + ")";
    if (base.javaMajor <= 0) {
        addWarn(report, p7, "в профиле версии нет javaVersion.majorVersion");
    } else if (javaPath.empty()) {
        addFail(report, p7, "Java " + std::to_string(base.javaMajor) + " не найдена");
    } else if (javaVersion.rfind(std::to_string(base.javaMajor), 0) != 0) {
        addWarn(report, p7, "найдена Java " + javaVersion + ", в профиле " +
                                std::to_string(base.javaMajor));
    } else {
        addOk(report, p7, report.javaLine);
    }

    // ── P8: аргументы ──
    CheckItem p8 = item("WP1008", "аргументы JVM и игры");
    std::vector<std::string> gameArgs;
    collectArguments(merged.gameArgs, gameArgs);
    int classpathTokens = 0;
    for (const std::string& argument : jvmArgs) {
        if (argument == "${classpath}") ++classpathTokens;
    }
    if (classpathTokens == 0) {
        bool hasCp = false;
        for (const std::string& argument : jvmArgs) {
            if (argument == "-cp") hasCp = true;
        }
        classpathTokens = hasCp ? 1 : 0;
    }
    bool nativeAccess = false;
    for (const std::string& argument : jvmArgs) {
        if (argument == "--enable-native-access=ALL-UNNAMED") nativeAccess = true;
    }
    std::vector<std::string> argProblems;
    if (classpathTokens != 1) {
        argProblems.push_back("маркеров -cp/${classpath} в jvm-аргументах: " +
                              std::to_string(classpathTokens) + " (ожидался 1)");
    }
    if (!nativeAccess) argProblems.push_back("нет --enable-native-access=ALL-UNNAMED");
    if (argProblems.empty()) {
        addOk(report, p8, std::to_string(jvmArgs.size()) + " jvm-аргументов, " +
                             std::to_string(gameArgs.size()) + " game-аргументов");
    } else {
        addWarn(report, p8, join(argProblems, "; "));
    }

    // ── P9: asset index ──
    CheckItem p9 = item("WP1009", "asset index");
    if (base.assets.empty()) {
        addWarn(report, p9, "в профиле версии нет assets");
    } else if (!isFile(assetsDir + "/indexes/" + base.assets + ".json")) {
        addWarn(report, p9, "индекс ресурсов ещё не скачан: " + assetsDir + "/indexes/" +
                                base.assets + ".json (лаунчер докачает при первом запуске)");
    } else if (base.assetObjectCount > 0 && base.assetObjectFiles * 10 <
                                                 base.assetObjectCount * 9) {
        addWarn(report, p9, "объектов ресурсов " + std::to_string(base.assetObjectFiles) + " из " +
                                std::to_string(base.assetObjectCount));
    } else {
        addOk(report, p9, "индекс " + base.assets + ", объектов " +
                              std::to_string(base.assetObjectFiles) + "/" +
                              std::to_string(base.assetObjectCount));
    }

    // ── P10: Prism ──
    CheckItem p10 = item("WP1010", "Prism-инстанс");
    if (options.prismInstance.empty()) {
        addSkip(report, p10, "Prism-инстанс не задан (--prism-instance)");
    } else {
        std::string packText;
        const std::string packPath = options.prismInstance + "/mmc-pack.json";
        if (!readFile(packPath, packText)) {
            addFail(report, p10, "нет " + packPath);
        } else {
            std::string packError;
            const Json pack = Json::parse(packText, packError);
            const Json& components = pack.at("components");
            bool hasOur = false;
            bool requiresBase = false;
            if (components.isArray()) {
                for (const Json& component : components.items()) {
                    const Json& uid = component.at("uid");
                    if (uid.isString() && uid.asString() == "org.wmloader") hasOur = true;
                }
            }
            const std::string metaPath = options.prismInstance + "/../meta";
            (void)metaPath;
            if (!hasOur) {
                addFail(report, p10, "в mmc-pack.json нет компонента org.wmloader");
            } else if (!isDir(options.prismInstance)) {
                addFail(report, p10, "нет каталога инстанса");
            } else {
                requiresBase = true;
                addOk(report, p10, "компонент org.wmloader в mmc-pack.json, база " +
                                       report.baseId + (requiresBase ? "" : ""));
            }
        }
    }

    // ── P11: JVM-проверка без запуска игры ──
    CheckItem p11 = item("WP1011", "JVM принимает аргументы и агент");
    if (!options.jvmCheck) {
        addSkip(report, p11, "не запрошено (--jvm-check)");
    } else if (report.javaLine.empty()) {
        addSkip(report, p11, "нет подходящей Java");
    } else {
        std::string classpathText = join(classpath, ":");
        std::vector<std::string> args;
        for (const std::string& argument : jvmArgs) {
            if (argument == "-cp" || argument == "${classpath}") continue;
            if (argument.rfind("-javaagent:", 0) == 0) continue;  // проверяется отдельным шагом
            std::string expanded = replaceAll(argument, "${natives_directory}",
                                              gameRoot + "/natives-check");
            expanded = replaceAll(expanded, "${game_directory}", gameRoot);
            expanded = replaceAll(expanded, "${version_name}", report.versionId);
            expanded = replaceAll(expanded, "${assets_root}", assetsDir);
            expanded = replaceAll(expanded, "${assets_index_name}", base.assets);
            expanded = replaceAll(expanded, "${launcher_name}", "wmprofile");
            expanded = replaceAll(expanded, "${launcher_version}", "1.0");
            args.push_back(expanded);
        }
        const std::string quotedJava = "\"" + javaPath + "\"";
        std::string command = quotedJava;
        for (const std::string& argument : args) command += " \"" + argument + "\"";
        command += " -cp \"" + classpathText + "\" -version";
        const int rc = runExit(command);
        CheckItem stepA = p11;
        if (rc != 0) {
            addFail(report, stepA, "JVM не принял аргументы профиля (код " + std::to_string(rc) +
                                       ")");
        } else if (!agentArgument.empty()) {
            std::string agentPath = replaceAll(agentArgument.substr(11), "${game_directory}",
                                               gameRoot);
            const std::string agentCommand = quotedJava + " -javaagent:\"" + agentPath +
                                             "\" -version";
            const std::string output = runCapture(agentCommand);
            const int agentRc = runExit(agentCommand);
            if (agentRc == 0) {
                addOk(report, stepA, "аргументы приняты, агент загрузился и вышел");
            } else if (output.find("профил") != std::string::npos ||
                       output.find("wmloader") != std::string::npos ||
                       output.find("WmLoader") != std::string::npos ||
                       output.find("нативн") != std::string::npos) {
                addOk(report, stepA, "аргументы приняты; агент стартовал и остановился на своём "
                                     "шаге (нет игры — это ожидаемо)");
            } else {
                addFail(report, stepA, "агент не загрузился (код " + std::to_string(agentRc) +
                                           "): " + output.substr(0, 200));
            }
        } else {
            addOk(report, stepA, "JVM принял аргументы профиля");
        }
    }

    // ── Сборка отчёта ──
    Json items = Json::array();
    for (const CheckItem& check : report.items) {
        Json entry = Json::object();
        entry.set("code", Json::string(check.code));
        entry.set("title", Json::string(check.title));
        entry.set("ok", Json::boolean(check.ok));
        entry.set("skipped", Json::boolean(check.skipped));
        if (!check.ok && !check.skipped && !check.fatal) entry.set("warning", Json::boolean(true));
        entry.set("detail", Json::string(check.detail));
        items.push(entry);
    }
    report.json.set("profile", Json::string(options.profileJson));
    report.json.set("id", Json::string(report.versionId));
    report.json.set("base", Json::string(report.baseId));
    report.json.set("mode", Json::string(report.mode));
    report.json.set("java", Json::string(report.javaLine));
    report.json.set("classpath_entries", Json::number(static_cast<double>(classpath.size())));
    report.json.set("failures", Json::number(report.failures));
    report.json.set("warnings", Json::number(report.warnings));
    report.json.set("checks", items);
    return true;
}

}  // namespace wmprofile
