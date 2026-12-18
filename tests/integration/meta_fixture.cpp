// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Генератор фикстур WMTA/2 для проверки строгости парсера (отчёт WMLO-5, §4.5).
//
// Не зависит от WrkMine: строит минимальный валидный манифест по формату из src/meta.cpp
// (magic, u16 format, u16 compiler, u32 flags, str target, str library, abi, binary,
// 9 таблиц, трейлер abi_hash) и его испорченные варианты.
//
// usage: wmlo_meta_fixture <valid|valid2|magic|format|format4|flags0|flags2|trailer|extrab|truncate:N> <out.wmMeta>
//   valid  — WMTA/3 (имя мода в шапке, compiler 1.0, flags с битом aggregates-by-pointer)
//   valid2 — WMTA/2 (формат до появления имени мода)
//   extrab — лишние байты после трейлера; flags0 — убрать бит aggregates-by-pointer;
//   format4 — версия формата 4; flags2 — включить зарезервированный бит 1 (extended funcs)

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {

void putU16(std::string& out, std::uint16_t value) {
    out.push_back(static_cast<char>(value & 0xFF));
    out.push_back(static_cast<char>((value >> 8) & 0xFF));
}

void putU32(std::string& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((value >> (8 * i)) & 0xFF));
}

void putU64(std::string& out, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<char>((value >> (8 * i)) & 0xFF));
}

void putStr(std::string& out, const std::string& value) {
    putU32(out, static_cast<std::uint32_t>(value.size()));
    out += value;
}

const std::uint8_t kAbi[32] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
                               0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xF0, 0x01,
                               0x12, 0x23, 0x34, 0x45, 0x56, 0x67, 0x78, 0x89,
                               0x9A, 0xAB, 0xBC, 0xCD, 0xDE, 0xEF, 0x01, 0x23};
const std::uint8_t kBinary[32] = {0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6, 0x07, 0x18,
                                  0x29, 0x3A, 0x4B, 0x5C, 0x6D, 0x7E, 0x8F, 0x90,
                                  0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6, 0x07, 0x18,
                                  0x29, 0x3A, 0x4B, 0x5C, 0x6D, 0x7E, 0x8F, 0x90};

std::string buildValid(bool withModName, bool withNativeMarker = false) {
    std::string out = "WMTA";
    putU16(out, withModName ? 3 : 2);                  // format: 3 — с именем мода
    putU16(out, withModName ? (1 << 8) | 1 : 4);       // compiler major.minor
    putU32(out, (withModName ? 1u : 0u) | (withNativeMarker ? 2u : 0u));
    // flags: бит 0 — aggregates-by-pointer, бит 1 — native-маркер в funcs
    putStr(out, "aarch64-apple-darwin27.2.0");         // target
    putStr(out, "libFixtureMod.dylib");                 // library
    if (withModName) putStr(out, "FixtureMod");        // mod
    out.append(reinterpret_cast<const char*>(kAbi), 32);
    out.append(reinterpret_cast<const char*>(kBinary), 32);

    putU32(out, 1);                                    // packages
    putStr(out, "org.wmlo.fixture");
    putStr(out, "1.0.0");

    putU32(out, 1);                                    // requires
    putStr(out, "std.io");
    putStr(out, "^1.0");

    putU32(out, 0);                                    // provides

    putU32(out, 1);                                    // resolvedRequires
    putStr(out, "std.io");
    putStr(out, "^1.0");
    putStr(out, "1.0.0");
    out.append(reinterpret_cast<const char*>(kAbi), 32);
    putU32(out, 1);
    putStr(out, "wm$std.io$Out$note (str) -> void");

    putU32(out, 1);                                    // types
    putU32(out, 1);
    putStr(out, "org.wmlo.fixture/Point");
    putU64(out, 8);
    putU64(out, 4);
    putU64(out, 8);
    putStr(out, "flat");
    putU32(out, 2);
    putStr(out, "x");
    putStr(out, "i32");
    putU64(out, 0);
    putU64(out, 4);
    putStr(out, "y");
    putStr(out, "i32");
    putU64(out, 4);
    putU64(out, 4);
    putU32(out, 1);
    putStr(out, "sum");
    putU32(out, 0);

    putU32(out, 0);                                    // consts

    putU32(out, 1);                                    // funcs
    putStr(out, "wm$org.wmlo.fixture$Point$sum");
    putStr(out, "() -> i32");
    putStr(out, "none");
    putStr(out, "");
    out.push_back(0);
    if (withNativeMarker) {
        putU32(out, 1);                                // kind=1 — native
        putStr(out, "thermo_read");                    // C-символ
        putStr(out, "thermo");                         // библиотека
    }

    putU32(out, 0);                                    // vtables

    putU32(out, 1);                                    // events
    putStr(out, "org.wmlo.fixture/OnTick");
    putStr(out, "TickEvent");
    putU32(out, 5);
    out.push_back(1);
    putStr(out, "wm$org.wmlo.fixture$OnTick$handle");
    putStr(out, "io");

    out.append(reinterpret_cast<const char*>(kAbi), 32);   // трейлер
    return out;
}

bool writeFile(const std::string& path, const std::string& data) {
    std::ofstream file(path, std::ios::binary);
    if (!file) return false;
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(file);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: wmlo_meta_fixture <valid|magic|format|trailer|truncate:N> <out>\n");
        return 2;
    }
    const std::string mode = argv[1];
    const std::string outPath = argv[2];
    const bool legacy = mode == "valid2";
    std::string data = buildValid(!legacy);

    if (mode == "valid" || mode == "valid2") {
        // как есть
    } else if (mode == "magic") {
        data.replace(0, 4, "XXXX");
    } else if (mode == "format") {
        data[4] = static_cast<char>(99);
        data[5] = static_cast<char>(0);
    } else if (mode == "format4") {
        data[4] = static_cast<char>(4);                  // u16 fmt = 4 (такого не будет, но проверим)
        data[5] = static_cast<char>(0);
    } else if (mode == "flags2") {
        // flags: бит 0 (aggregates) + бит 1 (native-маркер в funcs); к записи funcs
        // добавляется хвост kind/cSymbol/library — пересобираем файл целиком.
        data = buildValid(true, true);
    } else if (mode == "extrab") {
        data += std::string(4, '\x7f');                 // лишние байты после трейлера
    } else if (mode == "flags0") {
        data[8] = static_cast<char>(0);                  // u32 flags = 0 (бит ABI снят)
        data[9] = static_cast<char>(0);
        data[10] = static_cast<char>(0);
        data[11] = static_cast<char>(0);
    } else if (mode == "trailer") {
        data[data.size() - 1] = static_cast<char>(data[data.size() - 1] ^ 0xFF);
    } else if (mode.rfind("truncate:", 0) == 0) {
        const std::size_t length = static_cast<std::size_t>(std::stoul(mode.substr(9)));
        if (length >= data.size()) {
            std::printf("FAIL truncate:%zu >= размера файла %zu\n", length, data.size());
            return 2;
        }
        data.resize(length);
    } else {
        std::printf("FAIL неизвестный режим: %s\n", mode.c_str());
        return 2;
    }

    if (!writeFile(outPath, data)) {
        std::printf("FAIL не удалось записать %s\n", outPath.c_str());
        return 2;
    }
    std::printf("fixture %s: %zu байт\n", mode.c_str(), data.size());
    return 0;
}
