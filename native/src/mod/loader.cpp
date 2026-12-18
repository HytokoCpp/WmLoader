// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "mod/loader.h"

#include "ring/ring.h"

#include <dlfcn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "abi/signature.h"
#include "event/bus.h"
#include "mod/deps.h"
#include "wmloader/wml_api.h"

namespace fs = std::filesystem;

namespace wml {

namespace {

const char* kRoleExtensions[] = {".wmClass", ".wmSClass", ".wmMod",
                                 ".wmEvent",  ".wmData",   ".wmRule", ".wmLink"};

struct ScanItem {
    std::string id;
    std::string dir;
    bool hasMeta = false;
    bool hasSources = false;
};

std::string shellQuote(const std::string& value) {
    std::string out = "'";
    for (char ch : value) {
        if (ch == '\'') {
            out += "'\\''";
        } else {
            out += ch;
        }
    }
    out += "'";
    return out;
}

bool endsWith(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Находит .wmMeta и .dylib в каталоге артефактов.
void findArtifacts(const std::string& dir, std::string& metaPath, std::string& libPath,
                   const std::string& libraryHint = std::string()) {
    std::error_code ec;
    metaPath.clear();
    libPath.clear();
    if (!fs::is_directory(dir, ec)) return;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string name = entry.path().filename().string();
        if (endsWith(name, ".wmMeta") && metaPath.empty()) metaPath = entry.path().string();
        if (!libraryHint.empty() && name == libraryHint) libPath = entry.path().string();
    }
    if (libPath.empty() && !libraryHint.empty()) {
        libPath = pathJoin(dir, libraryHint);
        if (!fileExists(libPath)) libPath.clear();
    }
    if (libPath.empty() && !metaPath.empty()) {
        std::string stem = fileStem(metaPath);
        for (const char* ext : {".dylib", ".so", ".dll"}) {
            std::string candidate = pathJoin(dir, "lib" + stem + ext);
            if (fileExists(candidate)) {
                libPath = candidate;
                break;
            }
        }
    }
}

bool isRoleFile(const std::string& name) {
    for (const char* role : kRoleExtensions) {
        if (endsWith(name, role)) return true;
    }
    return false;
}

void scanMods(const std::string& root, std::vector<ScanItem>& out) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return;
    std::vector<std::string> dirs;
    for (const fs::directory_entry& entry : fs::directory_iterator(root, ec)) {
        if (!entry.is_directory(ec)) continue;
        const std::string name = entry.path().filename().string();
        if (!name.empty() && name[0] == '.') continue;  // кеш и служебные каталоги
        dirs.push_back(name);
    }
    std::sort(dirs.begin(), dirs.end());
    for (const std::string& name : dirs) {
        ScanItem item;
        item.id = name;
        item.dir = pathJoin(root, name);
        std::string metaPath;
        std::string libPath;
        findArtifacts(item.dir, metaPath, libPath);
        item.hasMeta = !metaPath.empty() && !libPath.empty();
        // Мод — каталог, внутри которого (на любой глубине) есть `.wmMod`:
        // `wrkmine build <dir>` сам обходит дерево пакетов. Каталог без `.wmMod`
        // считается контейнером набора модов, и мы заходим в него на уровень.
        std::error_code inner;
        item.hasSources = false;
        for (const fs::directory_entry& entry :
             fs::recursive_directory_iterator(item.dir,
                                              fs::directory_options::skip_permission_denied,
                                              inner)) {
            if (inner) break;
            if (!entry.is_regular_file(inner)) continue;
            const std::string fileNameText = entry.path().filename().string();
            if (endsWith(fileNameText, ".wmMod")) {
                item.hasSources = true;
                break;
            }
        }
        if (!item.hasSources && !item.hasMeta) {
            // мод без `.wmMod` (библиотечный пакет) — роли-файлы без `mod`
            for (const fs::directory_entry& entry :
                 fs::recursive_directory_iterator(item.dir,
                                                  fs::directory_options::skip_permission_denied,
                                                  inner)) {
                if (inner) break;
                if (!entry.is_regular_file(inner)) continue;
                if (isRoleFile(entry.path().filename().string())) {
                    item.hasSources = true;
                    break;
                }
            }
        }
        if (!item.hasMeta && !item.hasSources) {
            std::vector<ScanItem> nested;
            scanMods(item.dir, nested);
            for (ScanItem& child : nested) {
                child.id = name + "/" + child.id;
                out.push_back(std::move(child));
            }
            continue;
        }
        out.push_back(std::move(item));
    }
}

// Отпечатки исходников: relpath -> blake3(sourceFingerprint).
bool collectSources(const std::string& dir, std::map<std::string, Hash32>& out,
                    std::string& error) {
    std::error_code ec;
    std::vector<fs::path> files;
    for (const fs::directory_entry& entry :
         fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied,
                                          ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        if (!isRoleFile(entry.path().filename().string())) continue;
        files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& path : files) {
        std::string text;
        if (!readFile(path.string(), text, error)) return false;
        std::string normalized = sourceFingerprint(text);
        out[fs::relative(path, dir, ec).string()] =
            blake3(reinterpret_cast<const std::uint8_t*>(normalized.data()), normalized.size());
    }
    return true;
}

std::string compilerStamp(const std::string& compilerPath) {
    std::error_code ec;
    std::string stamp = compilerPath;
    stamp += "|";
    auto size = fs::file_size(compilerPath, ec);
    stamp += ec ? "0" : std::to_string(size);
    stamp += "|";
    auto time = fs::last_write_time(compilerPath, ec);
    stamp += ec ? "0" : std::to_string(static_cast<long long>(time.time_since_epoch().count()));
    const char* stdlib = std::getenv("WRKMINE_STDLIB");
    if (stdlib != nullptr) {
        stamp += "|stdlib=";
        stamp += stdlib;
    }
    return stamp;
}

// Кеш решения — на пару (мод, набор флагов): сборка с `--emit-llvm` и без него
// даёт одинаковую библиотеку, но разные артефакты, и они не должны затирать
// друг друга (как и в .wrkbuild самого компилятора).
std::string cachePath(const Registry& reg, const std::string& id,
                      const std::string& flags) {
    Hash32 key = blake3(flags);
    std::string shortKey = hex(key).substr(0, 8);
    return pathJoin(pathJoin(reg.cacheRoot, id), "cache-" + shortKey + ".wml");
}

struct CacheFile {
    std::string compiler;
    std::string flags;
    std::map<std::string, std::string> sources;
    std::map<std::string, std::string> deps;
    std::string abi;
    std::string binary;
    std::string metaPath;
    std::string libPath;
};

bool readCache(const std::string& path, CacheFile& out) {
    std::string text;
    std::string error;
    if (!readFile(path, text, error)) return false;
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line) || line.rfind("WMCACHE 1", 0) != 0) return false;
    while (std::getline(lines, line)) {
        if (line.empty()) continue;
        std::size_t space = line.find(' ');
        std::string kind = space == std::string::npos ? line : line.substr(0, space);
        std::string rest = space == std::string::npos ? std::string() : line.substr(space + 1);
        if (kind == "compiler") out.compiler = rest;
        else if (kind == "flags") out.flags = rest;
        else if (kind == "abi") out.abi = rest;
        else if (kind == "binary") out.binary = rest;
        else if (kind == "meta") out.metaPath = rest;
        else if (kind == "lib") out.libPath = rest;
        else {
            std::size_t tab = rest.find('\t');
            if (tab == std::string::npos) continue;
            std::string value = rest.substr(0, tab);
            std::string name = rest.substr(tab + 1);
            if (kind == "source") out.sources[name] = value;
            else if (kind == "dep") out.deps[name] = value;
        }
    }
    return true;
}

bool writeCache(const std::string& path, const CacheFile& cache, std::string& error) {
    std::ostringstream out;
    out << "WMCACHE 1\n";
    out << "compiler " << cache.compiler << "\n";
    out << "flags " << cache.flags << "\n";
    out << "abi " << cache.abi << "\n";
    out << "binary " << cache.binary << "\n";
    out << "meta " << cache.metaPath << "\n";
    out << "lib " << cache.libPath << "\n";
    for (const auto& dep : cache.deps) out << "dep " << dep.second << '\t' << dep.first << "\n";
    for (const auto& source : cache.sources) {
        out << "source " << source.second << '\t' << source.first << "\n";
    }
    return writeFileAtomic(path, out.str(), error);
}

struct BuildResult {
    int32_t exitCode = -1;
    std::string output;
    int64_t elapsedMs = 0;
};

BuildResult runCompiler(const Registry& reg, const std::string& modDir,
                        const std::string& outDir, bool emitLlvm, bool debug) {
    BuildResult result;
    std::ostringstream command;
    if (!reg.stdlibPath.empty()) {
        command << "WRKMINE_STDLIB=" << shellQuote(reg.stdlibPath) << " ";
    }
    if (!reg.storeRoot.empty()) {
        command << "WRKMINE_STORE=" << shellQuote(reg.storeRoot) << " ";
    }
    command << shellQuote(reg.compilerPath) << " build " << shellQuote(modDir) << " --out "
            << shellQuote(outDir) << " -O2";
    if (emitLlvm) command << " --emit-llvm";
    if (debug) command << " -g";
    command << " 2>&1";

    struct timespec start{};
    struct timespec finish{};
    clock_gettime(CLOCK_MONOTONIC, &start);
    FILE* pipe = popen(command.str().c_str(), "r");
    if (pipe == nullptr) {
        result.output = "не удалось запустить компилятор";
        return result;
    }
    std::array<char, 4096> buffer{};
    std::size_t got = 0;
    while ((got = fread(buffer.data(), 1, buffer.size(), pipe)) > 0) {
        result.output.append(buffer.data(), got);
    }
    int status = pclose(pipe);
    clock_gettime(CLOCK_MONOTONIC, &finish);
    result.elapsedMs = (finish.tv_sec - start.tv_sec) * 1000LL +
                       (finish.tv_nsec - start.tv_nsec) / 1000000LL;
    result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return result;
}

bool targetMatches(const std::string& target) {
    // Сверяем архитектуру и ОС, версию ОС в тройке игнорируем.
    const char* arch =
#if defined(__aarch64__) || defined(__arm64__)
        "aarch64";
#elif defined(__x86_64__)
        "x86_64";
#else
        "";
#endif
    if (arch[0] == '\0') return true;
    bool archOk = target.rfind(arch, 0) == 0;
    if (!archOk && strcmp(arch, "aarch64") == 0) archOk = target.rfind("arm64", 0) == 0;
    if (!archOk && strcmp(arch, "x86_64") == 0) archOk = target.rfind("amd64", 0) == 0;
#if defined(__APPLE__)
    bool osOk = target.find("apple") != std::string::npos;
#elif defined(__linux__)
    bool osOk = target.find("linux") != std::string::npos;
#else
    bool osOk = true;
#endif
    return archOk && osOk;
}

// Сверка binary_hash. Начиная с WrkMine v1.1.0 (коммит 870255f) компилятор
// считает BLAKE3 по официальным векторам, поэтому сверяем стандартной
// реализацией (third_party/blake3). Копия третьей стороны wrkmine_blake3
// оставлена только как вторая реализация для теста векторов.
bool verifyBinaryHash(const Meta& meta, const std::string& libPath, bool& usedCompat,
                      std::string& error) {
    usedCompat = false;
    std::vector<std::uint8_t> bytes;
    if (!readFileBytes(libPath, bytes, error)) return false;
    Hash32 digest = blake3(bytes.data(), bytes.size());
    if (digest == meta.binaryHash) return true;
    error = "binary_hash не сошёлся: в .wmMeta " + hex(meta.binaryHash).substr(0, 16) +
            "…, файл даёт blake3:" + hex(digest).substr(0, 16) +
            "… (артефакт собран другой версией компилятора — пересоберите мод)";
    return false;
}

std::string flagsCanonical(bool emitLlvm, bool debug) {
    std::string out = "O2|";
    out += debug ? "debug" : "nodebug";
    out += emitLlvm ? "|ll" : "";
    return out;
}

}  // namespace

Registry& registry() {
    static Registry instance;
    return instance;
}

void* resolveSymbol(ModEntry& mod, const std::string& symbol) {
    auto found = mod.symbols.find(symbol);
    if (found != mod.symbols.end()) return found->second;
    if (mod.handle == nullptr) return nullptr;
    void* address = dlsym(mod.handle, symbol.c_str());
    if (address != nullptr) mod.symbols[symbol] = address;
    return address;
}

ModEntry* findModByPackage(const std::string& package) {
    for (auto& mod : registry().mods) {
        if (mod->meta.packageName == package) return mod.get();
    }
    return nullptr;
}

const MetaType* findTypeAnywhere(const std::string& fqn) {
    for (const auto& mod : registry().mods) {
        if (const MetaType* type = mod->meta.findType(fqn)) return type;
    }
    for (const DepEntry& dep : registry().deps) {
        if (const MetaType* type = dep.meta.findType(fqn)) return type;
    }
    return nullptr;
}

ModEntry* findModBySymbol(const std::string& symbol) {
    // wm$<pkg>$<Type>$<member> — пакет это второй сегмент.
    if (symbol.rfind("wm$", 0) != 0) return nullptr;
    std::size_t first = 3;  // после "wm$"
    std::size_t second = symbol.find('$', first);
    if (second == std::string::npos) return nullptr;
    std::string pkg = symbol.substr(first, second - first);
    ModEntry* direct = findModByPackage(pkg);
    if (direct != nullptr) return direct;
    for (auto& mod : registry().mods) {
        if (mod->meta.findType(pkg + "/" + symbol.substr(second + 1)) != nullptr) return mod.get();
    }
    return nullptr;
}

void* mountInstance(ModEntry& mod, const std::string& alias) {
    if (alias.empty() || !mod.meta.hasModName()) return nullptr;
    const std::string symbol =
        "wm$" + mod.meta.packageName + "$" + mod.meta.modName + "$wm_mount$" + alias;
    auto* getter = resolveSymbol(mod, symbol);
    if (getter == nullptr) return nullptr;
    return reinterpret_cast<void* (*)()>(getter)();
}

int32_t ensureSelf(ModEntry& mod, const MetaType& type, void** out) {
    auto found = mod.selves.find(type.fqn);
    if (found == mod.selves.end()) {
        std::uint64_t size = type.instanceSize;
        if (size == 0) {
            // У события в .wmMeta нет instanceSize (WRKM-17). Контракт 1.0 держит
            // регистрацию обработчиков на стороне мода, поэтому «слепой» буфер
            // здесь — только путь для отладки: даём заведомо большой нулевой блок.
            size = 4096;
            log(LogLevel::Warn, "тип `" + type.fqn +
                                    "` без instanceSize в .wmMeta — self-буфер 4096 байт");
        } else {
            size += 64;  // запас, чтобы чужая раскладка не портила соседнюю память
        }
        auto insert = mod.selves.emplace(type.fqn, std::vector<std::uint8_t>(size, 0));
        found = insert.first;
        // Событие: экземпляр берём у мода через `wm_mount$<alias>` (§11.2 контракта),
        // если такой символ есть; иначе остаётся wm_new по instanceSize.
        if (type.kind == 4 && mod.meta.hasModName()) {
            const std::string prefix =
                "wm$" + mod.meta.packageName + "$" + mod.meta.modName + "$wm_mount$";
            for (const MetaEvent& event : mod.meta.events) {
                if (event.fqn != type.fqn) continue;
                for (const std::string& alias : {std::string("guard"), std::string("watch")}) {
                    if (void* getter = resolveSymbol(mod, prefix + alias)) {
                        void* instance = reinterpret_cast<void* (*)()>(getter)();
                        if (instance != nullptr) {
                            mod.mountInstances[type.fqn] = instance;
                            log(LogLevel::Info, "событие " + type.fqn + " взято через " + prefix +
                                                    alias);
                            *out = instance;
                            return WML_OK;
                        }
                    }
                }
            }
        }
        void* ctor = resolveSymbol(mod, "wm$" + type.pkg() + "$" + type.name() + "$wm_new");
        if (ctor != nullptr) {
            // wm_new(self) — экземпляр в нашем буфере, поля с инициализаторами.
            reinterpret_cast<void (*)(void*)>(ctor)(found->second.data());
        }
    }
    *out = found->second.data();
    return WML_OK;
}

int32_t callPlain(void* fn) {
    if (fn == nullptr) return WML_ERR_SYMBOL;
    reinterpret_cast<void (*)()>(fn)();
    return WML_OK;
}

int32_t callExport(const char* symbol, const char* signature, const int64_t* args,
                   int32_t argc, int64_t* outWords, int32_t outWordCount, void* outBuffer,
                   int64_t outCapacity) {
    if (symbol == nullptr || symbol[0] == '\0') {
        return fail(WML_ERR_INVALID, "wml_call: пустой символ");
    }
    ModEntry* mod = findModBySymbol(symbol);
    if (mod == nullptr) {
        return fail(WML_ERR_MOD_NOT_LOADED, std::string("символ не принадлежит загруженному моду: ") +
                                                symbol);
    }
    void* fn = resolveSymbol(*mod, symbol);
    if (fn == nullptr) {
        return fail(WML_ERR_SYMBOL, std::string("dlsym не нашёл ") + symbol);
    }
    // Разбор символа: wm$<pkg>$<Type>$<member>
    const std::string text = symbol;
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        std::size_t at = text.find('$', start);
        if (at == std::string::npos) {
            parts.push_back(text.substr(start));
            break;
        }
        parts.push_back(text.substr(start, at - start));
        start = at + 1;
    }
    bool needsSelf = false;
    MetaType selfType;
    bool haveSelfType = false;
    if (parts.size() == 4 && parts[0] == "wm") {
        const MetaType* type = mod->meta.findType(parts[1] + "/" + parts[2]);
        if (type != nullptr && (type->kind == 2 || type->kind == 4)) {
            needsSelf = true;
            selfType = *type;
            haveSelfType = true;
        }
    }

    CallPlan plan;
    std::string error;
    if (!buildCallPlan(mod->meta, signature == nullptr ? "" : signature, needsSelf, plan, error)) {
        return fail(WML_ERR_UNSUPPORTED, "wml_call: " + error);
    }
    if (static_cast<std::size_t>(argc) + (needsSelf ? 1u : 0u) +
            (plan.ret == CallPlan::Ret::Sret ? 1u : 0u) !=
        plan.slots.size()) {
        return fail(WML_ERR_INVALID,
                    "wml_call: сигнатура ждёт " + std::to_string(plan.slots.size()) +
                        " слотов (с self и буфером), передано " + std::to_string(argc));
    }

    std::vector<std::uint64_t> words;
    words.reserve(plan.slots.size());
    if (plan.ret == CallPlan::Ret::Sret) {
        if (outBuffer == nullptr ||
            static_cast<std::uint64_t>(outCapacity) < plan.sretSize) {
            return fail(WML_ERR_INVALID,
                        "wml_call: для агрегатного результата нужен буфер >= " +
                            std::to_string(plan.sretSize) + " байт");
        }
        words.push_back(reinterpret_cast<std::uint64_t>(outBuffer));
    }
    if (needsSelf) {
        if (!haveSelfType) return fail(WML_ERR_INTERNAL, "не найден тип для self");
        void* self = nullptr;
        int32_t rc = ensureSelf(*mod, selfType, &self);
        if (rc != WML_OK) return rc;
        words.push_back(reinterpret_cast<std::uint64_t>(self));
    }
    for (int32_t i = 0; i < argc; ++i) words.push_back(static_cast<std::uint64_t>(args[i]));

    std::uint64_t value[2] = {0, 0};
    int32_t rc = invokePlanned(fn, plan, words.data(), words.size(), value);
    if (rc == WML_OK && outWords != nullptr) {
        outWords[0] = static_cast<int64_t>(value[0]);
        if (outWordCount >= 2) outWords[1] = static_cast<int64_t>(value[1]);
    }
    if (rc == WML_OK) {
        // Ошибки рантайма мода — в его last_error (как wrkmine host).
        if (void* errorFn = resolveSymbol(*mod, "wm$rt$last_error")) {
            const char* message = reinterpret_cast<const char* (*)()>(errorFn)();
            if (message != nullptr && message[0] != '\0') {
                int64_t len = 0;
                if (void* lenFn = resolveSymbol(*mod, "wm$rt$last_error_len")) {
                    len = reinterpret_cast<int64_t (*)()>(lenFn)();
                }
                log(LogLevel::Warn, std::string("мод ") + mod->meta.packageName +
                                        " сообщает: " + std::string(message, len > 0 ? len : 0));
            }
        }
    }
    return rc;
}

int32_t loadAll(const std::string& modsDir, int32_t flags) {
    Registry& reg = registry();
    reg.modsRoot = modsDir;
    if (reg.cacheRoot.empty()) reg.cacheRoot = pathJoin(modsDir, ".wmloader-cache");
    if (reg.compilerPath.empty()) {
        const char* env = std::getenv("WRKMINE");
        reg.compilerPath = env != nullptr && env[0] != '\0' ? env : "wrkmine";
    }
    if (reg.stdlibPath.empty()) {
        const char* env = std::getenv("WRKMINE_STDLIB");
        if (env != nullptr && env[0] != '\0') reg.stdlibPath = env;
    }
    if (reg.storeRoot.empty()) {
        const char* env = std::getenv("WRKMINE_STORE");
        if (env != nullptr && env[0] != '\0') reg.storeRoot = env;
    }

    std::vector<ScanItem> items;
    // Каталог — ОДИН мод только если в нём есть `.wmMod`, а ни у одного его
    // прямого подкаталога своего `.wmMod` нет. Иначе это коллекция модов
    // (обычный `mods/`), и каждый её подкаталог — отдельный мод.
    auto hasModDecl = [](const std::string& dir) {
        std::error_code walkEc;
        for (const fs::directory_entry& entry :
             fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied,
                                              walkEc)) {
            if (walkEc) break;
            if (!entry.is_regular_file(walkEc)) continue;
            if (endsWith(entry.path().filename().string(), ".wmMod")) return true;
        }
        return false;
    };
    bool rootIsMod = false;
    if (hasModDecl(modsDir)) {
        bool childIsMod = false;
        std::error_code listEc;
        for (const fs::directory_entry& entry : fs::directory_iterator(modsDir, listEc)) {
            if (!entry.is_directory(listEc)) continue;
            if (hasModDecl(entry.path().string())) {
                childIsMod = true;
                break;
            }
        }
        rootIsMod = !childIsMod;
    }
    if (rootIsMod) {
        ScanItem item;
        item.id = fileName(modsDir);
        item.dir = modsDir;
        item.hasSources = true;
        std::string metaPath;
        std::string libPath;
        findArtifacts(modsDir, metaPath, libPath);
        item.hasMeta = !metaPath.empty() && !libPath.empty();
        items.push_back(std::move(item));
    } else {
        scanMods(modsDir, items);
    }
    if (items.empty()) {
        return fail(WML_ERR_IO, "в " + modsDir + " нет ни одного каталога мода");
    }
    log(LogLevel::Info, "найдено каталогов модов: " + std::to_string(items.size()));

    bool emitLlvm = (flags & WML_LOAD_EMIT_LLVM) != 0;
    bool debug = (flags & WML_LOAD_DEBUG) != 0;

    for (const ScanItem& item : items) {
        auto mod = std::make_unique<ModEntry>();
        mod->id = item.id;
        mod->dir = item.dir;
        std::string metaPath;
        std::string libPath;
        findArtifacts(item.dir, metaPath, libPath);
        bool built = false;

        std::map<std::string, Hash32> sources;
        std::string error;
        if (item.hasSources && (flags & WML_LOAD_BUILD) != 0) {
            if (!collectSources(item.dir, sources, error)) {
                mod->status = WML_MOD_FAILED;
                mod->reason = error;
                reg.mods.push_back(std::move(mod));
                continue;
            }
            CacheFile cache;
            const std::string stamp = compilerStamp(reg.compilerPath);
            const std::string flagsText = flagsCanonical(emitLlvm, debug);
            const std::string cacheFile = cachePath(reg, item.id, flagsText);
            bool haveCache = readCache(cacheFile, cache);
            bool hit = haveCache && cache.compiler == stamp && cache.flags == flagsText &&
                       !sources.empty() && cache.sources.size() == sources.size() &&
                       fileExists(cache.metaPath) && fileExists(cache.libPath);
            if (!hit) {
                std::string why = !haveCache ? "нет файла кеша" : (cache.compiler != stamp
                    ? "изменился компилятор" : (cache.flags != flagsText ? "флаги"
                    : (cache.sources.size() != sources.size() ? "набор исходников"
                       : "хеши исходников")));
                log(LogLevel::Debug, "кеш мода " + item.id + " не принят: " + why);
            }
            if (hit) {
                for (const auto& source : sources) {
                    auto cached = cache.sources.find(source.first);
                    if (cached == cache.sources.end() ||
                        cached->second != hex(source.second)) {
                        hit = false;
                        break;
                    }
                }
            }
            if (!hit) {
                std::string why = !haveCache ? "нет файла кеша" : (cache.compiler != stamp
                    ? "изменился компилятор" : (cache.flags != flagsText ? "флаги"
                    : (cache.sources.size() != sources.size() ? "набор исходников"
                       : "хеши исходников")));
                log(LogLevel::Debug, "кеш мода " + item.id + " не принят: " + why);
            }
            if (hit) {
                log(LogLevel::Info, "мод " + item.id + ": кеш актуален (исходники и компилятор не менялись)");
                built = true;
                metaPath = cache.metaPath;
                libPath = cache.libPath;
            } else {
                mod->fromSource = true;
                std::string outDir = pathJoin(reg.cacheRoot, item.id);
                fs::create_directories(outDir);
                log(LogLevel::Info, "мод " + item.id + ": сборка `" + reg.compilerPath + " build " +
                                        item.dir + " --out " + outDir + "`");
                BuildResult result = runCompiler(reg, item.dir, outDir, emitLlvm, debug);
                mod->buildMs = result.elapsedMs;
                if (result.exitCode != 0) {
                    mod->status = WML_MOD_FAILED;
                    mod->reason = "wrkmine build: код " + std::to_string(result.exitCode);
                    log(LogLevel::Error, mod->reason + "\n" + result.output);
                    reg.mods.push_back(std::move(mod));
                    continue;
                }
                // Диагностики-предупреждения тоже показываем.
                if (result.output.find(": warning: ") != std::string::npos) {
                    log(LogLevel::Warn, "wrkmine build: " + result.output);
                }
                findArtifacts(outDir, metaPath, libPath);
                built = true;
                if (!metaPath.empty() && !libPath.empty()) {
                    CacheFile write;
                    write.compiler = stamp;
                    write.flags = flagsText;
                    std::error_code absEc;
                    write.metaPath = fs::absolute(metaPath, absEc).string();
                    write.libPath = fs::absolute(libPath, absEc).string();
                    for (const auto& source : sources) {
                        write.sources[source.first] = hex(source.second);
                    }
                    std::string cacheError;
                    if (!writeCache(cacheFile, write, cacheError)) {
                        log(LogLevel::Warn, "кеш не записан: " + cacheError);
                    }
                }
            }
        } else if (item.hasMeta) {
            built = true;
        }

        mod->status = WML_MOD_UNLOADED;
        if (!built || metaPath.empty() || libPath.empty()) {
            mod->status = WML_MOD_SKIPPED;
            mod->reason = item.hasSources ? "мод не собран (WML_LOAD_BUILD выключен)"
                                          : "нет .wmMeta + библиотеки и нет исходников .wm*";
            reg.mods.push_back(std::move(mod));
            continue;
        }

        mod->metaPath = metaPath;
        mod->libPath = libPath;
        mod->buildDir = parentDir(metaPath);
        if (!readMeta(metaPath, mod->meta, error)) {
            mod->status = WML_MOD_FAILED;
            mod->reason = error;
            reg.mods.push_back(std::move(mod));
            continue;
        }
        if (mod->meta.formatVersion < 3) {
            log(LogLevel::Warn, "мод " + mod->id + ": WMTA/2 — старый контракт вызова "
                                "(агрегаты по полям до WRKM-17), пересоберите мод");
        }
        if ((flags & WML_LOAD_VERIFY) != 0) {
            // Порядок проверок (контракт WrkMine 1.1.0): целостность меты уже
            // проверена парсером (fmt/усечение/лишние байты/трейлер), дальше —
            // контракт вызова, затем зависимости (см. resolveDependencies), и
            // только потом binary_hash самого мода.
            if (!targetMatches(mod->meta.target)) {
                mod->status = WML_MOD_FAILED;
                mod->reason = "мод собран под другую платформу: " + mod->meta.target;
                reg.mods.push_back(std::move(mod));
                continue;
            }
            if (mod->meta.formatVersion >= 3 && !mod->meta.aggregatesByPointer()) {
                mod->status = WML_MOD_FAILED;
                mod->reason = "мод собран со старым контрактом вызова (агрегаты по значению) — "
                              "пересоберите компилятором 1.1";
                reg.mods.push_back(std::move(mod));
                continue;
            }
            if (mod->meta.formatVersion < 3) {
                log(LogLevel::Warn, "мод " + item.id + ": WMTA/2 — нет бита контракта вызова, "
                                    "работаем как с агрегатами-указателями");
            }
        }
        reg.mods.push_back(std::move(mod));
    }

    // Топологический порядок по requires/resolved (внутри загружаемого набора).
    std::vector<ModEntry*> order;
    std::vector<ModEntry*> pending;
    for (auto& mod : reg.mods) {
        if (mod->status != WML_MOD_UNLOADED) continue;  // в набор идут только готовые
        pending.push_back(mod.get());
    }
    std::set<std::string> loaded;
    while (!pending.empty()) {
        bool progressed = false;
        for (auto it = pending.begin(); it != pending.end();) {
            ModEntry* mod = *it;
            bool ready = true;
            for (const auto& requirement : mod->meta.requiresList) {
                bool insideSet = false;
                for (ModEntry* other : pending) {
                    if (other->meta.packageName == requirement.first) insideSet = true;
                }
                for (auto& done : order) {
                    if (done->meta.packageName == requirement.first) insideSet = false;
                }
                if (insideSet && loaded.count(requirement.first) == 0) {
                    ready = false;
                    break;
                }
            }
            if (!ready) {
                ++it;
                continue;
            }
            order.push_back(mod);
            loaded.insert(mod->meta.packageName);
            it = pending.erase(it);
            progressed = true;
        }
        if (!progressed) {
            for (ModEntry* mod : pending) {
                mod->status = WML_MOD_FAILED;
                mod->reason = "циклическая зависимость внутри набора модов";
            }
            break;
        }
    }

    // Зависимости: резолв из store, проверка abi/binary/symbols и явная загрузка
    // библиотек ДО потребителей (а не «dyld сам подтянет по LC_LOAD_DYLIB»).
    std::vector<std::string> packagesInSet;
    for (ModEntry* mod : order) packagesInSet.push_back(mod->meta.packageName);
    int32_t depRc = resolveDependencies(packagesInSet);
    if (depRc != WML_OK) {
        for (ModEntry* mod : order) {
            if (mod->meta.resolved.empty()) continue;
            mod->status = WML_MOD_FAILED;
            mod->reason = "зависимости не разрешены (wml_dep_get)";
        }
    }

    for (ModEntry* mod : order) {
        if (mod->status == WML_MOD_FAILED) continue;
        if ((flags & WML_LOAD_VERIFY) != 0) {
            bool usedCompat = false;
            std::string hashError;
            if (!verifyBinaryHash(mod->meta, mod->libPath, usedCompat, hashError)) {
                mod->status = WML_MOD_FAILED;
                mod->reason = hashError;
                log(LogLevel::Error, "мод " + mod->id + ": " + hashError);
                continue;
            }
            if (usedCompat) {
                log(LogLevel::Warn, "мод " + mod->id +
                                        ": binary_hash сошёлся только по семантике компилятора "
                                        "(артефакт собран до исправления BLAKE3)");
            }
        }
        void* handle = dlopen(mod->libPath.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (handle == nullptr) {
            const char* reason = dlerror();
            mod->status = WML_MOD_FAILED;
            mod->reason = std::string("dlopen: ") + (reason != nullptr ? reason : "неизвестно");
            log(LogLevel::Error, "мод " + mod->id + ": " + mod->reason);
            continue;
        }
        mod->handle = handle;
        // WMTA/3 несёт имя `mod`-объявления в шапке; WMTA/2 — нет, тогда
        // остаётся вывод из имени файла библиотеки (lib<Mod>.dylib).
        const std::string modName = mod->meta.hasModName() ? mod->meta.modName
                                                           : fileStem(mod->meta.library);
        std::string initSymbol = "wm$" + mod->meta.packageName + "$" + modName + "$wm_init";
        void* init = resolveSymbol(*mod, initSymbol);
        int32_t initRc = WML_OK;
        if (init != nullptr) {
            setCurrentOwner(mod);
            initRc = callPlain(init);
            setCurrentOwner(nullptr);
            mod->inited = true;
        } else {
            log(LogLevel::Warn, "мод " + mod->id + ": нет " + initSymbol +
                                    " (имя мода выведено из имени файла библиотеки)");
            // Пробуем по символам mod-роли из .wmMeta.
            for (const MetaFunc& func : mod->meta.funcs) {
                std::size_t first = func.symbol.find('$', 3);
                std::size_t second = first == std::string::npos ? first : func.symbol.find('$', first + 1);
                if (first == std::string::npos) continue;
                void* candidate = resolveSymbol(*mod, func.symbol);
                if (candidate == nullptr) continue;
                std::string guess = func.symbol.substr(0, first) + "$" +
                                    func.symbol.substr(first + 1, (second == std::string::npos
                                                                       ? func.symbol.size()
                                                                       : second - first - 1));
                void* ctor = resolveSymbol(*mod, guess + "$wm_init");
                if (ctor != nullptr) {
                    initRc = callPlain(ctor);
                    mod->inited = true;
                    break;
                }
            }
        }
        if (initRc != WML_OK) {
            mod->status = WML_MOD_FAILED;
            mod->reason = "wm_init вернул ошибку " + std::to_string(initRc);
            dlclose(mod->handle);
            mod->handle = nullptr;
            continue;
        }
        mod->status = WML_MOD_LOADED;
        log(LogLevel::Info, "мод " + mod->meta.packageName + " " + mod->meta.packageVersion +
                                " загружен (" + fileName(mod->libPath) + ", типов " +
                                std::to_string(mod->meta.types.size()) + ", функций " +
                                std::to_string(mod->meta.funcs.size()) + ", событий " +
                                std::to_string(mod->meta.events.size()) + ")");
    }

    int32_t loadedCount = 0;
    for (const auto& mod : reg.mods) {
        if (mod->status == WML_MOD_LOADED) ++loadedCount;
    }
    if (loadedCount == 0) {
        return fail(WML_ERR_DEPENDENCY, "ни один мод не загрузился");
    }
    return WML_OK;
}

namespace {

// Символы wm_init/wm_unload для мода (имя мода из WMTA/3, иначе — из имени файла).
std::string entrySymbol(const ModEntry& mod, const char* member) {
    const std::string modName =
        mod.meta.hasModName() ? mod.meta.modName : fileStem(mod.meta.library);
    return "wm$" + mod.meta.packageName + "$" + modName + "$" + member;
}

}  // namespace

int32_t reloadMod(const std::string& modId) {
    Registry& reg = registry();
    ModEntry* target = nullptr;
    for (auto& mod : reg.mods) {
        if (mod->id == modId) target = mod.get();
    }
    if (target == nullptr) {
        return fail(WML_ERR_INVALID, "мод `" + modId + "` не найден в реестре");
    }
    if (target->handle == nullptr) {
        return fail(WML_ERR_STATE, "мод `" + modId + "` не загружен");
    }
    // Зависимые моды перезагружать нельзя по одному: их символы указывают в старый образ.
    for (const auto& other : reg.mods) {
        if (other.get() == target || other->handle == nullptr) continue;
        for (const auto& requirement : other->meta.requiresList) {
            if (requirement.first == target->meta.packageName) {
                return fail(WML_ERR_DEPENDENCY, "от `" + modId + "` зависит мод " + other->id +
                                                    " — перезагрузите набор целиком");
            }
        }
    }

    log(LogLevel::Info, "перезагрузка мода " + modId + ": выгрузка");
    if (void* unload = resolveSymbol(*target, entrySymbol(*target, "wm_unload"))) {
        callPlain(unload);
    }
    clearSubscribersOwnedBy(target);
    target->selves.clear();
    target->symbols.clear();
    if (dlclose(target->handle) != 0) {
        log(LogLevel::Warn, "dlclose при перезагрузке " + modId + " не удался");
    }
    target->handle = nullptr;
    target->inited = false;
    target->status = WML_MOD_UNLOADED;

    // Пересборка, если мод из исходников (иначе берём готовые артефакты).
    std::string metaPath = target->metaPath;
    std::string libPath = target->libPath;
    if (target->fromSource) {
        std::string outDir = pathJoin(reg.cacheRoot, target->id);
        BuildResult result = runCompiler(reg, target->dir, outDir, false, false);
        target->buildMs = result.elapsedMs;
        if (result.exitCode != 0) {
            target->status = WML_MOD_FAILED;
            target->reason = "пересборка: код " + std::to_string(result.exitCode);
            return fail(WML_ERR_BUILD, target->reason + "\n" + result.output);
        }
        findArtifacts(outDir, metaPath, libPath);
    }
    Meta fresh;
    std::string error;
    if (!readMeta(metaPath, fresh, error)) {
        target->status = WML_MOD_FAILED;
        target->reason = error;
        return fail(WML_ERR_META, error);
    }
    bool usedCompat = false;
    if (!verifyBinaryHash(fresh, libPath, usedCompat, error)) {
        target->status = WML_MOD_FAILED;
        target->reason = error;
        return fail(WML_ERR_ABI, error);
    }
    void* handle = dlopen(libPath.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        const char* reason = dlerror();
        target->status = WML_MOD_FAILED;
        target->reason = std::string("dlopen: ") + (reason != nullptr ? reason : "неизвестно");
        return fail(WML_ERR_IO, target->reason);
    }
    target->handle = handle;
    target->meta = fresh;
    target->metaPath = metaPath;
    target->libPath = libPath;
    if (void* init = resolveSymbol(*target, entrySymbol(*target, "wm_init"))) {
        setCurrentOwner(target);
        callPlain(init);
        setCurrentOwner(nullptr);
        target->inited = true;
    }
    target->status = WML_MOD_LOADED;
    // Новая генерация: подписчики Java должны сбросить указатели на мод.
    std::uint64_t generation = Ring::instance().generation() + 1;
    Ring::instance().setGeneration(generation);
    if (Ring::instance().alive()) {
        std::uint8_t* ctrl = const_cast<std::uint8_t*>(Ring::instance().base());
        __atomic_store_n(reinterpret_cast<std::uint64_t*>(ctrl + 0x30), generation,
                         __ATOMIC_RELEASE);
    }
    log(LogLevel::Info, "мод " + modId + " перезагружен, generation=" +
                            std::to_string(generation));
    return WML_OK;
}

int32_t unloadAll() {
    Registry& reg = registry();
    int32_t failures = 0;
    for (auto it = reg.mods.rbegin(); it != reg.mods.rend(); ++it) {
        ModEntry& mod = **it;
        if (mod.handle == nullptr) continue;
        const std::string modName = mod.meta.hasModName() ? mod.meta.modName
                                                         : fileStem(mod.meta.library);
        std::string unloadSymbol =
            "wm$" + mod.meta.packageName + "$" + modName + "$wm_unload";
        if (void* unload = resolveSymbol(mod, unloadSymbol)) {
            callPlain(unload);
        }
        mod.selves.clear();
        mod.symbols.clear();
        if (dlclose(mod.handle) != 0) {
            log(LogLevel::Warn, "dlclose для " + mod.id + " не удался");
            ++failures;
        }
        mod.handle = nullptr;
        mod.inited = false;
        mod.status = WML_MOD_UNLOADED;
    }
    return failures == 0 ? WML_OK : WML_ERR_INTERNAL;
}

}  // namespace wml
