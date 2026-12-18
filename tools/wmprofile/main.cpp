// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// wmprofile — генератор и офлайн-проверка профиля запуска WmLoader.
//
//   wmprofile versions  — что установлено в <minecraft-home>/versions и чего не хватает
//   wmprofile generate  — профиль для стандартного лаунчера и/или Prism
//   wmprofile check     — P1…P11 без запуска игры (отчёт WMLO-5 §3.5)

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "check.h"
#include "json.h"
#include "minecraft.h"
#include "profile.h"

namespace {

using wmprofile::Json;
using wmprofile::Minecraft;
using wmprofile::VersionInfo;

void usage() {
    std::printf(
        "wmprofile — профиль запуска WmLoader\n"
        "\n"
        "  wmprofile versions [--minecraft-home <dir>] [--json]\n"
        "      установленные версии: id, Java, полнота библиотек\n"
        "\n"
        "  wmprofile generate [--version <id>] [--out <dir>] [--target standard|prism|both]\n"
        "                     [--minecraft-home <dir>] [--prism-home <dir>] [--instance <name>]\n"
        "                     [--loader-jar <path>] [--agent-jar <path>] [--loader-version <v>]\n"
        "                     [--mode agent|classloader]\n"
        "                     [--install] [--allow-missing] [--local-hint] [--json]\n"
        "      собрать профиль; без --install пишет только в --out\n"
        "\n"
        "  wmprofile check <profile.json> [--minecraft-home <dir>] [--java <path>]\n"
        "                  [--prism-instance <dir>] [--strict] [--jvm-check] [--json]\n"
        "                  [--report <path>]\n"
        "      P1…P11: структура, база, mainClass, jar, библиотеки, classpath, Java,\n"
        "      аргументы, asset index, Prism, пробный запуск JVM без игры\n");
}

std::string argumentValue(int argc, char** argv, int& index, const char* name, bool& ok) {
    if (index + 1 >= argc) {
        std::printf("wmprofile: у %s нет значения\n", name);
        ok = false;
        return std::string();
    }
    ++index;
    return argv[index];
}

int cmdVersions(int argc, char** argv, int start) {
    std::string home = wmprofile::defaultMinecraftHome();
    bool asJson = false;
    for (int i = start; i < argc; ++i) {
        const std::string arg = argv[i];
        bool ok = true;
        if (arg == "--minecraft-home") home = argumentValue(argc, argv, i, "--minecraft-home", ok);
        else if (arg == "--json") asJson = true;
        else {
            std::printf("wmprofile: неизвестный аргумент %s\n", arg.c_str());
            return 2;
        }
        if (!ok) return 2;
    }
    Minecraft minecraft(home);
    if (!minecraft.exists()) {
        std::printf("wmprofile: каталог Minecraft не найден: %s\n", home.c_str());
        return 2;
    }
    Json list = Json::array();
    std::printf("minecraft-home: %s\n", home.c_str());
    std::printf("%-20s %-8s %-10s %s\n", "версия", "Java", "библиотек", "состояние");
    for (const std::string& id : minecraft.versionIds()) {
        VersionInfo info;
        std::string error;
        const bool loaded = minecraft.load(id, info, error);
        if (!loaded) {
            std::printf("%-20s %-8s %-10s %s\n", id.c_str(), "?", "?", error.c_str());
            Json entry = Json::object();
            entry.set("id", Json::string(id));
            entry.set("error", Json::string(error));
            list.push(entry);
            continue;
        }
        const char* state = info.missingLibraries == 0 ? "полная" : "не хватает библиотек";
        std::printf("%-20s %-8d %-10d %s (%d нет)\n", id.c_str(), info.javaMajor,
                    info.classpathEntries, state, info.missingLibraries);
        Json entry = Json::object();
        entry.set("id", Json::string(id));
        entry.set("release_time", Json::string(info.releaseTime));
        entry.set("java_major", Json::number(info.javaMajor));
        entry.set("libraries", Json::number(info.classpathEntries));
        entry.set("missing_libraries", Json::number(info.missingLibraries));
        entry.set("jar_present", Json::boolean(info.jarPresent));
        list.push(entry);
    }
    if (asJson) {
        Json root = Json::object();
        root.set("minecraft_home", Json::string(home));
        root.set("versions", list);
        std::printf("%s", root.dump(2).c_str());
    }
    return 0;
}

int cmdGenerate(int argc, char** argv, int start) {
    wmprofile::GenerateOptions options;
    options.minecraftHome = wmprofile::defaultMinecraftHome();
    options.targetStandard = true;
    options.targetPrism = false;
    options.prismHome =
        wmprofile::homeOfUser() + "/Library/Application Support/PrismLauncher";
    bool asJson = false;
    std::string target = "standard";

    for (int i = start; i < argc; ++i) {
        const std::string arg = argv[i];
        bool ok = true;
        if (arg == "--minecraft-home") options.minecraftHome = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--version") options.baseVersion = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--out") options.outDir = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--prism-home") options.prismHome = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--instance") options.instanceName = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--loader-jar") options.loaderJar = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--agent-jar") options.agentJar = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--loader-version") options.loaderVersion = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--java") options.javaPath = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--target") target = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--mode") {
            const std::string mode = argumentValue(argc, argv, i, arg.c_str(), ok);
            if (ok && !wmprofile::parseMode(mode, options.mode)) {
                std::printf("wmprofile: неизвестный режим %s (agent|classloader)\n", mode.c_str());
                return 2;
            }
        } else if (arg == "--install") options.install = true;
        else if (arg == "--allow-missing") options.allowMissing = true;
        else if (arg == "--local-hint") options.localHint = true;
        else if (arg == "--json") asJson = true;
        else {
            std::printf("wmprofile: неизвестный аргумент %s\n", arg.c_str());
            return 2;
        }
        if (!ok) return 2;
    }

    if (target == "standard") {
        options.targetStandard = true;
        options.targetPrism = false;
    } else if (target == "prism") {
        options.targetStandard = false;
        options.targetPrism = true;
    } else if (target == "both") {
        options.targetStandard = true;
        options.targetPrism = true;
    } else {
        std::printf("wmprofile: --target должен быть standard|prism|both\n");
        return 2;
    }
    if (options.outDir.empty()) {
        options.outDir = options.minecraftHome + "/wmloader-profiles";
    }
    if (options.loaderJar.empty()) {
        std::printf("wmprofile: нужен --loader-jar <wmloader.jar>\n");
        return 2;
    }

    wmprofile::ProfilePlan plan;
    std::string error;
    if (!wmprofile::planProfile(options, plan, error)) {
        std::printf("wmprofile: %s\n", error.c_str());
        return 2;
    }
    wmprofile::GenerateResult result;
    if (!wmprofile::writeProfile(plan, options, result, error)) {
        std::printf("wmprofile: %s\n", error.c_str());
        return 2;
    }

    Json root = Json::object();
    root.set("id", Json::string(plan.id));
    root.set("base", Json::string(plan.baseId));
    root.set("mode", Json::string(wmprofile::modeName(options.mode)));
    root.set("java", Json::string(plan.javaPath));
    Json written = Json::array();
    for (const std::string& path : result.written) written.push(Json::string(path));
    root.set("written", written);
    Json notes = Json::array();
    for (const std::string& note : plan.notes) notes.push(Json::string(note));
    root.set("notes", notes);

    if (asJson) {
        std::printf("%s", root.dump(2).c_str());
        return 0;
    }
    std::printf("wmprofile: профиль %s (режим %s)\n", plan.id.c_str(),
                wmprofile::modeName(options.mode).c_str());
    for (const std::string& note : plan.notes) std::printf("  · %s\n", note.c_str());
    for (const std::string& path : result.written) std::printf("  + %s\n", path.c_str());
    std::printf("дальше:\n  wmprofile check %s --strict --jvm-check\n",
                result.versionJsonPath.c_str());
    return 0;
}

int cmdCheck(int argc, char** argv, int start) {
    if (start >= argc) {
        std::printf("wmprofile: нужен путь к профилю\n");
        return 2;
    }
    wmprofile::CheckOptions options;
    options.profileJson = argv[start];
    options.minecraftHome = wmprofile::defaultMinecraftHome();
    bool asJson = false;
    std::string reportPath;

    for (int i = start + 1; i < argc; ++i) {
        const std::string arg = argv[i];
        bool ok = true;
        if (arg == "--minecraft-home") options.minecraftHome = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--java") options.javaPath = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--prism-instance") options.prismInstance = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--report") reportPath = argumentValue(argc, argv, i, arg.c_str(), ok);
        else if (arg == "--strict") options.strict = true;
        else if (arg == "--jvm-check") options.jvmCheck = true;
        else if (arg == "--json") asJson = true;
        else {
            std::printf("wmprofile: неизвестный аргумент %s\n", arg.c_str());
            return 2;
        }
        if (!ok) return 2;
    }

    wmprofile::CheckReport report;
    std::string error;
    if (!wmprofile::runChecks(options, report, error)) {
        std::printf("wmprofile: %s\n", error.c_str());
        return 2;
    }

    if (!reportPath.empty()) {
        FILE* file = std::fopen(reportPath.c_str(), "w");
        if (file != nullptr) {
            const std::string text = report.json.dump(2);
            std::fwrite(text.data(), 1, text.size(), file);
            std::fclose(file);
        }
    }
    if (asJson) {
        std::printf("%s", report.json.dump(2).c_str());
    } else {
        std::printf("профиль: %s\n", options.profileJson.c_str());
        std::printf("версия:  %s (база %s), режим %s\n", report.versionId.c_str(),
                    report.baseId.c_str(), report.mode.c_str());
        if (!report.javaLine.empty()) std::printf("java:    %s\n", report.javaLine.c_str());
        std::printf("\n");
        for (const wmprofile::CheckItem& check : report.items) {
            const char* mark = check.skipped ? "SKIP" : (check.ok ? "ok  " : (check.fatal ? "FAIL" : "warn"));
            std::printf("%-5s %s %s\n", mark, check.code.c_str(), check.title.c_str());
            if (!check.detail.empty()) std::printf("      %s\n", check.detail.c_str());
        }
        std::printf("\ncheck: %d провал(ов), %d предупреждени(й)\n", report.failures,
                    report.warnings);
    }
    return report.ok() ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        usage();
        return 2;
    }
    const std::string command = argv[1];
    if (command == "versions") return cmdVersions(argc, argv, 2);
    if (command == "generate") return cmdGenerate(argc, argv, 2);
    if (command == "check") return cmdCheck(argc, argv, 2);
    if (command == "-h" || command == "--help" || command == "help") {
        usage();
        return 0;
    }
    std::printf("wmprofile: неизвестная команда %s\n\n", command.c_str());
    usage();
    return 2;
}
