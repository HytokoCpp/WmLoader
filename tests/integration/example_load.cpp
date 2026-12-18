// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: LicenseRef-WmLoader-1.0

// Пример из examples/mod грузится настоящим ядром: wml_load_all → проверка .wmMeta →
// dlopen → wm_init, затем wm_unload_all. Ничего игрового не нужно — проверяем, что пример
// не макет, а мод, который загрузчик принимает.

#include <cstdio>
#include <cstring>

#include <wmloader/wml_api.h>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: wmlo_example_load <mods-dir>\n");
        return 2;
    }
    const int32_t loaded = wml_load_all(argv[1], nullptr, WML_LOAD_VERIFY);
    if (loaded != WML_OK) {
        std::printf("FAIL wml_load_all(%s) = %d: %s\n", argv[1], static_cast<int>(loaded),
                    wml_last_error());
        return 1;
    }
    const int32_t count = wml_mod_count();
    std::printf("загружено модов: %d\n", static_cast<int>(count));
    int ok = 0;
    for (int32_t i = 0; i < count; ++i) {
        wml_mod_info info{};
        if (wml_mod_get(i, &info) != WML_OK) continue;
        std::printf("  %s  %s  status=%d  abi=%s\n", info.mod_name, info.library,
                    static_cast<int>(info.status), info.abi_hash);
        if (info.status == WML_MOD_LOADED) ++ok;
    }
    const int32_t unloaded = wml_unload_all();
    if (unloaded != WML_OK) {
        std::printf("FAIL wml_unload_all = %d: %s\n", static_cast<int>(unloaded),
                    wml_last_error());
        return 1;
    }
    if (ok < 1) {
        std::printf("FAIL ни один мод не загрузился\n");
        return 1;
    }
    std::printf("пример загружен и выгружен: %d мод(ов)\n", ok);
    return 0;
}
