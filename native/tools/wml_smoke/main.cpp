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
#include <ctime>
#include <string>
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

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: wml_smoke hash <file>|meta <file.wmMeta>|layout|ring <n>|demo <mods_dir>\n");
        return 2;
    }
    std::string command = argv[1];
    if (command == "hash" && argc >= 3) return cmdHash(argv[2]);
    if (command == "meta" && argc >= 3) return cmdMeta(argv[2]);
    if (command == "layout") return cmdLayout();
    if (command == "ring") return cmdRing(argc >= 3 ? argv[2] : "100000");
    if (command == "demo" && argc >= 3) return cmdDemo(argv[2]);
    std::printf("usage: wml_smoke hash <file>|meta <file.wmMeta>|layout|ring <n>|demo <mods_dir>\n");
    return 2;
}
