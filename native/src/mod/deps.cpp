// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "mod/deps.h"

#include <dlfcn.h>

#include <algorithm>
#include <filesystem>
#include <set>

#include "mod/loader.h"
#include "wmloader/wml_api.h"

namespace fs = std::filesystem;

namespace wml {

namespace {

std::vector<int> splitVersion(const std::string& text) {
    std::vector<int> parts;
    int value = 0;
    bool have = false;
    for (char ch : text) {
        if (ch >= '0' && ch <= '9') {
            value = value * 10 + (ch - '0');
            have = true;
        } else if (ch == '.') {
            parts.push_back(have ? value : 0);
            value = 0;
            have = false;
        }
    }
    parts.push_back(have ? value : 0);
    return parts;
}

std::string trim(const std::string& text) {
    std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

void findMetaAndLibrary(const std::string& dir, DepEntry& entry) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return;
    for (const fs::directory_entry& item : fs::directory_iterator(dir, ec)) {
        if (!item.is_regular_file(ec)) continue;
        const std::string name = item.path().filename().string();
        if (name.size() > 7 && name.compare(name.size() - 7, 7, ".wmMeta") == 0 &&
            entry.metaPath.empty()) {
            entry.metaPath = item.path().string();
        }
        if ((name.size() > 6 && name.compare(name.size() - 6, 6, ".dylib") == 0) ||
            (name.size() > 3 && name.compare(name.size() - 3, 3, ".so") == 0) ||
            (name.size() > 4 && name.compare(name.size() - 4, 4, ".dll") == 0)) {
            if (entry.libraryPath.empty()) entry.libraryPath = item.path().string();
        }
    }
}

bool symbolsMatch(const Meta& dependency, const std::vector<std::string>& used,
                  std::string& reason) {
    if (used.empty()) return true;
    std::size_t checked = 0;
    for (const std::string& line : used) {
        std::size_t space = line.find(' ');
        std::string symbol = space == std::string::npos ? line : line.substr(0, space);
        std::string signature = space == std::string::npos ? std::string() : line.substr(space + 1);
        const MetaFunc* func = dependency.findFunc(symbol);
        if (func == nullptr) {
            reason = "в зависимости нет символа `" + symbol + "`";
            return false;
        }
        if (!signature.empty() && func->signature.rfind(signature, 0) != 0) {
            reason = "подпись `" + symbol + "` расходится: ожидалась " + signature +
                     ", в мете " + func->signature;
            return false;
        }
        ++checked;
    }
    (void)checked;
    return true;
}

bool sameArchitecture(const std::string& target) {
#if defined(__aarch64__) || defined(__arm64__)
    return target.rfind("aarch64", 0) == 0 || target.rfind("arm64", 0) == 0;
#elif defined(__x86_64__)
    return target.rfind("x86_64", 0) == 0 || target.rfind("amd64", 0) == 0;
#else
    return true;
#endif
}

}  // namespace

int compareVersions(const std::string& a, const std::string& b) {
    std::vector<int> left = splitVersion(a);
    std::vector<int> right = splitVersion(b);
    std::size_t count = std::max(left.size(), right.size());
    for (std::size_t i = 0; i < count; ++i) {
        int lhs = i < left.size() ? left[i] : 0;
        int rhs = i < right.size() ? right[i] : 0;
        if (lhs != rhs) return lhs < rhs ? -1 : 1;
    }
    return 0;
}

bool versionSatisfies(const std::string& version, const std::string& range) {
    std::string spec = trim(range);
    if (spec.empty() || spec == "any") return true;
    if (spec.rfind("pinned", 0) == 0) {
        return compareVersions(version, trim(spec.substr(6))) == 0;
    }
    std::size_t dots = spec.find("..");
    if (dots != std::string::npos) {
        std::string low = trim(spec.substr(0, dots));
        std::string high = trim(spec.substr(dots + 2));
        return compareVersions(version, low) >= 0 && compareVersions(version, high) <= 0;
    }
    std::vector<int> requested = splitVersion(spec);
    std::vector<int> actual = splitVersion(version);
    if (actual.empty()) return false;
    if (compareVersions(version, spec) < 0) return false;
    if (requested.empty()) return true;
    return actual[0] == requested[0];
}

int32_t resolveDependencies(const std::vector<std::string>& packagesInSet) {
    Registry& reg = registry();
    reg.deps.clear();
    std::set<std::string> inSet(packagesInSet.begin(), packagesInSet.end());

    // Собираем все заявки: (pkg, range, ожидаемый abi) из resolvedRequires всех модов.
    struct Request {
        std::string package;
        std::string range;
        std::string pinnedVersion;
        Hash32 expected{};
        std::vector<std::string> symbols;
        std::string owner;
    };
    std::vector<Request> requests;
    for (const auto& mod : reg.mods) {
        if (mod->meta.formatVersion == 0) continue;
        for (const MetaResolved& resolved : mod->meta.resolved) {
            Request request;
            request.package = resolved.pkg;
            request.range = resolved.range;
            request.pinnedVersion = resolved.resolvedVersion;
            request.expected = resolved.abiHash;
            request.symbols = resolved.symbols;
            request.owner = mod->id;
            requests.push_back(std::move(request));
        }
    }
    if (requests.empty()) {
        log(LogLevel::Debug, "зависимостей не заявлено");
        return WML_OK;
    }

    // Конфликт версий: один пакет — один ожидаемый abi_hash на весь набор.
    std::map<std::string, std::string> expectedByPackage;
    for (const Request& request : requests) {
        auto found = expectedByPackage.find(request.package);
        std::string hexed = hex(request.expected);
        if (found == expectedByPackage.end()) {
            expectedByPackage[request.package] = hexed;
        } else if (found->second != hexed) {
            log(LogLevel::Error, "конфликт версий `" + request.package + "`: мод " + request.owner +
                                     " собран против abi " + hexed.substr(0, 12) + "…, другой — " +
                                     found->second.substr(0, 12) + "…");
        }
    }

    std::size_t failures = 0;
    std::set<std::string> handled;
    for (const Request& request : requests) {
        std::string key = request.package + "@" + hex(request.expected);
        if (!handled.insert(key).second) continue;

        DepEntry entry;
        entry.package = request.package;
        entry.range = request.range;
        entry.expectedAbi = request.expected;

        // 1. Точная версия из resolvedRequires, если она есть в store.
        std::string versionDir;
        if (!request.pinnedVersion.empty()) {
            std::string candidate = pathJoin(pathJoin(reg.storeRoot, request.package),
                                             request.pinnedVersion);
            if (isDirectory(candidate)) {
                versionDir = candidate;
                entry.pinned = true;
            }
        }
        // 2. Иначе — максимальная версия, удовлетворяющая диапазону.
        if (versionDir.empty()) {
            std::string packageRoot = pathJoin(reg.storeRoot, request.package);
            std::error_code ec;
            std::vector<std::string> versions;
            if (fs::is_directory(packageRoot, ec)) {
                for (const fs::directory_entry& item : fs::directory_iterator(packageRoot, ec)) {
                    if (item.is_directory(ec)) versions.push_back(item.path().filename().string());
                }
            }
            std::sort(versions.begin(), versions.end(),
                      [](const std::string& a, const std::string& b) {
                          return compareVersions(a, b) > 0;
                      });
            for (const std::string& version : versions) {
                if (!versionSatisfies(version, request.range)) continue;
                versionDir = pathJoin(packageRoot, version);
                break;
            }
        }
        if (versionDir.empty()) {
            entry.reason = "пакет `" + request.package + "` " + request.range +
                           " не найден в store " + reg.storeRoot;
            entry.ok = false;
            ++failures;
            log(LogLevel::Error, "зависимость мода " + request.owner + ": " + entry.reason);
            reg.deps.push_back(std::move(entry));
            continue;
        }
        entry.dir = versionDir;
        findMetaAndLibrary(versionDir, entry);
        if (entry.metaPath.empty() || entry.libraryPath.empty()) {
            entry.reason = "в `" + versionDir + "` нет .wmMeta или библиотеки";
            ++failures;
            reg.deps.push_back(std::move(entry));
            continue;
        }
        std::string error;
        if (!readMeta(entry.metaPath, entry.meta, error)) {
            entry.reason = "метаданные зависимости: " + error;
            ++failures;
            reg.deps.push_back(std::move(entry));
            continue;
        }
        {
            std::size_t nativeFuncs = 0;
            for (const MetaFunc& func : entry.meta.funcs) {
                if (func.isNative()) ++nativeFuncs;
            }
            if (nativeFuncs != 0) {
                log(LogLevel::Debug, "зависимость " + entry.package + ": native-записей " +
                                         std::to_string(nativeFuncs) + " (маркер flags бит 1)");
            }
        }
        entry.resolvedVersion = entry.meta.packageVersion;
        entry.actualAbi = entry.meta.abiHash;

        if (entry.actualAbi != entry.expectedAbi) {
            entry.reason = "abi_hash расходится: мод собран против " +
                           hex(entry.expectedAbi).substr(0, 16) + "…, в store " +
                           hex(entry.actualAbi).substr(0, 16) + "… (WM4001)";
            ++failures;
            reg.deps.push_back(std::move(entry));
            continue;
        }
        if (!entry.meta.trailerMatchesAbi()) {
            entry.reason = "trailer .wmMeta зависимости не совпадает с abi_hash";
            ++failures;
            reg.deps.push_back(std::move(entry));
            continue;
        }
        if (!sameArchitecture(entry.meta.target)) {
            entry.reason = "зависимость собрана под другую платформу: " + entry.meta.target;
            ++failures;
            reg.deps.push_back(std::move(entry));
            continue;
        }
        std::vector<std::uint8_t> bytes;
        if (!readFileBytes(entry.libraryPath, bytes, error)) {
            entry.reason = error;
            ++failures;
            reg.deps.push_back(std::move(entry));
            continue;
        }
        Hash32 standard = blake3(bytes.data(), bytes.size());
        if (standard != entry.meta.binaryHash) {
            entry.reason = "binary_hash зависимости не сходится: в мете " +
                           hex(entry.meta.binaryHash).substr(0, 16) + "…, файл даёт " +
                           hex(standard).substr(0, 16) + "…";
            ++failures;
            reg.deps.push_back(std::move(entry));
            continue;
        }
        if (!symbolsMatch(entry.meta, request.symbols, entry.reason)) {
            ++failures;
            reg.deps.push_back(std::move(entry));
            continue;
        }

        // Загрузка библиотеки: потребитель должен видеть её символы до своего wm_init.
        void* handle = dlopen(entry.libraryPath.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (handle == nullptr) {
            const char* reason = dlerror();
            entry.reason = std::string("dlopen зависимости: ") +
                           (reason != nullptr ? reason : "неизвестно");
            ++failures;
            reg.deps.push_back(std::move(entry));
            continue;
        }
        entry.libraryLoaded = true;
        // wm_init зависимости вызываем только если она не мод из набора.
        if (inSet.count(entry.package) == 0 && entry.meta.hasModName()) {
            std::string initSymbol = "wm$" + entry.package + "$" + entry.meta.modName + "$wm_init";
            if (void* init = dlsym(handle, initSymbol.c_str())) {
                reinterpret_cast<void (*)()>(init)();
                log(LogLevel::Info, "зависимость " + entry.package + " " +
                                        entry.resolvedVersion + ": wm_init вызван");
            }
        }
        entry.ok = true;
        log(LogLevel::Info, "зависимость " + entry.package + " " + entry.resolvedVersion +
                                (entry.pinned ? " (pinned)" : "") + ": abi и binary_hash сошлись");
        reg.deps.push_back(std::move(entry));
    }

    if (failures != 0) {
        return fail(WML_ERR_DEPENDENCY,
                    "не разрешены зависимости: " + std::to_string(failures) + " (см. wml_dep_get)");
    }
    return WML_OK;
}

}  // namespace wml
