// SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
// SPDX-License-Identifier: LicenseRef-WmLoader-1.0

#include "json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace wmprofile {

namespace {

class Parser {
public:
    Parser(const std::string& text, std::string& error) : text_(text), error_(error) {}

    Json parse() {
        skipSpace();
        Json value = parseValue();
        if (error_.empty()) {
            skipSpace();
            if (pos_ != text_.size()) fail("мусор после значения");
        }
        return value;
    }

private:
    void fail(const std::string& message) {
        if (error_.empty()) {
            error_ = message + " (позиция " + std::to_string(pos_) + ")";
        }
    }

    void skipSpace() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool literal(const char* word) {
        const std::size_t length = std::char_traits<char>::length(word);
        if (text_.compare(pos_, length, word) != 0) return false;
        pos_ += length;
        return true;
    }

    Json parseValue() {
        skipSpace();
        if (pos_ >= text_.size()) {
            fail("неожиданный конец файла");
            return Json();
        }
        const char c = text_[pos_];
        if (c == '{') return parseObject();
        if (c == '[') return parseArray();
        if (c == '"') return Json::string(parseString());
        if (c == 't') {
            if (literal("true")) return Json::boolean(true);
            fail("ожидалось true");
            return Json();
        }
        if (c == 'f') {
            if (literal("false")) return Json::boolean(false);
            fail("ожидалось false");
            return Json();
        }
        if (c == 'n') {
            if (literal("null")) return Json::null();
            fail("ожидалось null");
            return Json();
        }
        return parseNumber();
    }

    Json parseObject() {
        Json object = Json::object();
        ++pos_;  // {
        skipSpace();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            return object;
        }
        while (true) {
            skipSpace();
            if (pos_ >= text_.size() || text_[pos_] != '"') {
                fail("ожидался ключ объекта");
                return object;
            }
            const std::string key = parseString();
            skipSpace();
            if (pos_ >= text_.size() || text_[pos_] != ':') {
                fail("ожидалось ':'");
                return object;
            }
            ++pos_;
            object.set(key, parseValue());
            skipSpace();
            if (pos_ < text_.size() && text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < text_.size() && text_[pos_] == '}') {
                ++pos_;
                return object;
            }
            fail("ожидалась ',' или '}'");
            return object;
        }
    }

    Json parseArray() {
        Json array = Json::array();
        ++pos_;  // [
        skipSpace();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            return array;
        }
        while (true) {
            array.push(parseValue());
            skipSpace();
            if (pos_ < text_.size() && text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < text_.size() && text_[pos_] == ']') {
                ++pos_;
                return array;
            }
            fail("ожидалась ',' или ']'");
            return array;
        }
    }

    std::string parseString() {
        std::string out;
        ++pos_;  // "
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') return out;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos_ >= text_.size()) break;
            const char escape = text_[pos_++];
            switch (escape) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    if (pos_ + 4 > text_.size()) {
                        fail("обрезанный \\u");
                        return out;
                    }
                    unsigned code = 0;
                    for (int i = 0; i < 4; ++i) {
                        code = code * 16 + static_cast<unsigned>(std::strtoul(
                                               text_.substr(pos_ + i, 1).c_str(), nullptr, 16));
                    }
                    pos_ += 4;
                    // Суррогатные пары не нужны: в профилях лаунчеров только ASCII/кириллица
                    // через UTF-8 напрямую, но одиночный \u тоже поддержим.
                    if (code < 0x80) {
                        out.push_back(static_cast<char>(code));
                    } else if (code < 0x800) {
                        out.push_back(static_cast<char>(0xC0 | (code >> 6)));
                        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                    } else {
                        out.push_back(static_cast<char>(0xE0 | (code >> 12)));
                        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                    }
                    break;
                }
                default:
                    fail("неизвестная escape-последовательность");
                    return out;
            }
        }
        fail("незакрытая строка");
        return out;
    }

    Json parseNumber() {
        const std::size_t start = pos_;
        if (pos_ < text_.size() && (text_[pos_] == '-' || text_[pos_] == '+')) ++pos_;
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if ((c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' || c == '+' ||
                c == '-') {
                ++pos_;
            } else {
                break;
            }
        }
        if (start == pos_) {
            fail("ожидалось значение");
            return Json();
        }
        const std::string raw = text_.substr(start, pos_ - start);
        return Json::numberRaw(raw);
    }

    const std::string& text_;
    std::string& error_;
    std::size_t pos_ = 0;
};

void escapeTo(const std::string& text, std::string& out) {
    out.push_back('"');
    for (const char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buffer[8];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", c);
                    out += buffer;
                } else {
                    out.push_back(c);
                }
        }
    }
    out.push_back('"');
}

}  // namespace

Json Json::boolean(bool value) {
    Json json;
    json.type_ = Type::Bool;
    json.bool_ = value;
    return json;
}

Json Json::number(double value) {
    Json json;
    json.type_ = Type::Number;
    json.number_ = value;
    json.raw_.clear();
    return json;
}

Json Json::numberRaw(const std::string& text) {
    Json json;
    json.type_ = Type::Number;
    json.raw_ = text;
    json.number_ = std::strtod(text.c_str(), nullptr);
    return json;
}

Json Json::string(const std::string& value) {
    Json json;
    json.type_ = Type::String;
    json.string_ = value;
    return json;
}

Json Json::array() {
    Json json;
    json.type_ = Type::Array;
    return json;
}

Json Json::object() {
    Json json;
    json.type_ = Type::Object;
    return json;
}

std::int64_t Json::asInt() const {
    if (type_ == Type::Number) return static_cast<std::int64_t>(number_);
    if (type_ == Type::Bool) return bool_ ? 1 : 0;
    return 0;
}

const Json& Json::at(const std::string& key) const {
    static const Json kNull;
    for (const auto& member : members_) {
        if (member.first == key) return member.second;
    }
    return kNull;
}

bool Json::has(const std::string& key) const {
    for (const auto& member : members_) {
        if (member.first == key) return true;
    }
    return false;
}

Json& Json::set(const std::string& key, Json value) {
    for (auto& member : members_) {
        if (member.first == key) {
            member.second = std::move(value);
            return member.second;
        }
    }
    members_.emplace_back(key, std::move(value));
    return members_.back().second;
}

Json& Json::push(Json value) {
    items_.push_back(std::move(value));
    return items_.back();
}

std::size_t Json::size() const {
    return type_ == Type::Array ? items_.size() : members_.size();
}

void Json::dumpTo(std::string& out, int indent, int depth) const {
    const std::string pad(static_cast<std::size_t>(indent) * static_cast<std::size_t>(depth), ' ');
    const std::string padInner(static_cast<std::size_t>(indent) *
                                   static_cast<std::size_t>(depth + 1),
                               ' ');
    switch (type_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += bool_ ? "true" : "false"; break;
        case Type::Number:
            if (!raw_.empty()) {
                out += raw_;
            } else {
                char buffer[64];
                if (std::fabs(number_ - static_cast<double>(static_cast<std::int64_t>(number_))) <
                        1e-9 &&
                    std::fabs(number_) < 9e15) {
                    std::snprintf(buffer, sizeof(buffer), "%lld",
                                  static_cast<long long>(number_));
                } else {
                    std::snprintf(buffer, sizeof(buffer), "%.17g", number_);
                }
                out += buffer;
            }
            break;
        case Type::String: escapeTo(string_, out); break;
        case Type::Array:
            if (items_.empty()) {
                out += "[]";
                break;
            }
            out += "[\n";
            for (std::size_t i = 0; i < items_.size(); ++i) {
                out += padInner;
                items_[i].dumpTo(out, indent, depth + 1);
                if (i + 1 < items_.size()) out += ',';
                out += '\n';
            }
            out += pad + "]";
            break;
        case Type::Object:
            if (members_.empty()) {
                out += "{}";
                break;
            }
            out += "{\n";
            for (std::size_t i = 0; i < members_.size(); ++i) {
                out += padInner;
                escapeTo(members_[i].first, out);
                out += ": ";
                members_[i].second.dumpTo(out, indent, depth + 1);
                if (i + 1 < members_.size()) out += ',';
                out += '\n';
            }
            out += pad + "}";
            break;
    }
}

std::string Json::dump(int indent) const {
    std::string out;
    dumpTo(out, indent, 0);
    out.push_back('\n');
    return out;
}

Json Json::parse(const std::string& text, std::string& error) {
    Parser parser(text, error);
    Json value = parser.parse();
    if (!error.empty()) return Json();
    return value;
}

}  // namespace wmprofile
