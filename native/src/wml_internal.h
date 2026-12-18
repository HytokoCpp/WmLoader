// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Внутренние общие объявления нативного ядра. Наружу (в Java/тесты) уходит
// только include/wmloader/wml_api.h.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace wml {

using Hash32 = std::array<std::uint8_t, 32>;

inline std::string hex(const Hash32& hash) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (std::uint8_t byte : hash) {
        out.push_back(digits[byte >> 4]);
        out.push_back(digits[byte & 0x0F]);
    }
    return out;
}

inline std::string hex(const std::uint8_t* data, std::size_t size) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        out.push_back(digits[data[i] >> 4]);
        out.push_back(digits[data[i] & 0x0F]);
    }
    return out;
}

// Стандартный BLAKE3 (third_party/blake3).
Hash32 blake3(const std::uint8_t* data, std::size_t size);
Hash32 blake3(const std::string& text);

// Семантика хеша компилятора WrkMine (см. src/meta/wmcompat_hash.h).
Hash32 wmCompatibleBlake3(const std::uint8_t* data, std::size_t size);

// ── последняя ошибка (на поток) ──────────────────────────────────────────
void setError(const std::string& text);
const std::string& lastError();
int32_t fail(int32_t code, const std::string& text);

// ── журнал ───────────────────────────────────────────────────────────────
enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };
void setLogLevel(int level);
void setLogSink(void (*sink)(int level, const char* line));
void log(LogLevel level, const std::string& text);

// ── файлы ────────────────────────────────────────────────────────────────
bool readFile(const std::string& path, std::string& out, std::string& error);
bool readFileBytes(const std::string& path, std::vector<std::uint8_t>& out,
                   std::string& error);
bool writeFileAtomic(const std::string& path, const std::string& bytes, std::string& error);
bool fileExists(const std::string& path);
bool isDirectory(const std::string& path);
std::string pathJoin(const std::string& a, const std::string& b);
std::string parentDir(const std::string& path);
std::string fileName(const std::string& path);
std::string fileStem(const std::string& path);
int64_t fileSize(const std::string& path);

// «Значимый» отпечаток исходника WrkMine-мода: комментарии вырезаны, хвостовые
// пробелы и повторные пустые строки нормализованы. Нужен, чтобы правка
// комментария не пересобирала мод.
std::string sourceFingerprint(const std::string& text);

}  // namespace wml
