// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: LicenseRef-WmLoader-1.0

// Сверка обоих вендоренных BLAKE3 с официальными векторами WrkMine
// (tests/vectors/blake3-test-vectors.txt: вход длины N — байты (i % 251)).
//
// Проверяем две реализации сразу:
//   * upstream C из native/third_party/blake3 (её использует ядро для общих хешей);
//   * копию из WrkMine native/third_party/wrkmine_blake3 (ею считаются abi_hash/binary_hash
//     в .wmMeta — она обязана совпадать с компилятором байт в байт).
//
// Расхождение любой из них с вектором — провал: значит хеши меты перестанут сходиться.

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include <blake3.h>   // upstream C API (native/third_party/blake3)

// Копия WrkMine объявляется вручную, чтобы два одноимённых заголовка не конфликтовали.
namespace wm {
using Hash32 = std::array<std::uint8_t, 32>;
Hash32 blake3(const std::uint8_t* data, std::size_t size);
std::string hex(const Hash32& hash);
}  // namespace wm

namespace {

std::string hexBytes(const std::uint8_t* bytes, std::size_t length) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(length * 2);
    for (std::size_t i = 0; i < length; ++i) {
        out.push_back(digits[bytes[i] >> 4]);
        out.push_back(digits[bytes[i] & 0xF]);
    }
    return out;
}

std::vector<std::uint8_t> feed(std::size_t length) {
    std::vector<std::uint8_t> data(length);
    for (std::size_t i = 0; i < length; ++i) data[i] = static_cast<std::uint8_t>(i % 251);
    return data;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: wmlo_blake3_vectors <blake3-test-vectors.txt>\n");
        return 2;
    }
    std::ifstream file(argv[1]);
    if (!file) {
        std::printf("FAIL не читается файл векторов: %s\n", argv[1]);
        return 2;
    }

    int checked = 0;
    int failures = 0;
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        const std::size_t space = line.find(' ');
        if (space == std::string::npos) continue;
        const std::size_t length = static_cast<std::size_t>(std::stoul(line.substr(0, space)));
        std::size_t start = space;
        while (start < line.size() && (line[start] == ' ' || line[start] == '\t')) ++start;
        std::string expected = line.substr(start);
        while (!expected.empty() && (expected.back() == '\r' || expected.back() == ' ')) {
            expected.pop_back();
        }
        if (expected.size() != 64) continue;

        const std::vector<std::uint8_t> data = feed(length);

        blake3_hasher hasher;
        blake3_hasher_init(&hasher);
        blake3_hasher_update(&hasher, data.data(), data.size());
        std::uint8_t out[BLAKE3_OUT_LEN];
        blake3_hasher_finalize(&hasher, out, sizeof(out));
        const std::string upstream = hexBytes(out, sizeof(out));

        const wm::Hash32 mine = wm::blake3(data.data(), data.size());
        const std::string wrkmine = wm::hex(mine);

        const bool upstreamOk = upstream == expected;
        const bool wrkmineOk = wrkmine == expected;
        std::printf("len %-8zu upstream=%s wrkmine=%s\n", length,
                    upstreamOk ? "ok" : "FAIL", wrkmineOk ? "ok" : "FAIL");
        if (!upstreamOk) {
            std::printf("  ожидалось %s\n  upstream  %s\n", expected.c_str(), upstream.c_str());
        }
        if (!wrkmineOk) {
            std::printf("  ожидалось %s\n  wrkmine   %s\n", expected.c_str(), wrkmine.c_str());
        }
        if (!upstreamOk || !wrkmineOk) ++failures;
        ++checked;
    }

    std::printf("blake3_vectors: проверено %d длин, провалов %d\n", checked, failures);
    if (checked == 0) {
        std::printf("FAIL ни одного вектора не разобрано\n");
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
