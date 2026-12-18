// SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
// SPDX-License-Identifier: LicenseRef-WmLoader-1.0

// Интеграционный харнесс C-ABI (отчёт WMLO-5, §4.1: T8 — символы, T9 — раскладка агрегатов).
//
// Харнесс грузит собранную библиотеку мода через dlopen и зовёт экспорты напрямую, без
// загрузчика и без Minecraft. Объявления ниже фиксируют ТУ раскладку, которую выдаёт
// wrkmine 0.4.x / LLVM 23 на arm64 (проверено по IR и по машинному коду, §4.3 отчёта):
//
//   агрегат любого размера — указателем на слот значения (как `const T*`): так его видит
//                    C-сторона; скаляры (prim/enum, включая `str` = {ptr,len}) — в регистрах;
//   возврат агрегата — скрытый буфер ПЕРВЫМ параметром, до self, функция возвращает void;
//   self           — параметр сразу после буфера результата (первый, если буфера нет), даже
//                    если метод не читает поля.
//
// Ранее компилятор передавал агрегаты ≤16 байт «по значению», и LLVM раскладывал
// `{i32,i32}` по полю в w1,w2 — такой вызов не совместим с C-ABI (проверено, отчёт §4.3).
// Тест фиксирует текущую раскладку: если wrkmine вернётся к передаче по значению,
// run.sh увидит это по IR и упадёт здесь, а не в игре.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

namespace {

constexpr double kEps = 1e-9;

struct Small {
    std::int32_t a;
    std::int32_t b;
};

struct Triple {
    std::int32_t a;
    std::int32_t b;
    std::int32_t c;
};

struct Pair {
    double x;
    double y;
};

struct Mixed {
    std::int32_t a;
    float b;
};

struct Large {
    double x;
    double y;
    double z;
};

static_assert(sizeof(Small) == 8, "Small: 8 байт");
static_assert(sizeof(Triple) == 12, "Triple: 12 байт");
static_assert(sizeof(Pair) == 16, "Pair: 16 байт");
static_assert(sizeof(Mixed) == 8, "Mixed: 8 байт");
static_assert(sizeof(Large) == 24, "Large: 24 байт");

using CtorFn = void (*)(void*);
using InitFn = void (*)(void);
using SumSmallFn = std::int32_t (*)(void*, const Small*);
using SumLargeFn = double (*)(void*, const Large*);
using MakeSmallFn = void (*)(void*, void*, std::int32_t, std::int32_t);
using MakeLargeFn = void (*)(void*, void*, double, double, double);
using PickFn = double (*)(void*, std::int8_t, const Small*, const Large*);
using AddBaseFn = std::int32_t (*)(void*, const Small*);
using SumPairFn = double (*)(void*, const Pair*);
using SumTripleFn = std::int32_t (*)(void*, const Triple*);
using SumMixedFn = double (*)(void*, const Mixed*);

int failures = 0;

void fail(const std::string& message) {
    std::printf("FAIL %s\n", message.c_str());
    ++failures;
}

void expectInt(const char* name, std::int64_t actual, std::int64_t expected) {
    std::printf("T9 %-28s = %-12lld (ожидалось %lld)\n", name, static_cast<long long>(actual),
                static_cast<long long>(expected));
    if (actual != expected) {
        fail(std::string(name) + ": " + std::to_string(actual) + " != " + std::to_string(expected));
    }
}

void expectDouble(const char* name, double actual, double expected) {
    std::printf("T9 %-28s = %-12.6f (ожидалось %.6f)\n", name, actual, expected);
    if (std::fabs(actual - expected) > kEps) {
        fail(std::string(name) + ": " + std::to_string(actual) + " != " + std::to_string(expected));
    }
}

const char* const kSymbols[] = {
    "wm$org.wmlo.probe$ProbeMod$wm_init",
    "wm$org.wmlo.probe$ProbeMod$wm_unload",
    "wm$org.wmlo.probe$Probe$wm_new",
    "wm$org.wmlo.probe$Probe$sumSmall",
    "wm$org.wmlo.probe$Probe$sumLarge",
    "wm$org.wmlo.probe$Probe$makeSmall",
    "wm$org.wmlo.probe$Probe$makeLarge",
    "wm$org.wmlo.probe$Probe$pick",
    "wm$org.wmlo.probe$Probe$addBase",
    "wm$org.wmlo.probe$Shapes$wm_new",
    "wm$org.wmlo.probe$Shapes$sumPair",
    "wm$org.wmlo.probe$Shapes$sumTriple",
    "wm$org.wmlo.probe$Shapes$sumMixed",
};

// T8: все ожидаемые экспорты на месте.
int checkSymbols(void* handle) {
    for (const char* symbol : kSymbols) {
        void* entry = dlsym(handle, symbol);
        std::printf("T8 %-52s %s\n", symbol, entry != nullptr ? "найден" : "НЕТ");
        if (entry == nullptr) fail(std::string("нет символа ") + symbol);
    }
    return failures == 0 ? 0 : 1;
}

// T9: вызовы по зафиксированной раскладке.
int checkCalls(void* handle) {
    auto probeInit = reinterpret_cast<CtorFn>(dlsym(handle, "wm$org.wmlo.probe$Probe$wm_new"));
    auto shapesInit = reinterpret_cast<CtorFn>(dlsym(handle, "wm$org.wmlo.probe$Shapes$wm_new"));
    auto modInit = reinterpret_cast<InitFn>(dlsym(handle, "wm$org.wmlo.probe$ProbeMod$wm_init"));
    auto modFini = reinterpret_cast<InitFn>(dlsym(handle, "wm$org.wmlo.probe$ProbeMod$wm_unload"));
    auto sumSmall = reinterpret_cast<SumSmallFn>(dlsym(handle, "wm$org.wmlo.probe$Probe$sumSmall"));
    auto sumLarge = reinterpret_cast<SumLargeFn>(dlsym(handle, "wm$org.wmlo.probe$Probe$sumLarge"));
    auto makeSmall = reinterpret_cast<MakeSmallFn>(dlsym(handle, "wm$org.wmlo.probe$Probe$makeSmall"));
    auto makeLarge = reinterpret_cast<MakeLargeFn>(dlsym(handle, "wm$org.wmlo.probe$Probe$makeLarge"));
    auto pick = reinterpret_cast<PickFn>(dlsym(handle, "wm$org.wmlo.probe$Probe$pick"));
    auto addBase = reinterpret_cast<AddBaseFn>(dlsym(handle, "wm$org.wmlo.probe$Probe$addBase"));
    auto sumPair = reinterpret_cast<SumPairFn>(dlsym(handle, "wm$org.wmlo.probe$Shapes$sumPair"));
    auto sumTriple =
        reinterpret_cast<SumTripleFn>(dlsym(handle, "wm$org.wmlo.probe$Shapes$sumTriple"));
    auto sumMixed = reinterpret_cast<SumMixedFn>(dlsym(handle, "wm$org.wmlo.probe$Shapes$sumMixed"));

    if (modInit == nullptr || modFini == nullptr || probeInit == nullptr ||
        shapesInit == nullptr || sumSmall == nullptr || sumLarge == nullptr ||
        makeSmall == nullptr || makeLarge == nullptr || pick == nullptr || addBase == nullptr ||
        sumPair == nullptr || sumTriple == nullptr || sumMixed == nullptr) {
        fail("не все символы найдены для T9 (см. T8)");
        return 1;
    }

    // wm_init/wm_unload из мода: в этой фикстуре побочных эффектов нет, проверяем, что
    // повторный цикл не падает и арена мода переживает обе точки входа.
    modInit();
    modFini();
    modInit();
    std::printf("T9 wm_init/wm_unload          = двойной цикл без падения\n");

    alignas(16) unsigned char probe[64] = {0};
    alignas(16) unsigned char shapes[64] = {0};
    probeInit(probe);
    shapesInit(shapes);

    const Small small{20, 22};
    const Triple triple{1, 2, 3};
    const Large large{1.0, 2.0, 3.0};
    const Pair pair{1.5, 2.5};
    const Mixed mixed{4, 0.5f};

    expectInt("sumSmall({20,22})", sumSmall(probe, &small), 42);
    expectDouble("sumLarge({1,2,3})", sumLarge(probe, &large), 7.5);
    expectInt("addBase({20,22})", addBase(probe, &small), 43);  // 42 + (i32)base(1.5)

    Small smallOut{-1, -1};
    makeSmall(&smallOut, probe, 5, 7);
    expectInt("makeSmall().a", smallOut.a, 5);
    expectInt("makeSmall().b", smallOut.b, 7);

    Large largeOut{};
    makeLarge(&largeOut, probe, 10.0, 20.0, 30.0);
    expectDouble("makeLarge().x", largeOut.x, 10.0);
    expectDouble("makeLarge().y", largeOut.y, 20.0);
    expectDouble("makeLarge().z", largeOut.z, 30.0);

    expectDouble("pick(flag=0,{20,22})", pick(probe, 0, &small, &large), 20.0);
    expectDouble("pick(flag=1,{20,22})", pick(probe, 1, &small, &large), 1.0);

    expectDouble("sumPair({1.5,2.5})", sumPair(shapes, &pair), 4.0);
    expectInt("sumTriple({1,2,3})", sumTriple(shapes, &triple), 6);
    expectDouble("sumMixed({4,0.5})", sumMixed(shapes, &mixed), 4.5);

    return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: abi_probe <check|call> <libMod.dylib>\n");
        return 2;
    }
    const std::string mode = argv[1];
    void* handle = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        std::printf("FAIL dlopen: %s\n", dlerror());
        return 1;
    }
    int rc = 2;
    if (mode == "check") rc = checkSymbols(handle);
    else if (mode == "call") rc = checkCalls(handle);
    else std::printf("usage: abi_probe <check|call> <libMod.dylib>\n");
    dlclose(handle);
    if (mode == "check" || mode == "call") {
        std::printf("abi_probe: %s\n", failures == 0 ? "ok" : "есть расхождения");
    }
    return rc;
}
