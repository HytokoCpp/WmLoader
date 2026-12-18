// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "wml_internal.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "blake3.h"                    // upstream CC0 (стандартный BLAKE3)
#include "blake3_wrkmine.h"  // семантика компилятора WrkMine
#include "wmloader/wml_api.h"

namespace fs = std::filesystem;

namespace wml {

namespace {
thread_local std::string gError;
int defaultLogLevel() {
    const char* env = std::getenv("WML_LOG");
    if (env == nullptr || env[0] == '\0') return static_cast<int>(LogLevel::Info);
    if (std::strcmp(env, "debug") == 0) return static_cast<int>(LogLevel::Debug);
    if (std::strcmp(env, "warn") == 0) return static_cast<int>(LogLevel::Warn);
    if (std::strcmp(env, "error") == 0) return static_cast<int>(LogLevel::Error);
    return static_cast<int>(LogLevel::Info);
}
int gLogLevel = defaultLogLevel();
void (*gLogSink)(int, const char*) = nullptr;
}  // namespace

Hash32 blake3(const std::uint8_t* data, std::size_t size) {
    blake3_hasher hasher;
    blake3_hasher_init(&hasher);
    blake3_hasher_update(&hasher, data, size);
    Hash32 out{};
    blake3_hasher_finalize(&hasher, out.data(), out.size());
    return out;
}

Hash32 blake3(const std::string& text) {
    return blake3(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
}

Hash32 wmCompatibleBlake3(const std::uint8_t* data, std::size_t size) {
    wm::Hash32 digest = wm::blake3(data, size);
    Hash32 out{};
    std::memcpy(out.data(), digest.data(), out.size());
    return out;
}

void setError(const std::string& text) { gError = text; }
const std::string& lastError() { return gError; }

int32_t fail(int32_t code, const std::string& text) {
    gError = text;
    log(LogLevel::Warn, text);
    return code;
}

void setLogLevel(int level) { gLogLevel = level; }
void setLogSink(void (*sink)(int level, const char* line)) { gLogSink = sink; }

void log(LogLevel level, const std::string& text) {
    if (static_cast<int>(level) < gLogLevel) return;
    std::string line = "[wmloader] ";
    switch (level) {
        case LogLevel::Debug: line += "dbg: "; break;
        case LogLevel::Info: line += "inf: "; break;
        case LogLevel::Warn: line += "WRN: "; break;
        case LogLevel::Error: line += "ERR: "; break;
    }
    line += text;
    if (gLogSink != nullptr) {
        gLogSink(static_cast<int>(level), line.c_str());
        return;
    }
    std::fprintf(stderr, "%s\n", line.c_str());
}

bool fileExists(const std::string& path) {
    std::error_code ec;
    return fs::exists(path, ec);
}

bool isDirectory(const std::string& path) {
    std::error_code ec;
    return fs::is_directory(path, ec);
}

std::string pathJoin(const std::string& a, const std::string& b) {
    if (b.empty()) return a;
    if (!b.empty() && b[0] == '/') return b;
    if (a.empty()) return b;
    if (a.back() == '/') return a + b;
    return a + "/" + b;
}

std::string parentDir(const std::string& path) {
    fs::path p(path);
    return p.parent_path().string();
}

std::string fileName(const std::string& path) { return fs::path(path).filename().string(); }

std::string fileStem(const std::string& path) { return fs::path(path).stem().string(); }

int64_t fileSize(const std::string& path) {
    std::error_code ec;
    auto size = fs::file_size(path, ec);
    return ec ? -1 : static_cast<int64_t>(size);
}

bool readFileBytes(const std::string& path, std::vector<std::uint8_t>& out,
                   std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "не читается " + path;
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    std::string text = buffer.str();
    out.assign(text.begin(), text.end());
    return true;
}

bool readFile(const std::string& path, std::string& out, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "не читается " + path;
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    out = buffer.str();
    return true;
}

bool writeFileAtomic(const std::string& path, const std::string& bytes, std::string& error) {
    std::error_code ec;
    fs::path parent = fs::path(path).parent_path();
    if (!parent.empty()) {
        fs::create_directories(parent, ec);
        if (ec) {
            error = "не создан каталог " + parent.string();
            return false;
        }
    }
    std::string temporary = path + ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "не записывается " + temporary;
            return false;
        }
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) {
            error = "не записан " + temporary;
            return false;
        }
    }
    fs::rename(temporary, path, ec);
    if (ec) {
        error = "не переименован " + temporary;
        return false;
    }
    return true;
}

std::string sourceFingerprint(const std::string& text) {
    // Вырезаем комментарии, сохраняя строковые литералы как есть.
    std::string stripped;
    stripped.reserve(text.size());
    enum State { Code, Line, Block, Str, Chr } state = Code;
    for (std::size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        char next = i + 1 < text.size() ? text[i + 1] : '\0';
        switch (state) {
            case Code:
                if (c == '/' && next == '/') {
                    state = Line;
                    ++i;
                } else if (c == '/' && next == '*') {
                    state = Block;
                    ++i;
                } else if (c == '"') {
                    state = Str;
                    stripped.push_back(c);
                } else if (c == '\'') {
                    state = Chr;
                    stripped.push_back(c);
                } else {
                    stripped.push_back(c);
                }
                break;
            case Line:
                if (c == '\n') {
                    state = Code;
                    stripped.push_back(c);
                }
                break;
            case Block:
                if (c == '*' && next == '/') {
                    state = Code;
                    ++i;
                    stripped.push_back('\n');
                } else if (c == '\n') {
                    stripped.push_back('\n');
                }
                break;
            case Str:
            case Chr:
                stripped.push_back(c);
                if (c == '\\' && i + 1 < text.size()) {
                    stripped.push_back(text[++i]);
                } else if ((state == Str && c == '"') || (state == Chr && c == '\'')) {
                    state = Code;
                }
                break;
        }
    }
    // Нормализация строк: хвостовые пробелы и повторные пустые строки не значимы.
    std::vector<std::string> lines;
    std::string current;
    for (char c : stripped) {
        if (c != '\n') {
            current.push_back(c);
            continue;
        }
        std::size_t last = current.find_last_not_of(" \t\r");
        lines.push_back(last == std::string::npos ? std::string() : current.substr(0, last + 1));
        current.clear();
    }
    if (!current.empty()) {
        std::size_t last = current.find_last_not_of(" \t\r");
        lines.push_back(last == std::string::npos ? std::string() : current.substr(0, last + 1));
    }
    std::string normalized;
    bool previousBlank = false;
    for (const std::string& line : lines) {
        if (line.empty()) {
            if (previousBlank) continue;
            previousBlank = true;
        } else {
            previousBlank = false;
        }
        normalized += line;
        normalized += '\n';
    }
    while (!normalized.empty() && normalized.back() == '\n') normalized.pop_back();
    return normalized;
}

}  // namespace wml
