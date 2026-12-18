// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Минимальный хост для selftest.sh примеров: грузит каталог модов настоящим
// нативным ядром (`wml_load_all`), при необходимости привязывает событие из
// `.wmMeta` к номеру (`wml_bind_event2`) и отдаёт записи `EVENT` через кольцо
// (`wml_publish` → `wml_pump` → `wml_poll`), печатая `EVENT_RESULT`.
//
// Это не игра и не профиль запуска: ровно то, что нужно, чтобы пример доказал,
// что он собирается, принимается ядром и его обработчик действительно зовётся.
//
//   wmlo_example_host <mods-dir> [--bind <id> <fqn> [<alias>]]
//                                [--send <id> <spec> [--repeat <n>]]
//
//   --bind   привязать тип события `fqn` из .wmMeta к номеру `id`;
//            alias — алиас из `mount ... as <alias>`, "-" — обычный путь wm_new.
//   --send   записать событие `id` в кольцо с payload, собранным из `spec`.
//   spec     типизированные значения через запятую: `i64=12,u32=3,f32=7.5,i32=0`.
//            Смещения — по естественному выравниванию, как в .wmMeta.
//   --repeat повторить последний --send n раз (по умолчанию 1).
//
// Код выхода: 0 — все моды загрузились и каждая отправка дала EVENT_RESULT.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <wmloader/wml_api.h>

namespace {

struct Field {
    char type[8];
    std::int64_t offset;
    std::size_t size;
};

// Собирает payload по `spec`: `i64=1,f32=7.5,u32=3,i32=0`.
// Возвращает false, если спека не разобрана (тогда печатает причину).
bool buildPayload(const char* spec, std::vector<std::uint8_t>& out, std::string& error) {
    out.assign(64, 0);
    std::size_t used = 0;
    std::string rest = spec;
    while (!rest.empty()) {
        const std::size_t comma = rest.find(',');
        const std::string item = rest.substr(0, comma);
        rest = comma == std::string::npos ? std::string() : rest.substr(comma + 1);
        const std::size_t eq = item.find('=');
        if (eq == std::string::npos) {
            error = "поле без '=': " + item;
            return false;
        }
        const std::string type = item.substr(0, eq);
        const std::string text = item.substr(eq + 1);
        std::size_t size = 0;
        if (type == "i64" || type == "u64" || type == "f64") {
            size = 8;
        } else if (type == "i32" || type == "u32" || type == "f32") {
            size = 4;
        } else {
            error = "неизвестный тип поля: " + type;
            return false;
        }
        const std::size_t aligned = (used + size - 1) / size * size;
        if (aligned + size > out.size()) {
            out.resize(aligned + size + 64, 0);
        }
        std::uint8_t* slot = out.data() + aligned;
        if (type == "f32") {
            const float value = static_cast<float>(std::atof(text.c_str()));
            std::memcpy(slot, &value, 4);
        } else if (type == "f64") {
            const double value = std::atof(text.c_str());
            std::memcpy(slot, &value, 8);
        } else if (size == 8) {
            const std::int64_t value = std::strtoll(text.c_str(), nullptr, 0);
            std::memcpy(slot, &value, 8);
        } else {
            const std::int32_t value = static_cast<std::int32_t>(std::strtol(text.c_str(), nullptr, 0));
            std::memcpy(slot, &value, 4);
        }
        used = aligned + size;
    }
    out.resize((used + 7) / 8 * 8);
    return true;
}

bool publishEvent(std::int32_t eventId, const char* spec) {
    std::vector<std::uint8_t> payload;
    std::string error;
    if (!buildPayload(spec, payload, error)) {
        std::printf("FAIL payload <%s>: %s\n", spec, error.c_str());
        return false;
    }
    std::vector<std::uint8_t> record(8 + payload.size());
    const std::uint32_t id = static_cast<std::uint32_t>(eventId);
    const std::uint32_t bytes = static_cast<std::uint32_t>(payload.size());
    std::memcpy(record.data(), &id, 4);
    std::memcpy(record.data() + 4, &bytes, 4);
    std::memcpy(record.data() + 8, payload.data(), payload.size());
    std::int64_t seq = 0;
    const std::int32_t rc = wml_publish(WML_KIND_EVENT, record.data(),
                                       static_cast<std::int32_t>(record.size()), &seq);
    if (rc != WML_OK) {
        std::printf("FAIL wml_publish(EVENT %d) = %d: %s\n", eventId, rc, wml_last_error());
        return false;
    }
    std::int64_t pumped = 0;
    if (wml_pump(0, &pumped) != WML_OK || pumped < 1) {
        std::printf("FAIL wml_pump не обработал запись EVENT\n");
        return false;
    }
    std::int32_t kind = 0;
    std::int32_t length = 0;
    std::int64_t outSeq = 0;
    std::uint8_t buffer[64] = {0};
    while (wml_poll(&kind, buffer, sizeof buffer, &length, &outSeq) == WML_OK) {
        if (kind != WML_KIND_EVENT_RESULT) continue;
        std::int32_t resultId = 0;
        std::int32_t cancelled = 0;
        std::int32_t handled = 0;
        std::memcpy(&resultId, buffer, 4);
        std::memcpy(&cancelled, buffer + 4, 4);
        std::memcpy(&handled, buffer + 8, 4);
        std::printf("EVENT_RESULT eventId=%d cancelled=%d handled=%d\n", resultId, cancelled,
                    handled);
        return true;
    }
    std::printf("FAIL ответа на событие %d в обратном кольце нет\n", eventId);
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: wmlo_example_host <mods-dir> [--bind <id> <fqn> [<alias>]] "
                    "[--send <id> <spec>] [--repeat <n>]\n");
        return 2;
    }
    const char* modsDir = argv[1];

    int32_t rc = wml_ring_create(0, nullptr, nullptr);
    if (rc != WML_OK) {
        std::printf("FAIL wml_ring_create = %d: %s\n", rc, wml_last_error());
        return 1;
    }
    const int32_t flags = WML_LOAD_BUILD | WML_LOAD_VERIFY;
    rc = wml_load_all(modsDir, nullptr, flags);
    if (rc != WML_OK) {
        std::printf("FAIL wml_load_all(%s) = %d: %s\n", modsDir, rc, wml_last_error());
        wml_shutdown();
        return 1;
    }
    const std::int32_t count = wml_mod_count();
    std::printf("модов в каталоге: %d\n", static_cast<int>(count));
    int loaded = 0;
    for (std::int32_t i = 0; i < count; ++i) {
        wml_mod_info info{};
        if (wml_mod_get(i, &info) != WML_OK) continue;
        std::printf("  мод %s %s  status=%d  events=%d  abi=%s\n", info.mod_name, info.version,
                    static_cast<int>(info.status), static_cast<int>(info.event_count),
                    info.abi_hash);
        if (info.status == WML_MOD_LOADED) {
            ++loaded;
        } else {
            std::printf("  отказ: %s\n", info.reason);
        }
    }

    bool ok = loaded > 0;
    for (int arg = 2; arg < argc;) {
        const std::string option = argv[arg];
        if (option == "--bind") {
            if (arg + 2 >= argc) {
                std::printf("FAIL --bind: нужны <id> <fqn> [<alias>]\n");
                ok = false;
                break;
            }
            const std::int32_t eventId = static_cast<std::int32_t>(std::atoi(argv[arg + 1]));
            const char* fqn = argv[arg + 2];
            const char* alias = nullptr;
            arg += 3;
            if (arg < argc && std::strncmp(argv[arg], "--", 2) != 0) {
                alias = std::strcmp(argv[arg], "-") == 0 ? nullptr : argv[arg];
                ++arg;
            }
            rc = wml_bind_event2(eventId, fqn, alias);
            if (rc != WML_OK) {
                std::printf("FAIL wml_bind_event2(%d, %s, %s) = %d: %s\n", eventId, fqn,
                            alias == nullptr ? "-" : alias, rc, wml_last_error());
                ok = false;
            } else {
                std::printf("привязано: %s → %d\n", fqn, eventId);
            }
        } else if (option == "--send") {
            if (arg + 2 >= argc) {
                std::printf("FAIL --send: нужны <id> <spec>\n");
                ok = false;
                break;
            }
            const std::int32_t eventId = static_cast<std::int32_t>(std::atoi(argv[arg + 1]));
            const char* spec = argv[arg + 2];
            arg += 3;
            int repeat = 1;
            if (arg + 1 < argc && std::strcmp(argv[arg], "--repeat") == 0) {
                repeat = std::atoi(argv[arg + 1]);
                arg += 2;
            }
            for (int n = 0; n < repeat; ++n) {
                if (!publishEvent(eventId, spec)) {
                    ok = false;
                    break;
                }
            }
        } else {
            std::printf("FAIL неизвестная опция: %s\n", option.c_str());
            ok = false;
            break;
        }
    }

    rc = wml_unload_all();
    if (rc != WML_OK) {
        std::printf("FAIL wml_unload_all = %d: %s\n", rc, wml_last_error());
        ok = false;
    }
    wml_shutdown();
    std::printf("%s\n", ok ? "хост: пример отработал" : "хост: есть отказы");
    return ok ? 0 : 1;
}
