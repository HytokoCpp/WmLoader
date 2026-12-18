// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Строгая проверка `.wmMeta` (WMTA/2) в тестах (отчёт WMLO-5, §4.1 T3, §4.5).
//
// Зачем свой ридер, если есть `wrkmine meta --dump`: dump печатает не все поля, а
// `readMetaFile` компилятора не проверяет ни трейлер, ни полное потребление файла —
// усечённая мета принимается как валидная (проверено, §4.5). Тест обязан ловить это
// до того, как файл попадёт в загрузчик.
//
// Выход: строки key=value для скрипта, код 0 — файл валиден, 1 — отказ (строка WM4001).

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr std::uint32_t kMaxString = 1u << 20;   // 1 МиБ на строку — с запасом
constexpr std::uint32_t kMaxCount = 1u << 20;    // 1M записей таблицы — с запасом

struct Reader {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    std::size_t pos = 0;
    std::string error;

    bool need(std::size_t count) {
        if (!error.empty()) return false;
        if (count > size || pos > size - count) {
            error = "усечённая таблица: нужно " + std::to_string(count) + " байт с offset " +
                    std::to_string(pos) + ", в файле " + std::to_string(size);
            return false;
        }
        return true;
    }

    std::uint16_t u16() {
        if (!need(2)) return 0;
        std::uint16_t value = static_cast<std::uint16_t>(data[pos]) |
                              static_cast<std::uint16_t>(data[pos + 1] << 8);
        pos += 2;
        return value;
    }

    std::uint32_t u32() {
        if (!need(4)) return 0;
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(data[pos + i]) << (8 * i);
        pos += 4;
        return value;
    }

    std::uint64_t u64() {
        if (!need(8)) return 0;
        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i) value |= static_cast<std::uint64_t>(data[pos + i]) << (8 * i);
        pos += 8;
        return value;
    }

    std::string str() {
        std::uint32_t length = u32();
        if (!error.empty()) return {};
        if (length > kMaxString) {
            error = "недопустимая длина строки: " + std::to_string(length);
            return {};
        }
        if (!need(length)) return {};
        std::string value(reinterpret_cast<const char*>(data + pos), length);
        pos += length;
        return value;
    }

    bool hash(std::uint8_t out[32]) {
        if (!need(32)) return false;
        std::memcpy(out, data + pos, 32);
        pos += 32;
        return true;
    }

    bool count(std::uint32_t& out) {
        out = u32();
        if (!error.empty()) return false;
        if (out > kMaxCount) {
            error = "недопустимое число записей: " + std::to_string(out);
            return false;
        }
        return true;
    }
};

std::string hex(const std::uint8_t* bytes, std::size_t length) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(length * 2);
    for (std::size_t i = 0; i < length; ++i) {
        out.push_back(digits[bytes[i] >> 4]);
        out.push_back(digits[bytes[i] & 0xF]);
    }
    return out;
}

int refuse(const std::string& reason) {
    std::printf("WM4001: %s\n", reason.c_str());
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: wmlo_meta_check <file.wmMeta>\n");
        return 2;
    }
    std::ifstream file(argv[1], std::ios::binary);
    if (!file) return refuse(std::string("файл не читается: ") + argv[1]);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    const std::string bytes = buffer.str();
    if (bytes.size() < 12) {
        return refuse("файл короче заголовка WMTA/2 (" + std::to_string(bytes.size()) + " байт)");
    }
    if (bytes.compare(0, 4, "WMTA") != 0) return refuse("нет сигнатуры WMTA");

    Reader reader;
    reader.data = reinterpret_cast<const std::uint8_t*>(bytes.data());
    reader.size = bytes.size();
    reader.pos = 4;

    const std::uint16_t format = reader.u16();
    // 2 — WMTA/2 (до появления имени мода в шапке), 3 — WMTA/3 (имя мода).
    if (reader.error.empty() && format != 2 && format != 3) {
        return refuse("неподдерживаемая версия формата: " + std::to_string(format) +
                      " (поддерживаются 3 — текущий контракт, и 2 — старые сборки)");
    }
    const std::uint16_t compiler = reader.u16();
    const std::uint32_t flags = reader.u32();
    const std::size_t offsetTarget = reader.pos;
    const std::string target = reader.str();
    const std::size_t offsetLibrary = reader.pos;
    const std::string library = reader.str();
    std::string modName;
    std::size_t offsetMod = 0;
    if (format >= 3) {
        offsetMod = reader.pos;
        modName = reader.str();
    }
    const std::size_t offsetAbi = reader.pos;
    std::uint8_t abi[32] = {0};
    std::uint8_t binary[32] = {0};
    reader.hash(abi);
    const std::size_t offsetBinary = reader.pos;
    reader.hash(binary);
    const std::size_t offsetTables = reader.pos;

    // table 1: packages
    std::uint32_t packages = 0;
    reader.count(packages);
    std::string packageName;
    std::string packageVersion;
    for (std::uint32_t i = 0; reader.error.empty() && i < packages; ++i) {
        packageName = reader.str();
        packageVersion = reader.str();
    }
    // table 2: requires
    std::uint32_t requiresCount = 0;
    reader.count(requiresCount);
    for (std::uint32_t i = 0; reader.error.empty() && i < requiresCount; ++i) {
        reader.str();
        reader.str();
    }
    // table 3: provides
    std::uint32_t providesCount = 0;
    reader.count(providesCount);
    for (std::uint32_t i = 0; reader.error.empty() && i < providesCount; ++i) {
        reader.str();
        reader.str();
    }
    // table 4: resolved dependencies
    std::uint32_t resolvedCount = 0;
    reader.count(resolvedCount);
    for (std::uint32_t i = 0; reader.error.empty() && i < resolvedCount; ++i) {
        reader.str();
        reader.str();
        reader.str();
        std::uint8_t dependencyAbi[32] = {0};
        reader.hash(dependencyAbi);
        std::uint32_t symbols = 0;
        reader.count(symbols);
        for (std::uint32_t s = 0; reader.error.empty() && s < symbols; ++s) reader.str();
    }
    // table 5: types
    std::uint32_t typesCount = 0;
    reader.count(typesCount);
    for (std::uint32_t i = 0; reader.error.empty() && i < typesCount; ++i) {
        reader.u32();
        reader.str();
        reader.u64();
        reader.u64();
        reader.u64();
        reader.str();
        std::uint32_t fields = 0;
        reader.count(fields);
        for (std::uint32_t f = 0; reader.error.empty() && f < fields; ++f) {
            reader.str();
            reader.str();
            reader.u64();
            reader.u64();
        }
        std::uint32_t members = 0;
        reader.count(members);
        for (std::uint32_t m = 0; reader.error.empty() && m < members; ++m) reader.str();
        std::uint32_t slots = 0;
        reader.count(slots);
        for (std::uint32_t s = 0; reader.error.empty() && s < slots; ++s) reader.str();
    }
    // table 6: consts
    std::uint32_t constsCount = 0;
    reader.count(constsCount);
    for (std::uint32_t i = 0; reader.error.empty() && i < constsCount; ++i) {
        reader.str();
        reader.str();
    }
    // table 7: funcs. При бите 1 в flags записи несут хвост native-маркера:
    // kind (u32), cSymbol (str), library (str) — см. CHANGELOG, «Контракт .wmMeta».
    const bool extendedFuncs = (flags & 2u) != 0;
    std::uint32_t funcsCount = 0;
    reader.count(funcsCount);
    struct FuncTail {
        std::uint32_t kind = 0;
        std::string cSymbol;
        std::string library;
    };
    std::vector<FuncTail> funcTails;
    for (std::uint32_t i = 0; reader.error.empty() && i < funcsCount; ++i) {
        reader.str();
        reader.str();
        reader.str();
        reader.str();
        if (!reader.need(1)) break;
        ++reader.pos;
        if (extendedFuncs) {
            FuncTail tail;
            tail.kind = reader.u32();
            tail.cSymbol = reader.str();
            tail.library = reader.str();
            funcTails.push_back(tail);
        }
    }
    // table 8: vtables
    std::uint32_t vtablesCount = 0;
    reader.count(vtablesCount);
    for (std::uint32_t i = 0; reader.error.empty() && i < vtablesCount; ++i) {
        reader.str();
        std::uint32_t slots = 0;
        reader.count(slots);
        for (std::uint32_t s = 0; reader.error.empty() && s < slots; ++s) reader.str();
    }
    // table 9: events
    std::uint32_t eventsCount = 0;
    reader.count(eventsCount);
    for (std::uint32_t i = 0; reader.error.empty() && i < eventsCount; ++i) {
        reader.str();
        reader.str();
        reader.u32();
        if (!reader.need(1)) break;
        ++reader.pos;
        reader.str();
        reader.str();
    }

    if (!reader.error.empty()) return refuse(reader.error);

    // Трейлер: те же 32 байта abi_hash, что и в заголовке, и файл должен кончиться ровно здесь.
    if (reader.size - reader.pos != 32) {
        return refuse("длина не совпадает с таблицами: хвост " +
                      std::to_string(reader.size - reader.pos) + " байт вместо 32");
    }
    std::uint8_t trailer[32] = {0};
    reader.hash(trailer);
    if (std::memcmp(trailer, abi, 32) != 0) {
        return refuse(std::string("трейлер не совпадает с abi_hash: ") +
                      hex(trailer, 32).substr(0, 16) + "… != " + hex(abi, 32).substr(0, 16) + "…");
    }

    std::printf("format=WMTA/%u\n", static_cast<unsigned>(format));
    std::printf("compiler=%u.%u\n", static_cast<unsigned>(compiler >> 8),
                static_cast<unsigned>(compiler & 0xFF));
    std::printf("flags=%u\n", flags);
    // Бит 0 — агрегаты передаются указателем; без него мод собирали до ABI v1.1.0
    // и вызывать его по текущему контракту нельзя.
    std::printf("aggregates_by_pointer=%s\n", (flags & 1u) != 0 ? "yes" : "no");
    if (format == 2) {
        std::printf("warning=WMTA/2: формат до имени мода в шапке, читается для старых сборок\n");
    }
    std::printf("offset.target=%zu\n", offsetTarget);
    std::printf("offset.library=%zu\n", offsetLibrary);
    if (format >= 3) std::printf("offset.mod=%zu\n", offsetMod);
    std::printf("offset.abi=%zu\n", offsetAbi);
    std::printf("offset.binary=%zu\n", offsetBinary);
    std::printf("offset.tables=%zu\n", offsetTables);
    std::printf("target=%s\n", target.c_str());
    std::printf("library=%s\n", library.c_str());
    if (format >= 3) std::printf("mod=%s\n", modName.c_str());
    std::printf("abi=%s\n", hex(abi, 32).c_str());
    std::printf("binary=%s\n", hex(binary, 32).c_str());
    std::printf("package=%s %s\n", packageName.c_str(), packageVersion.c_str());
    std::printf("types=%u\n", typesCount);
    std::printf("funcs=%u\n", funcsCount);
    std::printf("events=%u\n", eventsCount);
    std::printf("requires=%u\n", requiresCount);
    std::printf("resolved=%u\n", resolvedCount);
    std::printf("size=%zu\n", reader.size);
    std::printf("trailer=ok\n");
    std::printf("funcs_extended=%s\n", (flags & 2u) != 0 ? "yes" : "no");
    for (std::size_t i = 0; i < funcTails.size(); ++i) {
        std::printf("func[%zu].kind=%u\n", i, funcTails[i].kind);
        std::printf("func[%zu].c_symbol=%s\n", i, funcTails[i].cSymbol.c_str());
        std::printf("func[%zu].library=%s\n", i, funcTails[i].library.c_str());
    }

    if (format >= 3 && (flags & 1u) == 0) {
        std::printf("WM4001: flags=0x%x без бита aggregates-by-pointer (мод собран до ABI v1.1.0)\n",
                    flags);
        return 1;
    }
    return 0;
}
