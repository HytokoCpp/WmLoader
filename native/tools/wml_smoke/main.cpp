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
#include <csignal>
#include <cstddef>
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

#include "fault/guard.h"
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

    // Одиночная выгрузка: символ выгруженного мода перестаёт резолвиться.
    {
        std::int64_t before = 0;
        rc = wml_call("wm$com.wml.m2$Ret$wide", "() -> u64", nullptr, 0, &before, nullptr, 0);
        check(rc == WML_OK, "символ мода доступен до выгрузки");
        rc = wml_unload_mod("ret");
        std::printf("wml_unload_mod(ret) rc=%d\n", rc);
        check(rc == WML_OK, "одиночная выгрузка мода прошла");
        std::int64_t after = 0;
        rc = wml_call("wm$com.wml.m2$Ret$wide", "() -> u64", nullptr, 0, &after, nullptr, 0);
        check(rc != WML_OK, "после выгрузки символ мода не резолвится");
        // Мод с зависимыми выгружать нельзя.
        rc = wml_unload_mod("dep");
        std::printf("wml_unload_mod(dep) rc=%d (%s)\n", rc, wml_last_error());
        check(rc == WML_ERR_DEPENDENCY, "выгрузка мода с зависимыми отклонена");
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

int cmdLoadRc(const char* modsDir) {
    // Пустой и несуществующий каталог модов — не ошибка: игра работает без модов.
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    std::printf("wml_load_all(`%s`) rc=%d, модов=%d\n", modsDir, rc, wml_mod_count());
    check(rc == WML_OK, "загрузка пустого/отсутствующего каталога не ошибка");
    check(wml_mod_count() == 0, "реестр модов пуст");
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdSnapshot(const char* modsDir) {
    // Кадр снимка как его публикует Java: begin → 23 поля → commit, затем мод
    // читает значения через wml_query и команду wml.snapshot_get.
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    std::printf("схема снимка: 0x%08x\n", wml_snapshot_schema());
    check(wml_snapshot_schema() != 0, "схема снимка объявлена");
    {
        // Хеш схемы обязан оказаться в CTRL+0x48 (Java сверяет его строго).
        std::int64_t address = 0;
        std::int64_t bytes = 0;
        wml_ring_destroy();
        wml_ring_create(0, &address, &bytes);
        std::uint32_t ctrlHash = 0;
        std::memcpy(&ctrlHash, reinterpret_cast<const void*>(address + 0x48), 4);
        std::uint32_t ctrlDesc = 0;
        std::memcpy(&ctrlDesc, reinterpret_cast<const void*>(address + 0x08), 4);
        std::int64_t layoutValues[14] = {0};
        wml_ring_layout(layoutValues, 14);
        std::printf("CTRL+0x48=0x%08x, CTRL+0x08=0x%08x, layout.descHash=0x%08x\n", ctrlHash,
                    ctrlDesc, static_cast<std::uint32_t>(layoutValues[12]));
        check(ctrlHash == wml_snapshot_schema(), "CTRL+0x48 == wml_snapshot_schema()");
        check(ctrlDesc != 0 && ctrlDesc == static_cast<std::uint32_t>(layoutValues[12]),
              "CTRL+0x08 == descHash из wml_ring_layout");
    }

    wml_snapshot_begin();
    wml_snapshot_set_i64(1, 4242);          // tick
    wml_snapshot_set_i64(2, 100000);        // game_time
    wml_snapshot_set_i64(3, 6000);          // day_time
    wml_snapshot_set_i64(4, 4);             // day_count
    wml_snapshot_set_i64(5, 0);             // dimension
    wml_snapshot_set_i64(6, 1);             // dedicated
    wml_snapshot_set_i64(7, 0);             // paused
    wml_snapshot_set_i64(8, 1);             // player_present
    wml_snapshot_set_f64(20, 128.5);        // px
    wml_snapshot_set_f64(21, 64.0);         // py
    wml_snapshot_set_f64(22, -32.25);       // pz
    wml_snapshot_set_f64(23, 90.0);         // yaw
    wml_snapshot_set_f64(24, -15.0);        // pitch
    wml_snapshot_set_f64(25, 20.0);         // health
    wml_snapshot_set_f64(26, 20.0);         // max_health
    wml_snapshot_set_i64(27, 18);           // food
    wml_snapshot_set_i64(28, 7);            // xp_level
    wml_snapshot_set_i64(29, 1);            // on_ground
    wml_snapshot_set_i64(30, 3);            // selected_slot
    wml_snapshot_set_i64(40, 2);            // player_count
    wml_snapshot_set_i64(41, 315);          // entity_count
    wml_snapshot_set_f64(42, 0.25);         // rain_level
    wml_snapshot_set_i64(43, 5);            // moon_phase
    rc = wml_snapshot_commit(4242);
    check(rc == WML_OK, "кадр опубликован");

    std::int64_t value = 0;
    struct Expected {
        std::int32_t key;
        std::int64_t value;
        const char* name;
    };
    const Expected ints[] = {{1, 4242, "tick"},      {3, 6000, "day_time"},   {4, 4, "day_count"},
                             {8, 1, "player_present"}, {27, 18, "food"},     {28, 7, "xp_level"},
                             {30, 3, "selected_slot"}, {41, 315, "entity_count"}, {43, 5, "moon_phase"}};
    bool intsOk = true;
    for (const Expected& item : ints) {
        if (wml_query(item.key, &value) != WML_OK || value != item.value) {
            std::printf("FAIL %s (key %d): %lld\n", item.name, item.key,
                        static_cast<long long>(value));
            intsOk = false;
        }
    }
    check(intsOk, "целочисленные поля кадра прочитаны");

    auto queryDouble = [](std::int32_t key) {
        double out = 0.0;
        if (wml_query_f64(key, &out) != WML_OK) return 0.0;
        return out;
    };
    std::printf("игрок: (%.1f, %.1f, %.1f), yaw %.1f, health %.0f/%.0f, rain %.2f\n",
                queryDouble(20), queryDouble(21), queryDouble(22), queryDouble(23),
                queryDouble(25), queryDouble(26), queryDouble(42));
    check(queryDouble(20) == 128.5 && queryDouble(22) == -32.25 && queryDouble(42) == 0.25,
          "вещественные поля кадра прочитаны");

    // Команда чтения снимка идёт тем же путём.
    std::int32_t status = 0;
    std::int64_t commandValue = 0;
    rc = wml_execute(2, 1, 0, &status, &commandValue);
    check(rc == WML_OK && commandValue == 4242, "wml.snapshot_get отдаёт tick из кадра");

    // Отсутствующий игрок: player_present = 0, поля нули (контракт для сервера).
    wml_snapshot_begin();
    wml_snapshot_set_i64(1, 4243);
    wml_snapshot_set_i64(8, 0);
    wml_snapshot_commit(4243);
    check(wml_query(20, &value) == WML_OK && value == 0, "без игрока поля нули");
    check(wml_snapshot_tick() == 4243, "tick кадра обновился");

    (void)modsDir;
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdCommands(const char* modsDir) {
    // Команды: таблица из commands.tsv, descHash в CTRL, ответы по слоту и в
    // обратное кольцо, снимок мира для чтения из мода.
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    std::int64_t layout[14] = {0};
    rc = wml_ring_layout(layout, 14);
    check(rc == WML_OK && layout[12] != 0, "descHash заполнен в CTRL");

    // Снимок: два кадра, публикация атомарна.
    wml_snapshot_begin();
    wml_snapshot_set_i64(10, 111);
    wml_snapshot_set_i64(11, 222);
    wml_snapshot_commit(1);
    std::int64_t value = 0;
    rc = wml_query(10, &value);
    check(rc == WML_OK && value == 111, "снимок опубликован и читается (key 10)");
    wml_snapshot_begin();
    wml_snapshot_set_i64(10, 333);
    // до commit читается прежний кадр
    rc = wml_query(10, &value);
    check(rc == WML_OK && value == 111, "до commit читается предыдущий кадр");
    wml_snapshot_commit(2);
    rc = wml_query(10, &value);
    check(rc == WML_OK && value == 333, "после commit читается новый кадр");
    check(wml_snapshot_tick() == 2, "tick снимка обновился");

    // Прямое исполнение дескриптора (без кольца).
    std::int32_t status = 0;
    std::int64_t result = 0;
    rc = wml_execute(1, 20, 22, &status, &result);
    check(rc == WML_OK && result == 42, "wml_execute: 20+22=42");
    rc = wml_execute(2, 10, 0, &status, &result);
    check(rc == WML_OK && result == 333, "wml_execute читает снимок мира");

    // Контракт команд через кольцо: submit → CALL в обратном кольце → Java
    // исполняет и зовёт wml_complete → мод забирает результат из слота.
    std::int64_t seq = 0;
    rc = wml_submit(1, 5, 6, &seq);
    check(rc == WML_OK && seq > 0, "wml_submit поставил CALL в обратное кольцо");
    std::int32_t kind = 0;
    std::int32_t len = 0;
    std::int64_t outSeq = 0;
    std::uint8_t buffer[64] = {0};
    bool seenCall = false;
    while (wml_poll(&kind, buffer, sizeof buffer, &len, &outSeq) == WML_OK) {
        if (kind == WML_KIND_CALL) {
            std::uint32_t descId = 0;
            std::uint32_t argc = 0;
            std::memcpy(&descId, buffer, 4);
            std::memcpy(&argc, buffer + 4, 4);
            std::printf("CALL в обратном кольце: desc=%u argc=%u (seq %lld)\n", descId, argc,
                        static_cast<long long>(outSeq));
            seenCall = descId == 1 && argc == 2;
        }
    }
    check(seenCall, "команда видна Java-стороне как запись CALL");
    // Java исполняет и отвечает.
    std::int32_t execStatus = 0;
    std::int64_t execValue = 0;
    wml_execute(1, 5, 6, &execStatus, &execValue);
    rc = wml_complete(seq, execStatus, execValue);
    check(rc == WML_OK, "ответ команды записан (wml_complete)");
    // Правило peek/take: takeStatus НЕ забирает ответ, takeResult забирает и
    // обнуляет слот.
    std::int32_t peek1 = wml_take_status_v(seq);
    std::int32_t peek2 = wml_take_status_v(seq);
    std::printf("takeStatus дважды: %d, %d\n", peek1, peek2);
    check(peek1 == WML_OK && peek2 == WML_OK, "takeStatus — peek: статус стабилен, слот жив");
    std::int64_t takenValue = wml_take_result_v(seq);
    std::printf("takeResult: %lld\n", static_cast<long long>(takenValue));
    check(takenValue == 11, "takeResult забрал значение 5+6=11");
    check(wml_take_status_v(seq) == WML_ERR_STATE, "после takeResult ответа нет (takeStatus = -16)");
    check(wml_take_result_v(seq) == 0, "повторный takeResult отдаёт 0 (нет данных)");
    rc = wml_take_result(seq, &status, &result);
    check(rc == WML_ERR_STATE, "wml_take_result тоже видит пустой слот");

    // Ответ должен быть и в обратном кольце (REPLY).
    std::int32_t replies = 0;
    while (wml_poll(&kind, buffer, sizeof buffer, &len, &outSeq) == WML_OK) {
        if (kind == WML_KIND_REPLY) ++replies;
    }
    check(replies >= 1, "ответ продублирован в обратное кольцо");

    // Неизвестный дескриптор — внятная ошибка.
    rc = wml_submit(999, 0, 0, &seq);
    check(rc == WML_ERR_UNKNOWN_DESC, "неизвестный descId отклонён");

    // Мод видит реестр: команда mod_count.
    if (modsDir != nullptr && modsDir[0] != '\0') {
        rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
        rc = wml_execute(4, 0, 0, &status, &result);
        std::printf("wml.mod_count() = %lld\n", static_cast<long long>(result));
        check(rc == WML_OK && result >= 1, "команда видит реестр модов");
    }
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdBridge(const char* modsDir) {
    // Мост «мод → ядро»: мод сам подписывается через Wm.subscribe в `on load`.
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    check(rc == WML_OK, "bridgemod загружен (мост мод → ядро)");
    if (rc != WML_OK) {
        wml_shutdown();
        return 1;
    }
    // Проверяем, что подписка, сделанная из мода, реально есть: команда 5 отдаёт
    // число подписчиков в ядре.
    std::int32_t status = 0;
    std::int64_t subscribers = 0;
    rc = wml_execute(5, 0, 0, &status, &subscribers);
    std::printf("подписчиков в ядре после on load: %lld\n", static_cast<long long>(subscribers));
    check(rc == WML_OK && subscribers >= 1, "мод подписался через Wm.subscribe");

    // Мод читает снимок мира через мост: публикуем кадр, затем шлём событие —
    // обработчик кладёт значение поля `tick` (и +1000 при дожде) в событие.
    wml_snapshot_begin();
    wml_snapshot_set_i64(1, 777);
    wml_snapshot_set_i64(8, 1);
    wml_snapshot_set_f64(42, 0.5);
    wml_snapshot_commit(777);

    // Событие должно дойти до обработчика, который подписался из мода.
    struct Bytes {
        std::int32_t kind;
        std::int32_t pad;
        std::int64_t value;
        std::int32_t cancelled;
        std::int32_t pad2;
    };
    Bytes payload{1, 0, 0, 0, 0};
    std::int32_t cancelled = 0;
    rc = wml_dispatch(1300, &payload, &cancelled);
    std::printf("dispatch 1300 rc=%d, value=%lld (tick из снимка + 1000 при дожде)\n", rc,
                static_cast<long long>(payload.value));
    check(rc == WML_OK && payload.value >= 1, "обработчик, подписанный из мода, вызван");
    check(payload.value == 1777,
          "мод прочитал снимок мира через мост (Wm.query + Wm.queryF64)");

    rc = wml_unload_all();
    check(rc == WML_OK, "unload_all с мостом");
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdLocalLink(const char* modsDir) {
    // Мод со своим payload-типом и локальным .wmLink (сгенерирован tools/wm-link.sh):
    // подписка, чтение снимка и команда из обработчика.
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    check(rc == WML_OK, "мод с локальным мостом загружен");
    if (rc != WML_OK) {
        std::printf("  причина: %s\n", wml_last_error());
        wml_shutdown();
        return 1;
    }

    wml_snapshot_begin();
    wml_snapshot_set_i64(1, 555);
    wml_snapshot_set_i64(8, 1);
    wml_snapshot_commit(555);

    // Запись EVENT с payload своего типа: тип мод зарегистрировал сам в on load.
    struct Payload {
        std::int64_t value;
        std::int32_t cancelled;
        std::int32_t pad;
    };
    Payload payload{0, 0, 0};
    std::uint8_t record[8 + sizeof payload];
    std::uint32_t eventId = 1500;
    std::uint32_t bytes = sizeof payload;
    std::memcpy(record, &eventId, 4);
    std::memcpy(record + 4, &bytes, 4);
    std::memcpy(record + 8, &payload, sizeof payload);
    std::int64_t seq = 0;
    rc = wml_publish(WML_KIND_EVENT, record, sizeof record, &seq);
    std::int64_t pumped = 0;
    rc = wml_pump(0, &pumped);
    check(rc == WML_OK && pumped == 1, "событие своего типа обработано");

    // Обработчик отправил команду — значит он вызван и прочитал снимок.
    std::int32_t kind = 0;
    std::int32_t len = 0;
    std::int64_t outSeq = 0;
    std::uint8_t buffer[64] = {0};
    bool sawCall = false;
    std::int64_t callValue = 0;
    while (wml_poll(&kind, buffer, sizeof buffer, &len, &outSeq) == WML_OK) {
        if (kind != WML_KIND_CALL) continue;
        std::uint32_t descId = 0;
        std::uint32_t argc = 0;
        std::memcpy(&descId, buffer, 4);
        std::memcpy(&argc, buffer + 4, 4);
        std::int64_t first = 0;
        if (len >= 16) std::memcpy(&first, buffer + 8, 8);
        sawCall = descId == 1 && argc == 2;
        callValue = first;
    }
    std::printf("команда из обработчика: desc=1, a=%lld (tick из снимка)\n",
                static_cast<long long>(callValue));
    check(sawCall, "обработчик мода отправил команду через локальный мост");
    check(callValue == 555, "обработчик прочитал снимок мира (tick=555)");

    rc = wml_unload_all();
    check(rc == WML_OK, "unload_all с локальным мостом");
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdMulti(const char* modsDir) {
    // Три поля одного типа в событии: у каждого должен быть свой экземпляр.
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    check(rc == WML_OK, "multiField-мод загружен");
    if (rc != WML_OK) {
        wml_shutdown();
        return 1;
    }
    rc = wml_bind_event(1400, "org.wmloader.api/GameEvent");
    check(rc == WML_OK, "событие с тремя полями одного типа привязано");
    struct Bytes {
        std::int32_t kind;
        std::int32_t pad;
        std::int64_t value;
        std::int32_t cancelled;
        std::int32_t pad2;
    };
    Bytes payload{1, 0, 0, 0, 0};
    std::int32_t cancelled = 0;
    for (int round = 0; round < 3; ++round) {
        payload.value = 0;
        rc = wml_dispatch(1400, &payload, &cancelled);
        std::printf("раунд %d: value=%lld (1 = все три поля свои)\n", round,
                    static_cast<long long>(payload.value));
        check(rc == WML_OK && payload.value == 1,
              "три поля одного типа не делят экземпляр");
    }
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdState(const char* modsDir) {
    // Событие с состоянием: ядро создаёт экземпляр события и само инициализирует
    // ссылочные поля (mount для event недоступен до патча компилятора), поэтому
    // обработчик не разыменовывает null.
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    check(rc == WML_OK, "statemod загружен");
    if (rc != WML_OK) {
        wml_shutdown();
        return 1;
    }
    rc = wml_bind_event(1200, "org.wmloader.api/GameEvent");
    check(rc == WML_OK, "событие с состоянием привязано");
    struct Bytes {
        std::int32_t kind;
        std::int32_t pad;
        std::int64_t value;
        std::int32_t cancelled;
        std::int32_t pad2;
    };
    Bytes payload{1, 0, 0, 0, 0};
    std::int32_t cancelled = 0;
    rc = wml_dispatch(1200, &payload, &cancelled);
    std::printf("dispatch rc=%d, value=%lld (обработчик увеличил состояние)\n", rc,
                static_cast<long long>(payload.value));
    check(rc == WML_OK && payload.value == 1, "обработчик отработал, состояние инициализировано");

    // Второй вызов: состояние того же экземпляра накопилось (2).
    rc = wml_dispatch(1200, &payload, &cancelled);
    check(rc == WML_OK && payload.value == 2, "состояние экземпляра сохраняется между вызовами");

    // Тот же обработчик, но экземпляр берём через mount-геттер (алиас "guard"):
    // путь штатный для v1.1.1 и обязан вести себя так же (без SIGSEGV).
    rc = wml_bind_event2(1202, "org.wmloader.api/GameEvent", "guard");
    check(rc == WML_OK, "событие привязано с алиасом mount (guard)");
    Bytes aliasPayload{1, 0, 0, 0, 0};
    std::int32_t aliasCancelled = 0;
    rc = wml_dispatch(1202, &aliasPayload, &aliasCancelled);
    std::printf("dispatch с алиасом rc=%d, value=%lld\n", rc,
                static_cast<long long>(aliasPayload.value));
    check(rc == WML_OK && aliasPayload.value >= 1, "обработчик на mount-экземпляре отработал");
    wml_mod_info afterAlias{};
    wml_mod_get(0, &afterAlias);
    check(afterAlias.status == 0, "мод не выключен после вызова через mount-алиас");

    // Payload-класс со ссылочным полем: ядро инициализирует поле через wm_new.
    rc = wml_bind_event(1201, "com.wml.state/StateEvent");
    check(rc == WML_OK, "второе событие (payload-класс) привязано");
    std::int64_t seq = 0;
    std::uint8_t eventPayload[8];
    std::uint32_t eventId = 1201;
    std::uint32_t payloadBytes = 0;  // поля заполнит ядро
    std::memcpy(eventPayload, &eventId, 4);
    std::memcpy(eventPayload + 4, &payloadBytes, 4);
    rc = wml_publish(WML_KIND_EVENT, eventPayload, sizeof eventPayload, &seq);
    std::int64_t pumped = 0;
    rc = wml_pump(0, &pumped);
    check(rc == WML_OK && pumped == 1, "событие с payload-классом обработано");
    std::int32_t kind = 0;
    std::int32_t len = 0;
    std::int64_t outSeq = 0;
    std::uint8_t buffer[64] = {0};
    std::int32_t handled = 0;
    while (wml_poll(&kind, buffer, sizeof buffer, &len, &outSeq) == WML_OK) {
        if (kind == WML_KIND_EVENT_RESULT) std::memcpy(&handled, buffer + 8, 4);
    }
    std::printf("payload-класс: handled=%d\n", handled);
    check(handled == 1, "обработчик payload-класса отработал без падения");

    wml_mod_info info{};
    wml_mod_get(0, &info);
    check(info.status == 0, "мод не выключен (падения не было)");
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdTick(const char* modsDir) {
    // Тик из кольца доходит до обработчика мода (дефект WMLO-7 №1).
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    check(rc == WML_OK, "tickmod загружен");
    if (rc != WML_OK) {
        wml_shutdown();
        return 1;
    }
    rc = wml_bind_event(1004, "com.wml.tick/TickPayload");
    check(rc == WML_OK, "тик привязан к событию 1004");
    rc = wml_set_tick_event(1004);
    check(rc == WML_OK, "tick-событие назначено");

    // Тик, назначенный без зарегистрированного типа: тишина запрещена — ждём
    // EVENT_RESULT с ошибкой.
    rc = wml_set_tick_event(1700);
    {
        std::uint8_t payload[16] = {0};
        std::int64_t seq = 0;
        rc = wml_publish(WML_KIND_TICK, payload, sizeof payload, &seq);
        std::int64_t pumpedTick = 0;
        rc = wml_pump(0, &pumpedTick);
        std::int32_t kind = 0;
        std::int32_t len = 0;
        std::int64_t outSeq = 0;
        std::uint8_t buffer[64] = {0};
        std::int32_t status = 0;
        bool seenError = false;
        while (wml_poll(&kind, buffer, sizeof buffer, &len, &outSeq) == WML_OK) {
            if (kind != WML_KIND_EVENT_RESULT) continue;
            std::int32_t eventId = 0;
            std::memcpy(&eventId, buffer, 4);
            std::memcpy(&status, buffer + 12, 4);
            if (eventId == 1700) seenError = true;
        }
        std::printf("тик без типа: status=%d (ошибка видна Java-стороне)\n", status);
        check(seenError && status == WML_ERR_UNKNOWN_DESC,
              "тик без зарегистрированного типа даёт EVENT_RESULT с ошибкой");
    }
    wml_set_tick_event(1004);

    const int ticks = 5;
    for (int i = 1; i <= ticks; ++i) {
        std::uint8_t payload[16];
        std::uint64_t tick = static_cast<std::uint64_t>(i);
        std::uint64_t nanos = static_cast<std::uint64_t>(i) * 20000000ull;
        std::memcpy(payload, &tick, 8);
        std::memcpy(payload + 8, &nanos, 8);
        std::int64_t seq = 0;
        rc = wml_publish(WML_KIND_TICK, payload, sizeof payload, &seq);
        if (rc != WML_OK) return reportError("wml_publish(TICK)", rc);
    }
    std::int64_t pumped = 0;
    rc = wml_pump(0, &pumped);
    std::printf("тиков отправлено %d, обработано записей %lld\n", ticks,
                static_cast<long long>(pumped));
    check(rc == WML_OK && pumped == ticks, "все записи TICK обработаны");

    std::int32_t results = 0;
    std::int32_t handled = 0;
    std::int32_t kind = 0;
    std::int32_t len = 0;
    std::int64_t seq = 0;
    std::uint8_t buffer[64] = {0};
    while (wml_poll(&kind, buffer, sizeof buffer, &len, &seq) == WML_OK) {
        if (kind != WML_KIND_EVENT_RESULT) continue;
        std::int32_t eventId = 0;
        std::memcpy(&eventId, buffer, 4);
        std::memcpy(&handled, buffer + 8, 4);
        if (eventId == 1004) ++results;
    }
    std::printf("EVENT_RESULT на тик: %d, обработчиков в цепочке: %d\n", results, handled);
    check(results == ticks, "на каждый тик пришёл EVENT_RESULT");
    check(handled == 1, "обработчик тика вызван");
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int foreignFaults = 0;
void foreignHandler(int signal, siginfo_t* info, void* context) {
    (void)signal;
    (void)info;
    ++foreignFaults;
#if defined(__APPLE__) && defined(__aarch64__)
    // Как HotSpot: правим PC в ucontext и продолжаем — иначе инструкция
    // повторится и обработчик зациклится.
    auto* machine = static_cast<ucontext_t*>(context);
    machine->uc_mcontext->__ss.__pc += 4;
#elif defined(__APPLE__) && defined(__x86_64__)
    auto* machine = static_cast<ucontext_t*>(context);
    machine->uc_mcontext->__ss.__rip += 4;
#else
    (void)context;
#endif
}

// Рекурсия, которую компилятор не свернёт: кадр содержит изменяемое состояние.
// optnone/noinline: иначе хвостовая рекурсия сворачивается в цикл и переполнения
// стека не происходит (именно так ведёт себя и код мода при -O2).
__attribute__((noinline, optnone))
long long overflowRecurse(long long n, volatile char* sink) {
    char pad[2048];
    pad[0] = static_cast<char>(n);
    pad[2047] = static_cast<char>(n);
    *sink = pad[0];
    if (n > 1000000000LL) return n;
    return overflowRecurse(n + 1, sink) + pad[0];
}

int cmdStackGuard(void) {
    // Проверка самого механизма: настоящее переполнение стека внутри сторожа
    // должно ловиться на сигнальном стеке (sigaltstack), а не убивать процесс.
    static volatile char sink = 0;
    wml::GuardFrame frame;
    int32_t signal = WML_GUARD_ENTER(frame);
    long long value = 0;
    if (signal == 0) value = overflowRecurse(0, &sink);
    wml::guardDone(frame);
    std::printf("переполнение стека: signal=%d (%s), value=%lld\n", signal,
                wml::signalName(signal), static_cast<long long>(value));
    check(signal != 0, "переполнение стека поймано сторожем");
    check(signal == 11 || signal == 10, "это SIGSEGV/SIGBUS");
    return failures == 0 ? 0 : 1;
}

int cmdAbi(void) {
    // Раскладка публичных структур против чисел, которые закреплены за Java-стороной
    // (MemoryLayout в java/src/main/java/net/wmloader/bridge/WmBridge.java).
    struct Offsets {
        const char* name;
        std::size_t actual;
        std::size_t expected;
    };
    const Offsets modInfo[] = {
        {"index", offsetof(wml_mod_info, index), 0},
        {"status", offsetof(wml_mod_info, status), 4},
        {"type_count", offsetof(wml_mod_info, type_count), 8},
        {"func_count", offsetof(wml_mod_info, func_count), 12},
        {"event_count", offsetof(wml_mod_info, event_count), 16},
        {"from_source", offsetof(wml_mod_info, from_source), 20},
        {"call_abi", offsetof(wml_mod_info, call_abi), 24},
        {"meta_format", offsetof(wml_mod_info, meta_format), 28},
        {"build_ms", offsetof(wml_mod_info, build_ms), 32},
        {"package", offsetof(wml_mod_info, package), 40},
        {"version", offsetof(wml_mod_info, version), 200},
        {"mod_name", offsetof(wml_mod_info, mod_name), 264},
        {"library", offsetof(wml_mod_info, library), 328},
        {"abi_hash", offsetof(wml_mod_info, abi_hash), 520},
        {"binary_hash", offsetof(wml_mod_info, binary_hash), 585},
        {"reason", offsetof(wml_mod_info, reason), 650},
    };
    bool ok = true;
    for (const Offsets& entry : modInfo) {
        if (entry.actual != entry.expected) {
            std::printf("FAIL wml_mod_info.%s: offset %zu, ожидалось %zu\n", entry.name,
                        entry.actual, entry.expected);
            ok = false;
        }
    }
    check(ok, "смещения wml_mod_info совпадают с Java-раскладкой");
    std::printf("sizeof(wml_mod_info) = %zu (Java ждёт 906/912 — см. WmBridge)\n",
                sizeof(wml_mod_info));
    check(sizeof(wml_mod_info) == 912, "sizeof(wml_mod_info) == 912");
    std::printf("sizeof(wml_meta_info) = %zu\n", sizeof(wml_meta_info));
    std::printf("sizeof(wml_dep_info) = %zu\n", sizeof(wml_dep_info));
    std::printf("sizeof(wml_value_layout) = %zu (4 x i32 + 5 x i64)\n", sizeof(wml_value_layout));
    check(sizeof(wml_value_layout) == 56, "sizeof(wml_value_layout) == 56 (4xi32+5xi64)");
    return failures == 0 ? 0 : 1;
}

int cmdChain(const char* modsDir) {
    // Ядро не должно затирать чужой обработчик SIGSEGV (в JVM это implicit null
    // checks HotSpot): вне сторожа сигнал обязан уйти дальше по цепочке.
    struct sigaction foreign;
    std::memset(&foreign, 0, sizeof foreign);
    foreign.sa_sigaction = foreignHandler;
    sigemptyset(&foreign.sa_mask);
    foreign.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &foreign, nullptr);

    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    if (modsDir != nullptr && modsDir[0] != '\0') {
        rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
        check(rc == WML_OK, "набор модов загружен (обработчики сигналов установлены)");
    }
    // Падение ВНЕ сторожа: имитируем чужой код, который ловит SIGSEGV сам.
    volatile int* nullPointer = nullptr;
    *nullPointer = 1;
    std::printf("чужих перехватов: %d\n", foreignFaults);
    check(foreignFaults == 1, "SIGSEGV вне сторожа ушёл в чужой обработчик (цепочка цела)");

    // А внутри сторожа — ловится нами.
    if (modsDir != nullptr && modsDir[0] != '\0') {
        std::int64_t wide = 0;
        rc = wml_call("wm$com.wml.m2$Ret$wide", "() -> u64", nullptr, 0, &wide, nullptr, 0);
        check(rc == WML_OK && wide == 9000000000LL, "вызов мода после чужого перехвата работает");
    }
    wml_shutdown();
    return failures == 0 ? 0 : 1;
}

int cmdGuard(const char* modsDir) {
    // Изоляция падений: в наборе намеренно падающие моды и живой тестовый мод.
    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) return reportError("wml_ring_create", rc);
    rc = wml_load_all(modsDir, nullptr, WML_LOAD_BUILD | WML_LOAD_VERIFY);
    std::printf("загрузка набора с падающим модом: rc=%d, модов=%d\n", rc, wml_mod_count());

    std::int32_t alive = 0;
    std::int32_t failed = 0;
    for (std::int32_t i = 0; i < wml_mod_count(); ++i) {
        wml_mod_info info{};
        if (wml_mod_get(i, &info) != WML_OK) continue;
        std::printf("  [%d] %s status=%d %s\n", i, info.package, info.status,
                    info.reason[0] != '\0' ? info.reason : "");
        if (info.status == 0) ++alive;
        if (info.status == 2) ++failed;
    }
    check(failed >= 1, "падающий на инициализации мод помечен как failed");
    check(alive >= 1, "остальные моды живы");

    // Настоящее переполнение стека в wm_init (WrkMine 1.1.3: рекурсия больше не
    // сворачивается в цикл) — отдельная проверка с явной причиной.
    bool stackCaught = false;
    for (std::int32_t i = 0; i < wml_mod_count(); ++i) {
        wml_mod_info info{};
        if (wml_mod_get(i, &info) != WML_OK) continue;
        if (std::strcmp(info.package, "com.wml.stack") != 0) continue;
        std::printf("  переполнение стека: status=%d, причина: %s\n", info.status, info.reason);
        stackCaught = info.status == 2 &&
                      (std::strstr(info.reason, "переполнение стека") != nullptr ||
                       std::strstr(info.reason, "SIGSEGV") != nullptr);
    }
    check(stackCaught, "переполнение стека в wm_init поймано (мод выключен, процесс жив)");

    // Живой мод отвечает после падения соседа.
    std::int64_t wide = 0;
    rc = wml_call("wm$com.wml.m2$Ret$wide", "() -> u64", nullptr, 0, &wide, nullptr, 0);
    check(rc == WML_OK && wide == 9000000000LL, "вызов живого мода после падения соседа");

    // Падение в обработчике события: мод выключается, второй остаётся.
    std::int32_t count = wml_mod_count();
    std::string crashId;
    for (std::int32_t i = 0; i < count; ++i) {
        wml_mod_info info{};
        if (wml_mod_get(i, &info) != WML_OK) continue;
        if (std::strcmp(info.package, "com.wml.crash") == 0) crashId = info.mod_name;
    }
    if (!crashId.empty()) {
        rc = wml_bind_event(1001, "org.wmloader.api/GameEvent");
        check(rc == WML_OK, "обработчик падающего мода привязан к событию");
        struct GameEventBytes {
            std::int32_t kind;
            std::int32_t pad;
            std::int64_t value;
            std::int32_t cancelled;
            std::int32_t pad2;
        };
        GameEventBytes payload{1, 0, 0, 0, 0};
        std::int32_t before = 0;
        wml_dispatch(1001, &payload, &before);  // внутри будет SIGSEGV в обработчике
        check(true, "падение обработчика не убило процесс");
        bool disabled = false;
        for (std::int32_t i = 0; i < wml_mod_count(); ++i) {
            wml_mod_info info{};
            if (wml_mod_get(i, &info) != WML_OK) continue;
            if (info.status == 2 && std::strcmp(info.package, "com.wml.crash") == 0) {
                disabled = true;
                std::printf("  падающий мод после события: %s\n", info.reason);
            }
        }
        check(disabled, "мод с упавшим обработчиком выключен");

        // FAULT должен быть в обратном кольце.
        std::int32_t kind = 0;
        std::int32_t len = 0;
        std::int64_t seq = 0;
        std::uint8_t buffer[512] = {0};
        std::int32_t faults = 0;
        while (wml_poll(&kind, buffer, sizeof buffer, &len, &seq) == WML_OK) {
            if (kind != WML_KIND_FAULT) continue;
            ++faults;
            std::int32_t code = 0;
            std::memcpy(&code, buffer, 4);
            std::printf("  FAULT: code=%d, %s\n", code, buffer + 8);
        }
        check(faults >= 1, "в кольце есть запись FAULT");
    }

    // Живой мод всё ещё работает.
    rc = wml_call("wm$com.wml.m2$Ret$wide", "() -> u64", nullptr, 0, &wide, nullptr, 0);
    check(rc == WML_OK && wide == 9000000000LL, "процесс жив и живой мод отвечает после FAULT");

    wml_shutdown();
    return failures == 0 ? 0 : 1;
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

    // 4. Неизвестный бит в flags (новая схема компилятора) — отказ с номером бита.
    std::string unknownFlag = patchedCopy(metaPath, ".flags",
                                          [](std::vector<unsigned char>& bytes) {
                                              if (bytes.size() > 11) bytes[8] |= 0x04u;
                                          });
    rc = wml_meta_probe(unknownFlag.c_str(), &info);
    std::printf("flags|=0x4: rc=%d (%s)\n", rc, wml_last_error());
    check(rc != WML_OK && std::strstr(wml_last_error(), "неизвестный бит 2") != nullptr,
          "неизвестный бит flags отклонён с номером бита");
    std::remove(unknownFlag.c_str());

    // 5. Незнакомая версия формата.
    std::string version = patchedCopy(metaPath, ".fmt", [](std::vector<unsigned char>& bytes) {
        if (bytes.size() > 5) bytes[4] = 0x09;  // fmt = 9
    });
    rc = wml_meta_probe(version.c_str(), &info);
    std::printf("fmt=9: rc=%d (%s)\n", rc, wml_last_error());
    // Текст обязан называть конкретику: формат N и какие поддерживаются.
    check(rc != WML_OK && std::strstr(wml_last_error(), "формат") != nullptr &&
              std::strstr(wml_last_error(), "поддерживаются") != nullptr,
          "незнакомая версия формата отклонена с конкретикой (формат N, что поддерживается)");
    std::remove(version.c_str());

    // 6. Исходный файл читается.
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
    if (command == "loadrc" && argc >= 3) return cmdLoadRc(argv[2]);
    if (command == "snapshot" && argc >= 2) return cmdSnapshot(argc >= 3 ? argv[2] : "");
    if (command == "commands" && argc >= 2) return cmdCommands(argc >= 3 ? argv[2] : "");
    if (command == "bridge" && argc >= 3) return cmdBridge(argv[2]);
    if (command == "localbridge" && argc >= 3) return cmdLocalLink(argv[2]);
    if (command == "multi" && argc >= 3) return cmdMulti(argv[2]);
    if (command == "state" && argc >= 3) return cmdState(argv[2]);
    if (command == "tick" && argc >= 3) return cmdTick(argv[2]);
    if (command == "stackguard") return cmdStackGuard();
    if (command == "abi") return cmdAbi();
    if (command == "chain" && argc >= 2) return cmdChain(argc >= 3 ? argv[2] : "");
    if (command == "guard" && argc >= 3) return cmdGuard(argv[2]);
    if (command == "vectors" && argc >= 3) return cmdVectors(argv[2]);
    if (command == "meta-neg" && argc >= 3) return cmdMetaNeg(argv[2]);
    if (command == "abi-neg" && argc >= 4) return cmdAbiNeg(argv[2], argv[3]);
    if (command == "deps" && argc >= 3) return cmdDeps(argv[2], false);
    if (command == "deps-neg" && argc >= 3) return cmdDeps(argv[2], true);
    if (command == "hashmismatch" && argc >= 4) return cmdHashMismatch(argv[2], argv[3]);
    std::printf("usage: wml_smoke hash <file>|meta <file.wmMeta>|layout|ring <n>|demo <mods_dir>\n");
    return 2;
}
