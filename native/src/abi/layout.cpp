// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "abi/layout.h"

#include <algorithm>

namespace wml {

namespace {

std::uint64_t alignUp(std::uint64_t value, std::uint64_t alignment) {
    if (alignment <= 1) return value;
    return (value + alignment - 1) / alignment * alignment;
}

std::string trim(const std::string& text) {
    std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::vector<std::string> splitArgs(const std::string& text) {
    std::vector<std::string> parts;
    int depth = 0;
    std::string current;
    for (char ch : text) {
        if (ch == '<' || ch == '(' || ch == '[') ++depth;
        if (ch == '>' || ch == ')' || ch == ']') --depth;
        if (ch == ',' && depth == 0) {
            if (!trim(current).empty()) parts.push_back(trim(current));
            current.clear();
            continue;
        }
        current.push_back(ch);
    }
    if (!trim(current).empty()) parts.push_back(trim(current));
    return parts;
}

bool primLayout(const std::string& name, ValueLayout& out) {
    struct Prim {
        const char* name;
        std::uint64_t size;
        std::uint64_t align;
        bool aggregate;
    };
    static const Prim kPrims[] = {
        {"i8", 1, 1, false},   {"u8", 1, 1, false},   {"i16", 2, 2, false},
        {"u16", 2, 2, false},  {"i32", 4, 4, false},  {"u32", 4, 4, false},
        {"char", 4, 4, false}, {"i64", 8, 8, false},  {"u64", 8, 8, false},
        {"f32", 4, 4, false},  {"f64", 8, 8, false},  {"bool", 1, 1, false},
        {"arena", 8, 8, false}, {"str", 16, 8, true},
    };
    for (const Prim& prim : kPrims) {
        if (name != prim.name) continue;
        out.known = true;
        out.size = prim.size;
        out.align = prim.align;
        out.isAggregate = prim.aggregate;
        out.fields.clear();
        if (name == "str") {
            out.fields.push_back(LayoutField{"bytes", 0, 8, 8});
            out.fields.push_back(LayoutField{"len", 8, 8, 8});
        }
        return true;
    }
    return false;
}

bool layoutOfImpl(const Meta& meta, const std::string& text, ValueLayout& out,
                  std::string& error, int depth) {
    if (depth > 6) {
        error = "слишком глубокая вложенность типа: " + text;
        return false;
    }
    std::string type = trim(text);
    if (type.empty()) {
        error = "пустой тип";
        return false;
    }
    if (primLayout(type, out)) return true;
    if (type == "void" || type == "never") {
        out.known = true;
        out.size = 0;
        out.align = 1;
        out.isAggregate = false;
        return true;
    }
    // Встроенный Fault (есть в каждом моде, объявлен в TypeSystem компилятора).
    if (type == "Fault") {
        out.known = true;
        out.size = 24;
        out.align = 8;
        out.isAggregate = true;
        out.fields = {LayoutField{"code", 0, 4, 4}, LayoutField{"text", 8, 16, 8}};
        return true;
    }
    if (type.rfind("Result<", 0) == 0) {
        std::string args = type.substr(7, type.size() - 8);
        std::vector<std::string> parts = splitArgs(args);
        if (parts.size() != 2) {
            error = "Result без двух аргументов: " + type;
            return false;
        }
        ValueLayout ok;
        ValueLayout fail;
        if (!layoutOfImpl(meta, parts[0], ok, error, depth + 1)) return false;
        if (!layoutOfImpl(meta, parts[1], fail, error, depth + 1)) return false;
        const bool hasOk = ok.size != 0;
        out = ValueLayout{};
        out.known = true;
        out.isAggregate = true;
        out.isTagged = true;
        out.tagOffset = 0;
        out.align = std::max<std::uint64_t>(1, std::max(hasOk ? ok.align : 1, fail.align));
        std::uint64_t okOffset = alignUp(1, std::max<std::uint64_t>(1, ok.align));
        std::uint64_t failOffset =
            alignUp(hasOk ? okOffset + std::max<std::uint64_t>(1, ok.size) : 1,
                    std::max<std::uint64_t>(1, fail.align));
        out.okOffset = hasOk ? okOffset : 0;
        out.failOffset = failOffset;
        out.size = alignUp(failOffset + std::max<std::uint64_t>(1, fail.size), out.align);
        if (hasOk) out.fields.push_back(LayoutField{"ok", okOffset, ok.size, ok.align});
        out.fields.push_back(LayoutField{"fail", failOffset, fail.size, fail.align});
        return true;
    }
    if (type.rfind("List<", 0) == 0 || type.rfind("Map<", 0) == 0 ||
        type.rfind("channel<", 0) == 0 || type.rfind("ref<", 0) == 0 ||
        type.rfind("handle<", 0) == 0 || type == "handle") {
        out = ValueLayout{};
        out.known = true;
        out.isPointer = true;
        out.isReference = true;
        out.isAggregate = false;
        out.size = 8;
        out.align = 8;
        return true;
    }
    if (type.front() == '(') {
        // кортеж (A, B) или значение-функция (A) -> R
        std::size_t close = type.rfind(')');
        if (close != std::string::npos && type.find("->", close) != std::string::npos) {
            out = ValueLayout{};
            out.known = true;
            out.size = 16;  // {fn, ctx}
            out.align = 8;
            out.isAggregate = true;
            out.fields = {LayoutField{"fn", 0, 8, 8}, LayoutField{"ctx", 8, 8, 8}};
            return true;
        }
        std::string inner = type.substr(1, close == std::string::npos ? type.size() - 1 : close - 1);
        std::uint64_t offset = 0;
        std::uint64_t maxAlign = 1;
        out = ValueLayout{};
        out.known = true;
        out.isAggregate = true;
        for (const std::string& part : splitArgs(inner)) {
            ValueLayout member;
            if (!layoutOfImpl(meta, part, member, error, depth + 1)) return false;
            std::uint64_t align = std::max<std::uint64_t>(1, member.align);
            offset = alignUp(offset, align);
            out.fields.push_back(
                LayoutField{"_" + std::to_string(out.fields.size()), offset, member.size, align});
            offset += std::max<std::uint64_t>(1, member.size);
            maxAlign = std::max(maxAlign, align);
        }
        out.align = maxAlign;
        out.size = alignUp(std::max<std::uint64_t>(offset, 1), maxAlign);
        return true;
    }
    // Массив T[N] / срез T[].
    if (type.back() == ']') {
        std::size_t open = type.rfind('[');
        if (open != std::string::npos) {
            std::string inner = type.substr(0, open);
            std::string countText = type.substr(open + 1, type.size() - open - 2);
            ValueLayout element;
            if (!layoutOfImpl(meta, inner, element, error, depth + 1)) return false;
            out = ValueLayout{};
            out.known = true;
            out.isAggregate = true;
            out.align = std::max<std::uint64_t>(1, element.align);
            if (trim(countText).empty()) {
                out.size = 16;  // срез: {ptr, len}
                out.fields = {LayoutField{"ptr", 0, 8, 8}, LayoutField{"len", 8, 8, 8}};
            } else {
                std::uint64_t count = std::strtoull(countText.c_str(), nullptr, 10);
                out.size = alignUp(std::max<std::uint64_t>(1, element.size) * count, out.align);
            }
            return true;
        }
    }
    // T? — указательные типы остаются указателем, остальные тегируются.
    if (type.back() == '?') {
        std::string inner = trim(type.substr(0, type.size() - 1));
        ValueLayout base;
        if (!layoutOfImpl(meta, inner, base, error, depth + 1)) return false;
        out = ValueLayout{};
        out.known = true;
        if (base.isReference) {
            // `class/event/List/Map/channel/ref/handle?` — тот же указатель, null = 0.
            out.isPointer = true;
            out.isReference = true;
            out.isAggregate = false;
            out.size = 8;
            out.align = 8;
            return true;
        }
        out.isAggregate = true;
        out.isTagged = true;
        out.tagOffset = 0;
        out.align = std::max<std::uint64_t>(1, base.align);
        out.okOffset = alignUp(1, out.align);
        out.size = alignUp(out.okOffset + std::max<std::uint64_t>(1, base.size), out.align);
        out.fields = {LayoutField{"value", out.okOffset, base.size, out.align}};
        return true;
    }
    // Именованный тип мода.
    const MetaType* found = meta.findType(type);
    if (found == nullptr) {
        error = "тип `" + type + "` не найден в .wmMeta мода";
        return false;
    }
    out = ValueLayout{};
    out.known = true;
    if (found->kind == 2 || found->kind == 4 || found->kind == 3) {
        out.isPointer = true;
        out.isReference = true;
        out.isAggregate = false;
        out.size = 8;
        out.align = 8;
        return true;
    }
    if (found->kind == 6) {  // enum — целое базового типа
        out.size = found->size == 0 ? 4 : found->size;
        out.align = found->align == 0 ? 4 : found->align;
        out.isAggregate = false;
        return true;
    }
    out.isAggregate = true;
    out.size = found->size;
    out.align = found->align == 0 ? 1 : found->align;
    for (const MetaField& field : found->fields) {
        out.fields.push_back(LayoutField{field.name, field.offset, field.size, 1});
    }
    return true;
}

}  // namespace

bool layoutOf(const Meta& meta, const std::string& typeText, ValueLayout& out,
              std::string& error) {
    out = ValueLayout{};
    return layoutOfImpl(meta, typeText, out, error, 0);
}

}  // namespace wml
