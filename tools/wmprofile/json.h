// SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
// SPDX-License-Identifier: LicenseRef-WmLoader-1.0

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace wmprofile {

// Минимальный JSON: объект хранит порядок ключей (нужен для читаемых профилей и
// стабильного диффа), числа — как есть текстом, чтобы не терять точность sha1/size.
class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() = default;
    static Json null() { return Json(); }
    static Json boolean(bool value);
    static Json number(double value);
    static Json numberRaw(const std::string& text);
    static Json string(const std::string& value);
    static Json array();
    static Json object();

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isObject() const { return type_ == Type::Object; }
    bool isArray() const { return type_ == Type::Array; }
    bool isString() const { return type_ == Type::String; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isBool() const { return type_ == Type::Bool; }

    bool asBool() const { return bool_; }
    double asNumber() const { return number_; }
    std::int64_t asInt() const;
    const std::string& asString() const { return string_; }

    const std::vector<Json>& items() const { return items_; }
    const std::vector<std::pair<std::string, Json>>& members() const { return members_; }

    // Объект: значение по ключу или Null.
    const Json& at(const std::string& key) const;
    bool has(const std::string& key) const;
    Json& set(const std::string& key, Json value);
    // Массив: добавить элемент.
    Json& push(Json value);
    std::size_t size() const;

    std::string dump(int indent = 2) const;

    // Разбор; при ошибке возвращает Null и заполняет error.
    static Json parse(const std::string& text, std::string& error);

private:
    void dumpTo(std::string& out, int indent, int depth) const;

    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string raw_;      // исходный текст числа
    std::string string_;
    std::vector<Json> items_;
    std::vector<std::pair<std::string, Json>> members_;
};

}  // namespace wmprofile
