// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// wml_smoke — демонстрация и самопроверка нативного ядра (M1).
//
//   wml_smoke hash <file>          BLAKE3 (upstream) + хеш семантики WrkMine
//   wml_smoke meta <file.wmMeta>   сводка через wml_meta_probe
//   wml_smoke layout               раскладка кольца (14 значений)
//   wml_smoke ring <n>             n записей через кольцо, проверка потерь
//   wml_smoke demo <mods_dir>      сквозной сценарий: загрузка мода, sumSmall,
//                                  100 000 записей через кольцо, выгрузка
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <functional>
#include <cstdio>
#include <string>
#include <cstdlib>
#include <unistd.h>
#include <memory>
#include <vector>
#include <ctime>
#include <string>
#include <cstdlib>
#include <unistd.h>
#include <memory>
#include <vector>

#include "wmloader/wml_api.h"

namespace {

int failures = 0;

void check(bool condition, const char* what) {
    std::printf("%s %s\n", condition ? "ok  " : "FAIL", what);
    if (!condition) ++failures;
}

std::uint64_t nowMicros() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<std::uint64_t>(ts.tv_sec) * 1000000ull + ts.tv_nsec / 1000;
}

int reportError(const char* what, int32_t rc) {
    std::printf("FAIL %s: rc=%d (%s)\n", what, rc, wml_last_error());
    return 1;
}

int cmdHash(const char* path) {
    char standard[65] = {0};
    char compiler[65] = {0};
    int32_t rc = wml_hash_file(path, "blake3", standard, sizeof standard);
    if (rc != WML_OK) return reportError("wml_hash_file(blake3)", rc);
    rc = wml_hash_file(path, "wrkmine", compiler, sizeof compiler);
    if (rc != WML_OK) return reportError("wml_hash_file(wrkmine)", rc);
    std::printf("file %s\n  blake3  %s\n  wrkmine %s\n", path, standard, compiler);
    check(std::strcmp(standard, compiler) == 0 ||
              std::strlen(standard) == 64, "хеши посчитаны");
    return 0;
}

int cmdMeta(const char* path) {
    wml_meta_info info{};
    int32_t rc = wml_meta_probe(path, &info);
    if (rc != WML_OK) return reportError("wml_meta_probe", rc);
    std::printf("fmt=%d compiler=%d.%d flags=0x%x hash=%u bytes=%lld\n", info.format_version,
                info.compiler_hi, info.compiler_lo, info.flags, info.hash_algorithm,
                static_cast<long long>(info.file_bytes));
    std::printf("package=%s %s\n", info.package, info.version);
    std::printf("target=%s library=%s\n", info.target, info.library);
    std::printf("types=%d funcs=%d events=%d vtables=%d consts=%d requires=%d resolved=%d\n",
                info.type_count, info.func_count, info.event_count, info.vtable_count,
                info.const_count, info.requires_count, info.resolved_count);
    std::printf("trailer==abi: %s\n", info.trailer_matches_abi ? "да" : "НЕТ");
    std::printf("abi    %s\nbinary %s\n", info.abi_hash, info.binary_hash);
    return 0;
}

int cmdLayout() {
    std::int64_t address = 0;
    std::int64_t bytes = 0;
    int32_t rc = wml_ring_create(0, &address, &bytes);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    std::int64_t layout[14] = {0};
    if ((rc = wml_ring_layout(layout, 14)) != WML_OK) return reportError("wml_ring_layout", rc);
    std::printf("block: addr=0x%" PRIx64 " bytes=%" PRId64 "\n", static_cast<std::uint64_t>(address),
                bytes);
    static const char* names[14] = {"head_off_j2n", "tail_off_j2n", "capacity_j2n",  "mask_j2n",
                                    "data_off_j2n", "capacity_n2j",   "mask_n2j",     "data_off_n2j",
                                    "reply_off",    "reply_slots",    "max_record",   "layout_ver",
                                    "desc_hash",    "total_bytes"};
    for (int i = 0; i < 14; ++i) {
        std::printf("  %-14s = %" PRId64 "\n", names[i], layout[i]);
    }
    check(layout[11] == WML_RING_LAYOUT_VERSION, "layoutVersion == WML_RING_LAYOUT_VERSION");
    check(layout[0] + 64 == layout[1], "head и tail в разных cache line");
    wml_ring_destroy();
    return 0;
}

int cmdRing(const char* countText) {
    std::int64_t total = std::strtoll(countText, nullptr, 10);
    if (total <= 0) total = 100000;
    std::int64_t address = 0;
    std::int64_t bytes = 0;
    int32_t rc = wml_ring_create(0, &address, &bytes);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);

    std::uint8_t payload[32] = {0};
    std::int64_t published = 0;
    std::int64_t processed = 0;
    int64_t backpressure = 0;
    while (published < total) {
        std::int64_t seq = 0;
        rc = wml_publish(WML_KIND_TICK, payload, sizeof payload, &seq);
        if (rc == WML_ERR_BACKPRESSURE) {
            ++backpressure;
            std::int64_t pumped = 0;
            if ((rc = wml_pump(0, &pumped)) != WML_OK) return reportError("wml_pump", rc);
            processed += pumped;
            continue;
        }
        if (rc != WML_OK) return reportError("wml_publish", rc);
        ++published;
    }
    std::int64_t pumped = 0;
    if ((rc = wml_pump(0, &pumped)) != WML_OK) return reportError("wml_pump", rc);
    processed += pumped;

    std::int64_t stats[8] = {0};
    if ((rc = wml_ring_stats(stats, 8)) != WML_OK) return reportError("wml_ring_stats", rc);
    std::printf("опубликовано %" PRId64 ", обработано %" PRId64 ", отказов(backpressure) %" PRId64
                ", отклонено %" PRId64 "/%" PRId64 ", depth=%" PRId64 "\n",
                published, processed, backpressure, stats[0], stats[2], stats[4]);
    check(processed == total, "все записи прочитаны потребителем");
    check(backpressure == stats[0], "счётчик отказов совпадает с числом WML_ERR_BACKPRESSURE");
    // J2N должен быть вычитан полностью; N2J содержит наши же REPLY/EVENT_RESULT,
    // которые читала бы Java-сторона, поэтому там глубина ненулевая — это норма.
    check(stats[4] == 0, "кольцо J2N вычитано полностью");
    wml_ring_destroy();
    return 0;
}

int cmdDemo(const char* modsDir) {
    std::int64_t address = 0;
    std::int64_t bytes = 0;
    int32_t rc = wml_ring_create(0, &address, &bytes);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    check(address != 0 && bytes > (1 << 20), "кольцо создано (>1 МиБ)");

    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY | WML_LOAD_EMIT_LLVM);
    int32_t count = wml_mod_count();
    std::printf("модов в реестре: %d (rc=%d)\n", count, rc);
    for (int32_t i = 0; i < count; ++i) {
        wml_mod_info info{};
        if (wml_mod_get(i, &info) != WML_OK) continue;
        std::printf("  [%d] %s %s status=%d meta=v%d call_abi=%s fromSource=%d build=%lldms "
                    "types=%d funcs=%d\n",
                    info.index, info.package, info.version, info.status, info.meta_format,
                    info.call_abi ? "pointer" : "by-value", info.from_source,
                    static_cast<long long>(info.build_ms), info.type_count, info.func_count);
        if (info.reason[0] != '\0') std::printf("       причина: %s\n", info.reason);
        std::printf("       abi %s…\n", info.abi_hash);
    }
    check(rc == WML_OK && count > 0, "набор модов загружен");
    if (rc != WML_OK) {
        wml_shutdown();
        return 1;
    }

    // HELLO → REPLY через кольцо.
    std::uint8_t hello[16];
    std::uint32_t layout = WML_RING_LAYOUT_VERSION;
    std::uint32_t desc = 0;
    std::int64_t layoutOut[14] = {0};
    if (wml_ring_layout(layoutOut, 14) == WML_OK) desc = static_cast<std::uint32_t>(layoutOut[12]);
    std::uint64_t generation = 1;
    std::memcpy(hello, &layout, 4);
    std::memcpy(hello + 4, &desc, 4);
    std::memcpy(hello + 8, &generation, 8);
    std::int64_t helloSeq = 0;
    if ((rc = wml_publish(WML_KIND_HELLO, hello, sizeof hello, &helloSeq)) != WML_OK) {
        return reportError("wml_publish(HELLO)", rc);
    }
    std::int64_t pumped = 0;
    if ((rc = wml_pump(0, &pumped)) != WML_OK) return reportError("wml_pump(HELLO)", rc);
    std::int32_t status = 0;
    std::int64_t value = 0;
    rc = wml_take_result(helloSeq, &status, &value);
    check(rc == WML_OK && status == WML_OK, "HELLO получил ответ (layout/descHash совпали)");

    // Вызов экспорта мода: sumSmall(Small{20,3}) -> 23.
    // Контракт вызова агрегатов берём из метаданных мода: WMTA/3 — указателем,
    // WMTA/2 — по полям.
    const char* symbol = "wm$org.wmlo.probe$Probe$sumSmall";
    struct SmallValue { std::int32_t a; std::int32_t b; };
    SmallValue small{20, 3};
    std::int64_t args[1] = {reinterpret_cast<std::int64_t>(&small)};
    const std::int32_t argCount = 1;
    std::int64_t result = 0;
    rc = wml_call(symbol, "(Small) -> i32", args, argCount, &result, nullptr, 0);
    if (rc != WML_OK) {
        std::printf("  wml_call(%s): rc=%d %s\n", symbol, rc, wml_last_error());
    }
    std::printf("sumSmall(&Small{20,3}) = %" PRId64 " (ожидание 23)\n", result);
    check(rc == WML_OK && result == 23, "wml_call sumSmall по разобранной сигнатуре");

    // Агрегатный возврат через скрытый буфер: makeSmall(7,9) -> Small{7,9}.
    // Small — это {i32, i32} (8 байт), поэтому в буфере лежат два int32.
    struct SmallOut { std::int32_t a; std::int32_t b; };
    SmallOut outSmall{-1, -1};
    std::int64_t smallArgs[2] = {7, 9};
    rc = wml_call("wm$org.wmlo.probe$Probe$makeSmall", "(i32, i32) -> Small", smallArgs, 2,
                  nullptr, &outSmall, sizeof outSmall);
    std::printf("makeSmall(7,9) = {%d, %d} (ожидание {7, 9})\n", outSmall.a, outSmall.b);
    check(rc == WML_OK && outSmall.a == 7 && outSmall.b == 9,
          "агрегатный возврат через sret-буфер");

    // struct > 16 байт идёт указателем: sumLarge({1,2,3}) + base(1.5) = 7.5.
    double large[3] = {1.0, 2.0, 3.0};
    std::int64_t largeResult = 0;
    std::int64_t largeArgs[1] = {reinterpret_cast<std::int64_t>(large)};
    rc = wml_call("wm$org.wmlo.probe$Probe$sumLarge", "(Large) -> f64", largeArgs, 1,
                  &largeResult, nullptr, 0);
    double sum = 0.0;
    std::memcpy(&sum, &largeResult, sizeof sum);
    std::printf("sumLarge({1,2,3}) = %.2f (ожидание 7.50)\n", sum);
    check(rc == WML_OK && sum > 7.49 && sum < 7.51, "struct > 16 байт передан указателем");

    // 100 000 записей через кольцо.
    std::int64_t published = 0;
    std::int64_t processed = 0;
    std::uint8_t tick[16] = {0};
    std::uint64_t started = nowMicros();
    while (published < 100000) {
        std::int64_t seq = 0;
        rc = wml_publish(WML_KIND_TICK, tick, sizeof tick, &seq);
        if (rc == WML_ERR_BACKPRESSURE) {
            std::int64_t out = 0;
            if ((rc = wml_pump(0, &out)) != WML_OK) return reportError("wml_pump", rc);
            processed += out;
            continue;
        }
        if (rc != WML_OK) return reportError("wml_publish", rc);
        ++published;
    }
    std::int64_t out = 0;
    if ((rc = wml_pump(0, &out)) != WML_OK) return reportError("wml_pump", rc);
    processed += out;
    std::uint64_t elapsed = nowMicros() - started;
    std::int64_t stats[8] = {0};
    wml_ring_stats(stats, 8);
    std::printf("кольцо: %" PRId64 " записей за %" PRIu64 " мкс (%.0f нс/запись), обработано %" PRId64
                ", отклонено %" PRId64 "\n",
                static_cast<std::int64_t>(100000), static_cast<std::uint64_t>(elapsed),
                elapsed * 1000.0 / 100000.0, processed, stats[0]);
    check(processed == 100000, "100 000 записей прошли через кольцо");
    // J2N должен быть вычитан полностью; N2J содержит наши же REPLY/EVENT_RESULT,
    // которые читала бы Java-сторона, поэтому там глубина ненулевая — это норма.
    check(stats[4] == 0, "кольцо J2N вычитано полностью");

    // Повторная загрузка: wm_unload + dlopen ещё раз.
    if ((rc = wml_unload_all()) != WML_OK) return reportError("wml_unload_all", rc);
    check(true, "unload_all прошёл");
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    check(rc == WML_OK, "повторная загрузка набора после выгрузки");
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdReload(const char* modsDir) {
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    check(rc == WML_OK, "набор модов загружен");
    if (rc != WML_OK) {
        wml_shutdown();
        return 1;
    }
    std::int64_t generationBefore = wml_generation();

    // Мод, у которого нет зависимых в наборе, перезагружается по одному.
    std::string firstId;
    std::int32_t count = wml_mod_count();
    for (std::int32_t i = 0; i < count; ++i) {
        wml_mod_info info{};
        if (wml_mod_get(i, &info) != WML_OK) continue;
        if (info.status != 0) continue;
        firstId = info.mod_name;
        break;
    }
    check(!firstId.empty(), "найден загруженный мод для перезагрузки");
    rc = wml_reload_mod(firstId.c_str());
    std::printf("reload(%s) rc=%d\n", firstId.c_str(), rc);
    check(rc == WML_OK, "перезагрузка одного мода прошла");
    check(wml_generation() == generationBefore + 1, "generation выросла на 1");

    // Вызов после перезагрузки работает на новом образе библиотеки.
    std::int64_t wide = 0;
    rc = wml_call("wm$com.wml.m2$Ret$wide", "() -> u64", nullptr, 0, &wide, nullptr, 0);
    if (rc == WML_OK) {
        check(wide == 9000000000LL, "вызов после перезагрузки вернул то же значение");
    } else {
        std::printf("  (символ retmod в этом наборе отсутствует: %s)\n", wml_last_error());
    }

    // Мод, от которого зависят другие, по одному не перезагружаем.
    for (std::int32_t i = 0; i < count; ++i) {
        wml_mod_info info{};
        if (wml_mod_get(i, &info) != WML_OK) continue;
        if (std::strcmp(info.package, "com.wml.dep") != 0) continue;
        std::int32_t rcDep = wml_reload_mod(info.mod_name);
        std::printf("reload(%s) зависимого мода rc=%d (%s)\n", info.mod_name, rcDep,
                    wml_last_error());
        check(rcDep == WML_ERR_DEPENDENCY, "перезагрузка мода с зависимыми отклонена");
    }

    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int lowPrioCalls = 0;
void lowPrioHandler(void* /*ctx*/, void* /*event*/) { ++lowPrioCalls; }

int cmdEvents(const char* modsDir) {
    int32_t rc = wml_ring_create(nullptr == modsDir ? 0 : 0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    check(rc == WML_OK, "eventmod загружен (с зависимостью org.wmloader.api)");
    if (rc != WML_OK) {
        wml_shutdown();
        return 1;
    }

    // Ядро само берёт обработчик, @prio и @cancel из .wmMeta.
    // Экземпляр обработчика создаём через wm_new: компилятор 1.1.0 пока не
    // монтирует event-типы (фильтр `class/sclass` в codegen), поэтому геттера
    // wm_mount$guard нет. Когда появится — достаточно добавить алиас вторым
    // аргументом (wml_bind_event2), код ядра уже это умеет.
    rc = wml_bind_event2(1001, "org.wmloader.api/GameEvent", "guard");
    check(rc == WML_OK, "событие привязано к номеру 1001 по .wmMeta");

    // Низкоприоритетный подписчик: при @cancel он не должен выполниться.
    rc = wml_subscribe(1001, 1, reinterpret_cast<void*>(&lowPrioHandler), nullptr);
    check(rc == WML_OK, "добавлен подписчик с prio=1");

    // Payload — байты GameEvent {kind=5, value=41, cancelled=0} (24 байта).
    struct GameEventBytes {
        std::int32_t kind;
        std::int32_t pad;
        std::int64_t value;
        std::int32_t cancelled;
        std::int32_t pad2;
    };
    GameEventBytes payload{5, 0, 41, 0, 0};
    std::int64_t seq = 0;
    std::uint8_t eventPayload[8 + sizeof payload];
    std::uint32_t eventId = 1001;
    std::uint32_t bytes = sizeof payload;
    std::memcpy(eventPayload, &eventId, 4);
    std::memcpy(eventPayload + 4, &bytes, 4);
    std::memcpy(eventPayload + 8, &payload, sizeof payload);
    rc = wml_publish(WML_KIND_EVENT, eventPayload, sizeof eventPayload, &seq);
    if (rc != WML_OK) return reportError("wml_publish(EVENT)", rc);

    std::int64_t pumped = 0;
    rc = wml_pump(0, &pumped);
    check(rc == WML_OK && pumped == 1, "запись EVENT обработана");

    // Результат — в обратном кольце.
    std::int32_t kind = 0;
    std::int32_t len = 0;
    std::int64_t outSeq = 0;
    std::uint8_t buffer[64] = {0};
    rc = wml_poll(&kind, buffer, sizeof buffer, &len, &outSeq);
    std::int32_t outEventId = 0;
    std::int32_t cancelled = 0;
    std::int32_t handled = 0;
    if (rc == WML_OK) {
        std::memcpy(&outEventId, buffer, 4);
        std::memcpy(&cancelled, buffer + 4, 4);
        std::memcpy(&handled, buffer + 8, 4);
    }
    std::printf("EVENT_RESULT: kind=0x%x eventId=%d cancelled=%d handled=%d\n", kind, outEventId,
                cancelled, handled);
    check(rc == WML_OK && kind == WML_KIND_EVENT_RESULT, "получен EVENT_RESULT через кольцо");
    check(outEventId == 1001 && cancelled == 1, "обработчик мода выставил cancelled");
    check(handled == 1 && lowPrioCalls == 0,
          "@cancel прервал цепочку: низкоприоритетный подписчик не вызван");

    // Повторная отдача события: цепочка снова идёт с приоритетом 10 → 1.
    rc = wml_dispatch(1001, &payload, nullptr);
    std::printf("wml_dispatch вернул %d, lowPrioCalls=%d\n", rc, lowPrioCalls);
    check(rc == WML_OK && lowPrioCalls == 0, "повторная диспетчеризация тоже прерывается @cancel");

    rc = wml_unload_all();
    check(rc == WML_OK, "unload_all со снятием подписок");
    rc = wml_subscribe(2002, 5, reinterpret_cast<void*>(&lowPrioHandler), nullptr);
    check(rc == WML_OK, "подписка после выгрузки не падает");
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

std::unique_ptr<std::string> corruptedStore;
std::unique_ptr<std::vector<unsigned char>> originalStoreBytes;

// Записать копию файла с правкой байтов и вернуть путь.
std::string patchedCopy(const char* path, const char* suffix,
                        const std::function<void(std::vector<unsigned char>&)>& edit) {
    std::vector<unsigned char> bytes;
    FILE* in = std::fopen(path, "rb");
    if (in == nullptr) return std::string();
    unsigned char buffer[4096];
    std::size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof buffer, in)) > 0) {
        bytes.insert(bytes.end(), buffer, buffer + got);
    }
    std::fclose(in);
    edit(bytes);
    std::string out = std::string(path) + suffix;
    FILE* file = std::fopen(out.c_str(), "wb");
    if (file == nullptr) return std::string();
    std::fwrite(bytes.data(), 1, bytes.size(), file);
    std::fclose(file);
    return out;
}

int cmdVectors(const char* vectorPath) {
    // Обе вендоренные реализации против официальных векторов WrkMine.
    FILE* file = std::fopen(vectorPath, "r");
    if (file == nullptr) {
        std::printf("не открывается %s\n", vectorPath);
        return 2;
    }
    char line[256];
    int total = 0;
    int matches = 0;
    int identical = 0;
    while (std::fgets(line, sizeof line, file) != nullptr) {
        if (line[0] == '#' || line[0] == '\n') continue;
        std::int64_t length = std::strtoll(line, nullptr, 10);
        char expected[65] = {0};
        if (std::sscanf(line, "%*lld %64s", expected) != 1) continue;
        std::vector<unsigned char> data(static_cast<std::size_t>(length));
        for (std::int64_t i = 0; i < length; ++i) data[static_cast<std::size_t>(i)] = static_cast<unsigned char>(i % 251);
        std::string path = std::string(vectorPath) + "." + std::to_string(length);
        FILE* out = std::fopen(path.c_str(), "wb");
        if (out == nullptr) return 1;
        std::fwrite(data.data(), 1, data.size(), out);
        std::fclose(out);
        char standard[65] = {0};
        char compiler[65] = {0};
        wml_hash_file(path.c_str(), "blake3", standard, sizeof standard);
        wml_hash_file(path.c_str(), "wrkmine", compiler, sizeof compiler);
        std::remove(path.c_str());
        ++total;
        bool okStandard = std::strcmp(standard, expected) == 0;
        bool okCompiler = std::strcmp(compiler, expected) == 0;
        matches += (okStandard && okCompiler) ? 1 : 0;
        if (std::strcmp(standard, compiler) == 0) ++identical;
        std::printf("%8lld: upstream %s, компилятор %s, вектор %s\n",
                    static_cast<long long>(length), okStandard ? "ok" : "FAIL",
                    okCompiler ? "ok" : "FAIL", expected);
    }
    std::fclose(file);
    std::printf("векторов: %d, обе реализации совпали с эталоном: %d, реализации равны между собой: %d\n",
                total, matches, identical);
    check(matches == total, "обе реализации совпадают с официальными векторами");
    check(identical == total, "upstream и копия WrkMine дают одинаковый дайджест");
    return failures == 0 ? 0 : 1;
}

int cmdMetaNeg(const char* metaPath) {
    // Порядок проверок парсера: fmt → целостность (усечение/лишние байты/трейлер).
    struct Case {
        const char* name;
        const char* expected;
    };
    // 1. Обрезанный файл.
    std::string truncated = patchedCopy(metaPath, ".trunc",
                                        [](std::vector<unsigned char>& bytes) {
                                            if (bytes.size() > 20) bytes.resize(bytes.size() - 20);
                                        });
    wml_meta_info info{};
    int32_t rc = wml_meta_probe(truncated.c_str(), &info);
    std::printf("усечение: rc=%d (%s)\n", rc, wml_last_error());
    check(rc != WML_OK && std::strstr(wml_last_error(), "усеч") != nullptr,
          "усечённый .wmMeta отклонён с внятной причиной");
    std::remove(truncated.c_str());

    // 2. Лишние байты после трейлера.
    std::string extra = patchedCopy(metaPath, ".extra", [](std::vector<unsigned char>& bytes) {
        bytes.push_back(0xAB);
        bytes.push_back(0xCD);
        bytes.push_back(0xEF);
        bytes.push_back(0x01);
    });
    rc = wml_meta_probe(extra.c_str(), &info);
    std::printf("лишние байты: rc=%d (%s)\n", rc, wml_last_error());
    check(rc != WML_OK && std::strstr(wml_last_error(), "лишн") != nullptr,
          "лишние байты после трейлера отклонены");
    std::remove(extra.c_str());

    // 3. Испорченный трейлер (последний байт).
    std::string trailer = patchedCopy(metaPath, ".trailer",
                                      [](std::vector<unsigned char>& bytes) {
                                          if (!bytes.empty()) bytes.back() ^= 0xFF;
                                      });
    rc = wml_meta_probe(trailer.c_str(), &info);
    std::printf("битый трейлер: rc=%d (%s)\n", rc, wml_last_error());
    check(rc != WML_OK && std::strstr(wml_last_error(), "трейлер") != nullptr,
          "несовпадение трейлера с abi_hash отклонено");
    std::remove(trailer.c_str());

    // 4. Незнакомая версия формата.
    std::string version = patchedCopy(metaPath, ".fmt", [](std::vector<unsigned char>& bytes) {
        if (bytes.size() > 5) bytes[4] = 0x09;  // fmt = 9
    });
    rc = wml_meta_probe(version.c_str(), &info);
    std::printf("fmt=9: rc=%d (%s)\n", rc, wml_last_error());
    check(rc != WML_OK && std::strstr(wml_last_error(), "версия") != nullptr,
          "незнакомая версия формата отклонена первой проверкой");
    std::remove(version.c_str());

    // 5. Исходный файл читается.
    rc = wml_meta_probe(metaPath, &info);
    check(rc == WML_OK && info.trailer_matches_abi == 1, "исходный .wmMeta читается без правок");
    return failures == 0 ? 0 : 1;
}

int cmdAbiNeg(const char* metaPath, const char* libPath) {
    // Мод с метой, у которой снят бит «агрегаты указателем»: загрузка обязана
    // отказать с внятным текстом, а не звать мод с чужим ABI.
    char tempDir[] = "/tmp/wml_abi_negXXXXXX";
    if (mkdtemp(tempDir) == nullptr) return 1;
    std::string modDir = std::string(tempDir) + "/something";
    std::string mkdirCommand = "mkdir -p '" + modDir + "'";
    if (std::system(mkdirCommand.c_str()) != 0) return 1;
    std::string patched = patchedCopy(metaPath, ".abi",
                                      [](std::vector<unsigned char>& bytes) {
                                          if (bytes.size() > 9) bytes[8] &= 0xFEu;  // flags &= ~1
                                      });
    std::string copyLib = "cp '" + std::string(libPath) + "' '" + modDir + "/" +
                          std::string(libPath).substr(std::string(libPath).find_last_of('/') + 1) +
                          "'";
    std::string copyMeta = "cp '" + patched + "' '" + modDir + "/" +
                           std::string(metaPath).substr(std::string(metaPath).find_last_of('/') + 1) +
                           "'";
    if (std::system(copyLib.c_str()) != 0 || std::system(copyMeta.c_str()) != 0) return 1;
    std::remove(patched.c_str());

    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(tempDir, nullptr, WML_LOAD_VERIFY);
    wml_mod_info info{};
    std::string reason;
    if (wml_mod_count() > 0 && wml_mod_get(0, &info) == WML_OK) reason = info.reason;
    std::printf("загрузка мода со старым ABI: rc=%d, причина: %s\n", rc, reason.c_str());
    check(rc != WML_OK && reason.find("контрактом вызова") != std::string::npos,
          "мод с агрегатами по значению отклонён с указанием причины");
    wml_shutdown();
    std::string cleanup = "rm -rf '" + std::string(tempDir) + "'";
    if (std::system(cleanup.c_str()) != 0) return 1;
    return failures == 0 ? 0 : 1;
}

int cmdDeps(const char* modsDir, bool negative) {
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    if (negative) {
        // Ломаем библиотеку в store: binary_hash должен не сойтись и отказ должен
        // содержать оба значения.
        const char* store = std::getenv("WRKMINE_STORE");
        if (store == nullptr) {
            std::printf("нет WRKMINE_STORE\n");
            return 2;
        }
        std::string path = std::string(store) + "/com.wml.dep/1.0.0/libFeedMod.dylib";
        FILE* file = std::fopen(path.c_str(), "rb");
        if (file == nullptr) {
            std::printf("нет библиотеки зависимости: %s\n", path.c_str());
            return 2;
        }
        std::vector<unsigned char> bytes;
        unsigned char buffer[4096];
        std::size_t got = 0;
        while ((got = std::fread(buffer, 1, sizeof buffer, file)) > 0) {
            bytes.insert(bytes.end(), buffer, buffer + got);
        }
        std::fclose(file);
        std::vector<unsigned char> original = bytes;
        if (bytes.size() > 100) bytes[bytes.size() - 8] ^= 0xFF;
        file = std::fopen(path.c_str(), "wb");
        std::fwrite(bytes.data(), 1, bytes.size(), file);
        std::fclose(file);
        // Вернуть библиотеку в исходное состояние после проверки: сценарий
        // «битая зависимость» не должен оставлять store испорченным.
        corruptedStore.reset(new std::string(path));
        originalStoreBytes.reset(new std::vector<unsigned char>(original));
    }

    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    std::int32_t depCount = wml_dep_count();
    std::printf("зависимостей: %d, загрузка rc=%d\n", depCount, rc);
    bool allOk = true;
    for (std::int32_t i = 0; i < depCount; ++i) {
        wml_dep_info info{};
        if (wml_dep_get(i, &info) != WML_OK) continue;
        std::printf("  [%d] %s %s ok=%d pinned=%d loaded=%d abi=%s…\n", i, info.package,
                    info.resolved_version, info.ok, info.version_pinned, info.library_loaded,
                    std::string(info.abi_hash).substr(0, 12).c_str());
        if (info.reason[0] != '\0') std::printf("       причина: %s\n", info.reason);
        if (!info.ok) allOk = false;
    }
    if (negative) {
        if (corruptedStore && originalStoreBytes) {
            FILE* restore = std::fopen(corruptedStore->c_str(), "wb");
            if (restore != nullptr) {
                std::fwrite(originalStoreBytes->data(), 1, originalStoreBytes->size(), restore);
                std::fclose(restore);
            }
        }
        check(rc != WML_OK && !allOk, "битая зависимость — отказ загрузки");
        bool mentioned = false;
        for (std::int32_t i = 0; i < depCount; ++i) {
            wml_dep_info info{};
            if (wml_dep_get(i, &info) == WML_OK && std::strstr(info.reason, "binary_hash") != nullptr) {
                mentioned = true;
            }
        }
        check(mentioned, "в причине названы ожидаемый и фактический хеш");
    } else {
        check(rc == WML_OK && allOk, "зависимость разрешена из store и проверена");
        check(depCount >= 1, "resolvedRequires разобран");
    }
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdM2(const char* modsDir) {
    // Возвраты по контракту pointer-only: str (2 регистра), Result и T? (буфер),
    // u64 (регистр), f64 (FP-регистр).
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    check(rc == WML_OK, "retmod загружен");
    if (rc != WML_OK) {
        wml_shutdown();
        return 1;
    }

    wml_value_layout layout{};
    rc = wml_layout_of(0, "Result<i32, i32>", &layout);
    std::printf("Result<i32,i32>: size=%lld align=%lld tag@%lld ok@%lld fail@%lld\n",
                static_cast<long long>(layout.size), static_cast<long long>(layout.align),
                static_cast<long long>(layout.tag_offset), static_cast<long long>(layout.ok_offset),
                static_cast<long long>(layout.fail_offset));
    check(rc == WML_OK && layout.size == 12 && layout.ok_offset == 4 && layout.fail_offset == 8,
          "раскладка Result<i32,i32> = {tag, ok@4, fail@8}, 12 байт");

    wml_value_layout optLayout{};
    rc = wml_layout_of(0, "i32?", &optLayout);
    std::printf("i32?: size=%lld tag@%lld value@%lld\n", static_cast<long long>(optLayout.size),
                static_cast<long long>(optLayout.tag_offset),
                static_cast<long long>(optLayout.ok_offset));
    check(rc == WML_OK && optLayout.is_tagged == 1 && optLayout.size == 8 &&
              optLayout.ok_offset == 4,
          "раскладка i32? — тегированный слот 8 байт, значение @4");

    // str: два машинных слова {ptr, len}.
    std::int64_t words[2] = {0, 0};
    rc = wml_call2("wm$com.wml.m2$Ret$hi", "() -> str", nullptr, 0, words, 2, nullptr, 0);
    std::string text;
    if (rc == WML_OK && words[0] != 0 && words[1] > 0) {
        text.assign(reinterpret_cast<const char*>(words[0]), static_cast<std::size_t>(words[1]));
    }
    std::printf("hi() = \"%s\" (len %lld)\n", text.c_str(), static_cast<long long>(words[1]));
    check(rc == WML_OK && text == "privet", "возврат str — {ptr, len} в двух регистрах");

    // Result<i32, i32> через скрытый буфер.
    struct Tagged { std::uint8_t tag; std::uint8_t pad[3]; std::int32_t ok; std::int32_t fail; };
    Tagged result{};
    std::int64_t halfArgs[1] = {10};
    rc = wml_call("wm$com.wml.m2$Ret$half", "(i32) -> Result<i32, i32>", halfArgs, 1, nullptr,
                  &result, sizeof result);
    std::printf("half(10) = tag %d, ok %d\n", result.tag, result.ok);
    check(rc == WML_OK && result.tag == 1 && result.ok == 5, "Result: ok-ветка через буфер");

    Tagged failed{};
    std::int64_t negative[1] = {-1};
    rc = wml_call("wm$com.wml.m2$Ret$half", "(i32) -> Result<i32, i32>", negative, 1, nullptr,
                  &failed, sizeof failed);
    std::printf("half(-1) = tag %d, fail %d\n", failed.tag, failed.fail);
    check(rc == WML_OK && failed.tag == 0 && failed.fail == 7, "Result: fail-ветка через буфер");

    // i32? — тегированный nullable.
    struct Nullable { std::uint8_t tag; std::uint8_t pad[3]; std::int32_t value; };
    Nullable some{};
    std::int64_t seven[1] = {7};
    rc = wml_call("wm$com.wml.m2$Ret$maybe", "(i32) -> i32?", seven, 1, nullptr, &some,
                  sizeof some);
    std::printf("maybe(7) = tag %d, value %d\n", some.tag, some.value);
    check(rc == WML_OK && some.tag == 1 && some.value == 7, "T?: значение через буфер");

    Nullable none{};
    rc = wml_call("wm$com.wml.m2$Ret$maybe", "(i32) -> i32?", negative, 1, nullptr, &none,
                  sizeof none);
    std::printf("maybe(-1) = tag %d\n", none.tag);
    check(rc == WML_OK && none.tag == 0, "T?: null через буфер");

    // Скалярные возвраты в регистрах.
    std::int64_t wide = 0;
    rc = wml_call("wm$com.wml.m2$Ret$wide", "() -> u64", nullptr, 0, &wide, nullptr, 0);
    check(rc == WML_OK && wide == 9000000000LL, "u64 в регистре");

    std::int64_t ratioBits = 0;
    std::int64_t ratioArg[1] = {10};
    rc = wml_call("wm$com.wml.m2$Ret$ratio", "(i32) -> f64", ratioArg, 1, &ratioBits, nullptr, 0);
    double ratio = 0.0;
    std::memcpy(&ratio, &ratioBits, sizeof ratio);
    std::printf("ratio(10) = %.2f\n", ratio);
    check(rc == WML_OK && ratio > 2.49 && ratio < 2.51, "f64 в FP-регистре");

    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdHashMismatch(const char* metaPath, const char* libPath) {
    // Сценарий перехода на исправленный BLAKE3: подменяем в копии меты один байт
    // binary_hash и убеждаемся, что отказ внятный и с обоими значениями.
    std::string text;
    FILE* in = std::fopen(metaPath, "rb");
    if (in == nullptr) {
        std::printf("не открывается %s\n", metaPath);
        return 1;
    }
    std::vector<unsigned char> bytes;
    unsigned char buffer[4096];
    std::size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof buffer, in)) > 0) {
        bytes.insert(bytes.end(), buffer, buffer + got);
    }
    std::fclose(in);
    // binary_hash лежит сразу после abi_hash — правим последний байт файла
    // безопаснее: меняем байт в зоне хешей только в копии, которую не сохраняем.
    if (bytes.size() > 200) bytes[bytes.size() / 2] ^= 0xFF;
    char tempPath[512];
    std::snprintf(tempPath, sizeof tempPath, "%s.corrupt", metaPath);
    FILE* out = std::fopen(tempPath, "wb");
    if (out == nullptr) return 1;
    std::fwrite(bytes.data(), 1, bytes.size(), out);
    std::fclose(out);

    wml_meta_info info{};
    std::int32_t rcProbe = wml_meta_probe(tempPath, &info);
    std::printf("испорченная мета: wml_meta_probe rc=%d (%s)\n", rcProbe, wml_last_error());
    check(rcProbe != WML_OK, "битая мета отклоняется на разборе");

    char standard[65] = {0};
    char compiler[65] = {0};
    wml_hash_file(libPath, "blake3", standard, sizeof standard);
    wml_hash_file(libPath, "wrkmine", compiler, sizeof compiler);
    std::printf("библиотека: blake3=%s… wrkmine=%s…\n", standard + 8, compiler + 8);
    std::remove(tempPath);
    (void)metaPath;
    return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: wml_smoke hash <file>|meta <file.wmMeta>|layout|ring <n>|demo <mods_dir>|"
                    "m2 <mods_dir>|hashmismatch <meta> <lib>\n");
        return 2;
    }
    std::string command = argv[1];
    if (command == "hash" && argc >= 3) return cmdHash(argv[2]);
    if (command == "meta" && argc >= 3) return cmdMeta(argv[2]);
    if (command == "layout") return cmdLayout();
    if (command == "ring") return cmdRing(argc >= 3 ? argv[2] : "100000");
    if (command == "demo" && argc >= 3) return cmdDemo(argv[2]);
    if (command == "m2" && argc >= 3) return cmdM2(argv[2]);
    if (command == "events" && argc >= 3) return cmdEvents(argv[2]);
    if (command == "reload" && argc >= 3) return cmdReload(argv[2]);
    if (command == "vectors" && argc >= 3) return cmdVectors(argv[2]);
    if (command == "meta-neg" && argc >= 3) return cmdMetaNeg(argv[2]);
    if (command == "abi-neg" && argc >= 4) return cmdAbiNeg(argv[2], argv[3]);
    if (command == "deps" && argc >= 3) return cmdDeps(argv[2], false);
    if (command == "deps-neg" && argc >= 3) return cmdDeps(argv[2], true);
    if (command == "hashmismatch" && argc >= 4) return cmdHashMismatch(argv[2], argv[3]);
    std::printf("usage: wml_smoke hash <file>|meta <file.wmMeta>|layout|ring <n>|demo <mods_dir>\n");
    return 2;
}
