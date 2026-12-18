// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Реестр модов: обнаружение, сборка, верификация, dlopen-жизненный цикл.
// Жизненным циклом .dylib владеет ядро (решение R17): dlopen(RTLD_NOW|RTLD_LOCAL)
// → wm_init → … → wm_unload → dlclose.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "meta/wmta2.h"
#include "wml_internal.h"

namespace wml {

struct ModEntry {
    std::string id;   // имя каталога в mods/
    std::string dir;
    std::string metaPath;
    std::string libPath;
    std::string buildDir;
    Meta meta;
    void* handle = nullptr;
    bool inited = false;
    bool disabled = false;  // мод упал: больше не вызываем, подписки сняты
    bool fromSource = false;
    int32_t status = 1;  // WML_MOD_*
    std::string reason;
    int64_t buildMs = 0;
    std::unordered_map<std::string, void*> symbols;
    // self-буферы экземпляров (по fqn типа), создаются лениво через wm_new
    std::unordered_map<std::string, std::vector<std::uint8_t>> selves;
    std::unordered_map<std::string, bool> selfInit;
    // Экземпляры mount, полученные у мода через wm_mount$<alias> (события).
    std::unordered_map<std::string, void*> mountInstances;
    // Экземпляры, созданные ядром для ссылочных полей (каждый член — свой объект),
    // живут до выгрузки мода.
    std::vector<std::unique_ptr<std::vector<std::uint8_t>>> ownedInstances;
};

struct DepEntry;

struct Registry {
    std::vector<std::unique_ptr<ModEntry>> mods;
    std::vector<DepEntry> deps;
    std::string modsRoot;
    std::string cacheRoot;
    std::string storeRoot;
    std::string compilerPath;
    std::string stdlibPath;
};

Registry& registry();

// Полная загрузка набора: скан → сборка → верификация → топосорт → dlopen/wm_init.
int32_t loadAll(const std::string& modsDir, int32_t flags);
int32_t unloadAll();
// Частичная перезагрузка одного мода (generation++, снятие его подписок).
int32_t reloadMod(const std::string& modId);
// Выгрузить один мод (wm_unload → dlclose → снятие подписок). Отказ, если от
// него зависят загруженные моды.
int32_t unloadMod(const std::string& modId);

// Выключить мод после падения: снять подписки, отправить FAULT в кольцо.
void disableMod(ModEntry& mod, std::int32_t faultCode, const std::string& message);
// Зарегистрировать хук падения обработчиков (вызывает disableMod).
void installModFaultHook();

// Вызов экспорта мода (см. wml_api.h wml_call).
int32_t callExport(const char* symbol, const char* signature, const int64_t* args,
                   int32_t argc, int64_t* outWords, int32_t outWordCount, void* outBuffer,
                   int64_t outCapacity);

// Внутренние помощники.
void* resolveSymbol(ModEntry& mod, const std::string& symbol);
int32_t ensureSelf(ModEntry& mod, const MetaType& type, void** out);
// Экземпляр `mount` по алиасу: wm$<pkg>$<Mod>$wm_mount$<alias>. nullptr — нет.
void* mountInstance(ModEntry& mod, const std::string& alias);
// Создать экземпляры для нулевых ссылочных полей (class/event) — используется и
// для собственных экземпляров, и для полученных из mount.
void initializeReferenceFields(ModEntry& mod, const MetaType& type, void* instance, int depth);
// Новый экземпляр типа (не из кеша self): свой буфер + wm_new + его ссылочные поля.
void* createInstance(ModEntry& mod, const MetaType& type, int depth = 0);
ModEntry* findModByPackage(const std::string& package);
ModEntry* findModBySymbol(const std::string& symbol);
// Тип по полному имени: сначала в загруженных модах, затем в разрешённых зависимостях.
const MetaType* findTypeAnywhere(const std::string& fqn);
// Мод, через который можно создать экземпляр типа: тот, в чьих метаданных или
// метаданных зависимостей этот тип есть (dlsym ищет wm_new и в зависимостях).
ModEntry* modOwningType(const MetaType& type);

// Вызов без self/буфера (wm_init, wm_unload).
int32_t callPlain(void* fn);

// Реализовано в abi/call.cpp.
struct CallPlan;
int32_t invokePlanned(void* fn, const CallPlan& plan, const std::uint64_t* words,
                      std::size_t wordCount, std::uint64_t outValue[2]);

}  // namespace wml
