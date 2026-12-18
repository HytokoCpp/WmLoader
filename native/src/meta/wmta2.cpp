// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "wmta2.h"

#include <cstring>

namespace wml {

namespace {

constexpr std::uint32_t kMaxCount = 1u << 20;      // защита от мусорных счётчиков
constexpr std::uint32_t kMaxString = 1u << 20;     // 1 МиБ на строку
constexpr std::uint16_t kMinFormatVersion = 2;
constexpr std::uint16_t kMaxFormatVersion = 4;

struct Reader {
    const std::uint8_t* data;
    std::size_t size;
    std::size_t pos = 0;
    std::string error;

    bool need(std::size_t bytes) {
        if (pos + bytes > size) {
            if (error.empty()) error = "файл усечён на смещении " + std::to_string(pos);
            return false;
        }
        return true;
    }
    std::uint16_t u16() {
        if (!need(2)) return 0;
        std::uint16_t v = static_cast<std::uint16_t>(data[pos]) |
                          (static_cast<std::uint16_t>(data[pos + 1]) << 8);
        pos += 2;
        return v;
    }
    std::uint32_t u32() {
        if (!need(4)) return 0;
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(data[pos + i]) << (8 * i);
        pos += 4;
        return v;
    }
    std::uint64_t u64() {
        if (!need(8)) return 0;
        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(data[pos + i]) << (8 * i);
        pos += 8;
        return v;
    }
    std::uint8_t byte() {
        if (!need(1)) return 0;
        return data[pos++];
    }
    std::string str() {
        std::uint32_t len = u32();
        if (!error.empty()) return std::string();
        if (len > kMaxString) {
            if (error.empty()) error = "слишком длинная строка в .wmMeta";
            return std::string();
        }
        if (!need(len)) return std::string();
        std::string value(reinterpret_cast<const char*>(data + pos), len);
        pos += len;
        return value;
    }
    Hash32 hash() {
        Hash32 out{};
        if (!need(32)) return out;
        std::memcpy(out.data(), data + pos, 32);
        pos += 32;
        return out;
    }
    bool count(std::uint32_t& out) {
        out = u32();
        if (!error.empty()) return false;
        if (out > kMaxCount) {
            error = "неправдоподобный счётчик записей в .wmMeta: " + std::to_string(out);
            return false;
        }
        return true;
    }
};

}  // namespace

const MetaType* Meta::findType(const std::string& query) const {
    for (const MetaType& type : types) {
        if (type.fqn == query || type.name() == query) return &type;
    }
    for (const MetaType& type : types) {
        if (type.fqn.size() > query.size() &&
            type.fqn.compare(type.fqn.size() - query.size(), query.size(), query) == 0) {
            return &type;
        }
    }
    return nullptr;
}

const MetaFunc* Meta::findFunc(const std::string& symbol) const {
    for (const MetaFunc& func : funcs) {
        if (func.symbol == symbol) return &func;
    }
    return nullptr;
}

bool parseMeta(const std::uint8_t* data, std::size_t size, Meta& out, std::string& error) {
    Reader r{data, size, 0, std::string()};
    if (size < 12 || std::memcmp(data, "WMTA", 4) != 0) {
        error = "нет сигнатуры WMTA";
        return false;
    }
    r.pos = 4;
    out.formatVersion = r.u16();
    if (out.formatVersion < kMinFormatVersion || out.formatVersion > kMaxFormatVersion) {
        error = "формат .wmMeta " + std::to_string(out.formatVersion) +
                ", поддерживаются 2, 3 и 4: мод собран другой версией компилятора — "
                "пересоберите его WrkMine 1.1.1 или новее";
        return false;
    }
    out.compiler = r.u16();
    out.flags = r.u32();
    out.target = r.str();
    out.library = r.str();
    if (out.formatVersion >= 3) out.modName = r.str();
    // Неизвестный бит в `flags` — отказ: иначе новая схема компилятора будет
    // молча проигнорирована и мы разъедемся с ним по контракту.
    {
        constexpr std::uint32_t kKnown = 0x3u | 0xFF00u;  // биты 0, 1 и 8..15
        std::uint32_t unknown = out.flags & ~kKnown;
        if (unknown != 0) {
            int bit = 0;
            while (bit < 32 && (unknown & (1u << bit)) == 0) ++bit;
            error = "неизвестный бит " + std::to_string(bit) +
                    " в flags (0x" + std::to_string(out.flags) +
                    "): мета собрана компилятором новее, чем поддерживает загрузчик "
                    "(схема загрузчика: биты 0, 1 и 8..15)";
            return false;
        }
    }
    out.abiHash = r.hash();
    out.binaryHash = r.hash();
    // Наличие native-хвоста задаётся битом 1 flags (или fmt=4 из промежуточной
    // ветки компилятора).
    const bool nativeFuncs = (out.flags & 2u) != 0 || out.formatVersion >= 4;

    std::uint32_t count = 0;
    if (!r.count(count)) { error = r.error; return false; }
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string name = r.str();
        std::string version = r.str();
        if (!r.error.empty()) { error = r.error; return false; }
        if (name.empty()) continue;
        out.packageName = name;
        out.packageVersion = version;
    }

    if (!r.count(count)) { error = r.error; return false; }
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string pkg = r.str();
        std::string range = r.str();
        if (!r.error.empty()) { error = r.error; return false; }
        out.requiresList.emplace_back(pkg, range);
    }
    if (!r.count(count)) { error = r.error; return false; }
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string pkg = r.str();
        std::string version = r.str();
        if (!r.error.empty()) { error = r.error; return false; }
        out.provides.emplace_back(pkg, version);
    }

    if (!r.count(count)) { error = r.error; return false; }
    for (std::uint32_t i = 0; i < count; ++i) {
        MetaResolved resolved;
        resolved.pkg = r.str();
        resolved.range = r.str();
        resolved.resolvedVersion = r.str();
        resolved.abiHash = r.hash();
        std::uint32_t symbols = 0;
        if (!r.count(symbols)) { error = r.error; return false; }
        for (std::uint32_t s = 0; s < symbols; ++s) resolved.symbols.push_back(r.str());
        if (!r.error.empty()) { error = r.error; return false; }
        out.resolved.push_back(std::move(resolved));
    }

    if (!r.count(count)) { error = r.error; return false; }
    for (std::uint32_t i = 0; i < count; ++i) {
        MetaType type;
        type.kind = r.u32();
        type.fqn = r.str();
        type.size = r.u64();
        type.align = r.u64();
        type.instanceSize = r.u64();
        type.flags = r.str();
        std::uint32_t fields = 0;
        if (!r.count(fields)) { error = r.error; return false; }
        for (std::uint32_t f = 0; f < fields; ++f) {
            MetaField field;
            field.name = r.str();
            field.type = r.str();
            field.offset = r.u64();
            field.size = r.u64();
            type.fields.push_back(std::move(field));
        }
        std::uint32_t members = 0;
        if (!r.count(members)) { error = r.error; return false; }
        for (std::uint32_t m = 0; m < members; ++m) type.members.push_back(r.str());
        std::uint32_t slots = 0;
        if (!r.count(slots)) { error = r.error; return false; }
        for (std::uint32_t s = 0; s < slots; ++s) type.vtable.push_back(r.str());
        if (!r.error.empty()) { error = r.error; return false; }
        out.types.push_back(std::move(type));
    }

    if (!r.count(count)) { error = r.error; return false; }
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string name = r.str();
        std::string value = r.str();
        if (!r.error.empty()) { error = r.error; return false; }
        out.consts.emplace_back(name, value);
    }

    if (!r.count(count)) { error = r.error; return false; }
    for (std::uint32_t i = 0; i < count; ++i) {
        MetaFunc func;
        func.symbol = r.str();
        func.signature = r.str();
        func.effects = r.str();
        func.names = r.str();
        func.isResult = r.byte() != 0;
        // Хвост native-полей в записи `funcs`: бит 1 `flags` (§11.2 WrkMine
        // v1.1.1+). Промежуточная ветка компилятора писала их без бита при
        // fmt=4 — такой файл тоже читаем.
        if (nativeFuncs) {
            func.kind = static_cast<std::int32_t>(r.u32());
            func.cSymbol = r.str();
            func.library = r.str();
        }
        if (!r.error.empty()) { error = r.error; return false; }
        out.funcs.push_back(std::move(func));
    }

    if (!r.count(count)) { error = r.error; return false; }
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string fqn = r.str();
        std::uint32_t slots = 0;
        if (!r.count(slots)) { error = r.error; return false; }
        std::vector<std::string> list;
        for (std::uint32_t s = 0; s < slots; ++s) list.push_back(r.str());
        if (!r.error.empty()) { error = r.error; return false; }
        out.vtables.emplace_back(fqn, std::move(list));
    }

    if (!r.count(count)) { error = r.error; return false; }
    for (std::uint32_t i = 0; i < count; ++i) {
        MetaEvent event;
        event.fqn = r.str();
        event.on = r.str();
        event.prio = static_cast<std::int32_t>(r.u32());
        event.cancel = r.byte() != 0;
        event.handler = r.str();
        event.effects = r.str();
        if (!r.error.empty()) { error = r.error; return false; }
        out.events.push_back(std::move(event));
    }

    out.trailer = r.hash();
    if (!r.error.empty()) { error = r.error; return false; }
    // Целостность: порядок — сначала «нет лишних байт», затем сверка трейлера.
    if (out.trailer != out.abiHash) {
        error = "трейлер не совпадает с abi_hash — файл .wmMeta повреждён или правлен";
        return false;
    }
    if (r.pos != size) {
        error = "лишние байты после trailer: " + std::to_string(size - r.pos);
        return false;
    }
    out.bytes = r.pos;
    return true;
}

bool readMeta(const std::string& path, Meta& out, std::string& error) {
    std::vector<std::uint8_t> bytes;
    if (!readFileBytes(path, bytes, error)) return false;
    return parseMeta(bytes.data(), bytes.size(), out, error);
}

}  // namespace wml
