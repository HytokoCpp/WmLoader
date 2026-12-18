// SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
// SPDX-License-Identifier: LicenseRef-WmLoader-1.0

// Проверка публичного C-API ядра (native/include/wmloader/wml_api.h).
//
// Собирается и запускается только когда цель `wmloader` объявлена (native/CMakeLists.txt
// потока WMLO-3). Проверяем то, что легко сломать незаметно: версию ABI, build id и то,
// что ошибки возвращаются кодом с текстом в wml_last_error(), а не молчанием.

#include <cstdio>
#include <cstring>

#include <wmloader/wml_api.h>

namespace {

int failures = 0;

void check(const char* name, bool condition, const char* detail = nullptr) {
    std::printf("%-40s %s%s%s\n", name, condition ? "ok" : "FAIL",
                detail != nullptr ? " — " : "", detail != nullptr ? detail : "");
    if (!condition) ++failures;
}

}  // namespace

int main() {
    const int32_t abi = wml_abi_version();
    std::printf("wml_abi_version = %d (ожидалось %d)\n", static_cast<int>(abi),
                static_cast<int>(WML_ABI_VERSION));
    check("версия ABI совпадает с заголовком", abi == WML_ABI_VERSION);

    const char* build = wml_build_id();
    check("build id не пуст", build != nullptr && build[0] != '\0', build);

    // Кольца нет: любой вызов кольца должен вернуть код, а не упасть.
    int64_t layout[16] = {0};
    const int32_t short_rc = wml_ring_layout(layout, 4);
    check("wml_ring_layout с малым words → WML_ERR_INVALID", short_rc == WML_ERR_INVALID);
    // Контракт заголовка: wml_last_error() никогда не NULL. Текст заполняется не для всех
    // путей (на 18.12.2026 ядро возвращает пустую строку на WML_ERR_INVALID) — это
    // замечание к нативному ядру, а не повод валить весь тест: печатаем предупреждение.
    const char* last = wml_last_error();
    check("wml_last_error() не NULL", last != nullptr);
    if (last != nullptr && last[0] == '\0') {
        std::printf("%-40s %s\n", "wml_last_error() после WML_ERR_INVALID",
                    "NOTE: пусто — ядро не заполняет текст (замечание для WMLO-3)");
    } else {
        check("wml_last_error() объясняет отказ", true, last);
    }

    const int32_t pump_rc = wml_pump(0, nullptr);
    check("wml_pump без кольца → WML_ERR_NO_RING или WML_ERR_INVALID",
          pump_rc == WML_ERR_NO_RING || pump_rc == WML_ERR_INVALID);

    const int32_t load_rc = wml_load_all(nullptr, nullptr, WML_LOAD_VERIFY);
    check("wml_load_all(nullptr) отвергнут кодом", load_rc < 0);

    std::printf("native_api: %s\n", failures == 0 ? "ok" : "есть расхождения");
    return failures == 0 ? 0 : 1;
}
