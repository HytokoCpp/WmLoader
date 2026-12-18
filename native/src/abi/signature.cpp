#include "signature.h"

#include <algorithm>
#include <cctype>

#include "abi/values.h"

namespace wml {

namespace {

std::string trim(const std::string& text) {
    std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::vector<std::string> splitTopLevel(const std::string& text, char separator) {
    std::vector<std::string> parts;
    int depth = 0;
    std::string current;
    for (char ch : text) {
        if (ch == '<' || ch == '(' || ch == '[') ++depth;
        if (ch == '>' || ch == ')' || ch == ']') --depth;
        if (ch == separator && depth == 0) {
            if (!trim(current).empty()) parts.push_back(trim(current));
            current.clear();
            continue;
        }
        current.push_back(ch);
    }
    if (!trim(current).empty()) parts.push_back(trim(current));
    return parts;
}

bool startsWith(const std::string& text, const char* prefix) {
    return text.rfind(prefix, 0) == 0;
}

enum class Class { Ok, Unsupported };

// Один тип значения -> слоты. `allowExpand` разрешает раскрытие struct по полям.
Class classify(const Meta& meta, const std::string& type, bool allowExpand,
               std::vector<char>& slots, std::string& error, int depth = 0) {
    // §1 контракта (abi/values.h): агрегаты — только указателем.
    constexpr bool aggByPointer = abi::kAggregatesByPointer;
    (void)meta.aggregatesByPointer();
    if (depth > 4) {
        error = "слишком глубокая вложенность типа: " + type;
        return Class::Unsupported;
    }
    std::string text = trim(type);
    if (text.empty()) {
        error = "пустой тип в сигнатуре";
        return Class::Unsupported;
    }
    // Примитивы.
    if (text == "i8" || text == "i16" || text == "i32" || text == "i64" ||
        text == "u8" || text == "u16" || text == "u32" || text == "u64" ||
        text == "bool" || text == "char" || text == "arena") {
        slots.push_back('I');
        return Class::Ok;
    }
    if (text == "f64") {
        slots.push_back('F');
        return Class::Ok;
    }
    if (text == "f32") {
        slots.push_back('f');
        return Class::Ok;
    }
    if (text == "str") {
        slots.push_back('I');  // указатель на байты
        slots.push_back('I');  // длина
        return Class::Ok;
    }
    if (text == "void") {
        error = "void не может быть параметром";
        return Class::Unsupported;
    }
    // Указательные формы, для которых размер не нужен.
    if (startsWith(text, "List<") || startsWith(text, "Map<") || startsWith(text, "channel<") ||
        startsWith(text, "ref<") || startsWith(text, "handle<") || text == "handle") {
        slots.push_back('I');
        return Class::Ok;
    }
    // Всё, что не поддерживаем в M1.
    if (startsWith(text, "Result<") || startsWith(text, "(") || text.find('[') != std::string::npos) {
        error = "тип `" + text + "` вне контракта M1 (агрегаты/срезы/Result не передаём)";
        return Class::Unsupported;
    }
    // Именованный тип мода.
    std::string base = text;
    bool nullable = false;
    if (!base.empty() && base.back() == '?') {
        nullable = true;
        base.pop_back();
        base = trim(base);
    }
    const MetaType* found = meta.findType(base);
    if (found == nullptr) {
        error = "тип `" + base + "` не найден в .wmMeta мода";
        return Class::Unsupported;
    }
    if (found->kind == 2 || found->kind == 3 || found->kind == 4) {  // class/interface/event
        slots.push_back('I');
        return Class::Ok;
    }
    if (found->kind == 6) {  // enum — целое базового типа
        slots.push_back('I');
        return Class::Ok;
    }
    if (found->kind == 5) {
        error = "тип `" + base + "` объявлен `native` — значения такого типа через ABI не ходят";
        return Class::Unsupported;
    }
    if (found->kind == 1) {  // struct
        if (nullable) {
            error = "`" + text + "` — тегированный nullable структуры, вне контракта M1";
            return Class::Unsupported;
        }
        (void)allowExpand;
        slots.push_back('I');  // агрегат — указатель на значение, всегда
        return Class::Ok;
    }
    error = "тип `" + text + "` неизвестного вида (kind " + std::to_string(found->kind) + ")";
    return Class::Unsupported;
}

Class classifyReturn(const Meta& meta, const std::string& type, CallPlan& out,
                     std::string& error) {
    std::string text = trim(type);
    if (text == "void") {
        out.ret = CallPlan::Ret::Void;
        return Class::Ok;
    }
    if (text == "i8" || text == "i16" || text == "i32" || text == "i64" || text == "u8" ||
        text == "u16" || text == "u32" || text == "u64" || text == "bool" ||
        text == "char" || text == "arena") {
        out.ret = CallPlan::Ret::Int;
        return Class::Ok;
    }
    if (text == "f64") {
        out.ret = CallPlan::Ret::Float64;
        return Class::Ok;
    }
    if (text == "f32") {
        out.ret = CallPlan::Ret::Float32;
        return Class::Ok;
    }
    if (text == "str") {
        error = "возврат `str` (два регистра) вне контракта M1";
        return Class::Unsupported;
    }
    if (startsWith(text, "List<") || startsWith(text, "Map<") || startsWith(text, "channel<") ||
        startsWith(text, "ref<") || startsWith(text, "handle<")) {
        out.ret = CallPlan::Ret::Int;  // указатель
        return Class::Ok;
    }
    if (startsWith(text, "Result<")) {
        error = "возврат `Result<…>` вне контракта M1 (нужен разбор раскладки)";
        return Class::Unsupported;
    }
    std::string base = text;
    if (!base.empty() && base.back() == '?') {
        base.pop_back();
        base = trim(base);
    }
    const MetaType* found = meta.findType(base);
    if (found == nullptr) {
        error = "тип результата `" + base + "` не найден в .wmMeta мода";
        return Class::Unsupported;
    }
    if (found->kind == 2 || found->kind == 3 || found->kind == 4) {
        out.ret = CallPlan::Ret::Int;  // указатель на экземпляр
        return Class::Ok;
    }
    if (found->kind == 6) {
        out.ret = CallPlan::Ret::Int;
        return Class::Ok;
    }
    // Любой агрегат возвращается через скрытый буфер (в т.ч. struct 8 байт).
    out.ret = CallPlan::Ret::Sret;
    out.sretSize = found->size == 0 ? 8 : found->size;
    out.sretAlign = found->align == 0 ? 8 : found->align;
    return Class::Ok;
}

}  // namespace

bool buildCallPlan(const Meta& meta, const std::string& signature, bool needsSelf,
                   CallPlan& out, std::string& error) {
    out = CallPlan{};
    out.needsSelf = needsSelf;
    std::string text = trim(signature);
    if (text.empty()) {
        // Сигнатуры нет (например, wm_init/wm_unload) — план «void()».
        out.ret = CallPlan::Ret::Void;
        if (needsSelf) out.slots.push_back('I');
        return true;
    }
    std::size_t arrow = text.find("->");
    if (arrow == std::string::npos) {
        error = "в сигнатуре нет `->`: " + text;
        return false;
    }
    std::string params = trim(text.substr(0, arrow));
    std::string result = trim(text.substr(arrow + 2));
    if (params.size() < 2 || params.front() != '(' || params.back() != ')') {
        error = "параметры сигнатуры не в скобках: " + params;
        return false;
    }
    std::vector<std::string> items =
        splitTopLevel(params.substr(1, params.size() - 2), ',');

    std::vector<char> paramSlots;
    for (const std::string& item : items) {
        if (classify(meta, item, true, paramSlots, error) != Class::Ok) return false;
    }
    if (classifyReturn(meta, result, out, error) != Class::Ok) return false;

    // Порядок аргументов в IR: [sret-буфер], [self], params…
    if (out.ret == CallPlan::Ret::Sret) out.slots.push_back('I');
    if (needsSelf) out.slots.push_back('I');
    out.slots.insert(out.slots.end(), paramSlots.begin(), paramSlots.end());
    return true;
}

}  // namespace wml
