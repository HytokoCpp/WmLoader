// SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
// SPDX-License-Identifier: LicenseRef-WmLoader-1.0

#include "sha1.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

namespace wmprofile {

namespace {

std::uint32_t rol(std::uint32_t value, int count) {
    return (value << count) | (value >> (32 - count));
}

void processBlock(const std::uint8_t* block, std::uint32_t* state, std::uint64_t& total) {
    std::uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
        w[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24) |
               (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
               (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
               static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 80; ++i) {
        w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }
    std::uint32_t a = state[0];
    std::uint32_t b = state[1];
    std::uint32_t c = state[2];
    std::uint32_t d = state[3];
    std::uint32_t e = state[4];
    for (int i = 0; i < 80; ++i) {
        std::uint32_t f = 0;
        std::uint32_t k = 0;
        if (i < 20) {
            f = (b & c) | ((~b) & d);
            k = 0x5A827999;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDC;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6;
        }
        const std::uint32_t temp = rol(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rol(b, 30);
        b = a;
        a = temp;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    total += 64;
}

}  // namespace

std::string sha1Hex(const std::string& bytes) {
    std::uint32_t state[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    std::uint64_t total = 0;

    const std::uint8_t* data = reinterpret_cast<const std::uint8_t*>(bytes.data());
    std::size_t length = bytes.size();
    std::size_t offset = 0;
    while (length - offset >= 64) {
        processBlock(data + offset, state, total);
        offset += 64;
    }

    std::vector<std::uint8_t> tail(data + offset, data + length);
    const std::uint64_t bitLength = static_cast<std::uint64_t>(bytes.size()) * 8;
    tail.push_back(0x80);
    while (tail.size() % 64 != 56) tail.push_back(0);
    for (int i = 7; i >= 0; --i) {
        tail.push_back(static_cast<std::uint8_t>((bitLength >> (i * 8)) & 0xFF));
    }
    for (std::size_t i = 0; i < tail.size(); i += 64) {
        processBlock(tail.data() + i, state, total);
    }

    char out[41];
    std::snprintf(out, sizeof(out), "%08x%08x%08x%08x%08x", state[0], state[1], state[2],
                  state[3], state[4]);
    return std::string(out);
}

bool sha1File(const std::string& path, std::string& hex, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "файл не читается: " + path;
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    const std::string bytes = buffer.str();
    hex = sha1Hex(bytes);
    return true;
}

}  // namespace wmprofile
