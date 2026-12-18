#include "blake3.h"

#include <cstring>
#include <vector>

namespace wm {

namespace {

constexpr std::uint32_t kIV[8] = {0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
                                  0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};

constexpr std::uint32_t kChunkStart = 1;
constexpr std::uint32_t kChunkEnd = 2;
constexpr std::uint32_t kParent = 4;
constexpr std::uint32_t kRoot = 8;

constexpr std::size_t kChunkLen = 1024;
constexpr std::size_t kBlockLen = 64;

constexpr int kPermutation[16] = {2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8};

inline std::uint32_t rotr(std::uint32_t x, int n) {
    return (x >> n) | (x << (32 - n));
}

inline void g(std::uint32_t state[16], int a, int b, int c, int d, std::uint32_t mx,
              std::uint32_t my) {
    state[a] = state[a] + state[b] + mx;
    state[d] = rotr(state[d] ^ state[a], 16);
    state[c] = state[c] + state[d];
    state[b] = rotr(state[b] ^ state[c], 12);
    state[a] = state[a] + state[b] + my;
    state[d] = rotr(state[d] ^ state[a], 8);
    state[c] = state[c] + state[d];
    state[b] = rotr(state[b] ^ state[c], 7);
}

void compress(const std::uint32_t cv[8], const std::uint32_t block[16],
              std::uint64_t counter, std::uint32_t blockLen, std::uint32_t flags,
              std::uint32_t out[16]) {
    std::uint32_t state[16];
    for (int i = 0; i < 8; ++i) state[i] = cv[i];
    for (int i = 0; i < 4; ++i) state[8 + i] = kIV[i];
    state[12] = static_cast<std::uint32_t>(counter);
    state[13] = static_cast<std::uint32_t>(counter >> 32);
    state[14] = blockLen;
    state[15] = flags;

    std::uint32_t m[16];
    for (int i = 0; i < 16; ++i) m[i] = block[i];

    for (int round = 0; round < 7; ++round) {
        g(state, 0, 4, 8, 12, m[0], m[1]);
        g(state, 1, 5, 9, 13, m[2], m[3]);
        g(state, 2, 6, 10, 14, m[4], m[5]);
        g(state, 3, 7, 11, 15, m[6], m[7]);
        g(state, 0, 5, 10, 15, m[8], m[9]);
        g(state, 1, 6, 11, 12, m[10], m[11]);
        g(state, 2, 7, 8, 13, m[12], m[13]);
        g(state, 3, 4, 9, 14, m[14], m[15]);
        if (round < 6) {
            std::uint32_t permuted[16];
            for (int i = 0; i < 16; ++i) permuted[i] = m[kPermutation[i]];
            for (int i = 0; i < 16; ++i) m[i] = permuted[i];
        }
    }
    for (int i = 0; i < 8; ++i) {
        out[i] = state[i] ^ state[i + 8];
        out[i + 8] = state[i + 8] ^ cv[i];
    }
}

void wordsFromBytes(const std::uint8_t* data, std::size_t size, std::uint32_t words[16]) {
    std::uint8_t buffer[kBlockLen] = {0};
    for (std::size_t i = 0; i < size && i < kBlockLen; ++i) buffer[i] = data[i];
    for (int i = 0; i < 16; ++i) {
        words[i] = static_cast<std::uint32_t>(buffer[4 * i]) |
                   (static_cast<std::uint32_t>(buffer[4 * i + 1]) << 8) |
                   (static_cast<std::uint32_t>(buffer[4 * i + 2]) << 16) |
                   (static_cast<std::uint32_t>(buffer[4 * i + 3]) << 24);
    }
}

struct Output {
    std::uint32_t cv[8];
    std::uint32_t block[16];
    std::uint64_t counter = 0;
    std::uint32_t blockLen = 0;
    std::uint32_t flags = 0;

    void chainingValue(std::uint32_t out[8]) const {
        std::uint32_t words[16];
        compress(cv, block, counter, blockLen, flags, words);
        for (int i = 0; i < 8; ++i) out[i] = words[i];
    }

    Hash32 rootHash() const {
        std::uint32_t words[16];
        compress(cv, block, counter, blockLen, flags | kRoot, words);
        Hash32 hash;
        for (int i = 0; i < 32; ++i) {
            hash[static_cast<std::size_t>(i)] =
                static_cast<std::uint8_t>(words[i / 4] >> (8 * (i % 4)));
        }
        return hash;
    }

    Output parent() const {
        Output out;
        for (int i = 0; i < 8; ++i) out.cv[i] = kIV[i];
        for (int i = 0; i < 8; ++i) {
            out.block[i] = block[i + 8];
            out.block[i + 8] = block[i];
        }
        out.counter = 0;
        out.blockLen = 64;
        out.flags = kParent;
        return out;
    }
};

Output parentOutput(const std::uint32_t left[8], const std::uint32_t right[8]) {
    Output out;
    for (int i = 0; i < 8; ++i) out.cv[i] = kIV[i];
    for (int i = 0; i < 8; ++i) {
        out.block[i] = left[i];
        out.block[i + 8] = right[i];
    }
    out.counter = 0;
    out.blockLen = 64;
    out.flags = kParent;
    return out;
}

std::array<std::uint32_t, 8> parentCv(const std::uint32_t left[8],
                                      const std::uint32_t right[8]) {
    Output out = parentOutput(left, right);
    std::array<std::uint32_t, 8> cv;
    out.chainingValue(cv.data());
    return cv;
}

// Output for a chunk of at most 1024 bytes. `root` decides the final flag.
Output chunkOutput(const std::uint8_t* data, std::size_t size, std::uint64_t counter) {
    Output out;
    for (int i = 0; i < 8; ++i) out.cv[i] = kIV[i];
    out.counter = counter;
    std::size_t blocks = size == 0 ? 1 : (size + kBlockLen - 1) / kBlockLen;
    for (std::size_t i = 0; i < blocks; ++i) {
        std::size_t start = i * kBlockLen;
        std::size_t len = size > start ? size - start : 0;
        if (len > kBlockLen) len = kBlockLen;
        std::uint32_t words[16];
        wordsFromBytes(data + start, len, words);
        std::uint32_t flags = 0;
        if (i == 0) flags |= kChunkStart;
        if (i + 1 == blocks) flags |= kChunkEnd;
        out.blockLen = static_cast<std::uint32_t>(len);
        out.flags = flags;
        if (i + 1 == blocks) {
            for (int k = 0; k < 16; ++k) out.block[k] = words[k];
            return out;
        }
        std::uint32_t next[8];
        compress(out.cv, words, counter, static_cast<std::uint32_t>(len), flags, next);
        for (int k = 0; k < 8; ++k) out.cv[k] = next[k];
    }
    return out;
}

std::size_t leftLen(std::size_t contentLen) {
    std::size_t fullChunks = (contentLen - 1) / kChunkLen;
    std::size_t power = 1;
    while (power * 2 <= fullChunks) power *= 2;
    return power * kChunkLen;
}

std::array<std::uint32_t, 8> chunkCv(const std::uint8_t* data, std::size_t size,
                                    std::uint64_t counter) {
    std::array<std::uint32_t, 8> cv;
    chunkOutput(data, size, counter).chainingValue(cv.data());
    return cv;
}

// CV поддерева из `chunks` полных чанков (степень двойки): каждый чанк — свой
// счётчик, родители собираются попарно. Гнать многочанковое поддерево через
// `chunkOutput` нельзя: там ровно один чанк и один счётчик.
std::array<std::uint32_t, 8> subtreeCv(const std::uint8_t* data, std::size_t chunks,
                                       std::uint64_t counter) {
    if (chunks == 1) return chunkCv(data, kChunkLen, counter);
    std::size_t half = chunks / 2;
    std::array<std::uint32_t, 8> left = subtreeCv(data, half, counter);
    std::array<std::uint32_t, 8> right =
        subtreeCv(data + half * kChunkLen, half, counter + half);
    return parentCv(left.data(), right.data());
}

}  // namespace

Hash32 blake3(const std::uint8_t* data, std::size_t size) {
    if (size <= kChunkLen) return chunkOutput(data, size, 0).rootHash();

    std::vector<std::array<std::uint32_t, 8>> stack;
    std::size_t offset = 0;
    std::size_t remaining = size;
    std::uint64_t counter = 0;    // номер следующего чанка в исходном входе

    while (remaining > kChunkLen) {
        std::size_t chunkBytes = leftLen(remaining);      // степень двойки по 1024
        std::size_t chunks = chunkBytes / kChunkLen;
        std::array<std::uint32_t, 8> cv = subtreeCv(data + offset, chunks, counter);
        offset += chunkBytes;
        remaining -= chunkBytes;
        counter += chunks;
        // Стек держит по одному CV на установленный бит счётчика собранных
        // чанков (эталонный `hasher_merge_cv_stack`): лишние вершины
        // сворачиваются в новое поддерево
        std::size_t keep = 0;
        for (std::uint64_t bits = counter; bits != 0; bits >>= 1) {
            keep += static_cast<std::size_t>(bits & 1u);
        }
        while (stack.size() > keep) {
            cv = parentCv(stack.back().data(), cv.data());
            stack.pop_back();
        }
        stack.push_back(cv);
    }

    Output out = chunkOutput(data + offset, remaining, counter);
    while (!stack.empty()) {
        std::array<std::uint32_t, 8> cv;
        out.chainingValue(cv.data());
        out = parentOutput(stack.back().data(), cv.data());
        stack.pop_back();
    }
    return out.rootHash();
}

Hash32 blake3(const std::string& text) {
    return blake3(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
}

std::string hex(const Hash32& hash) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (std::uint8_t byte : hash) {
        out.push_back(digits[byte >> 4]);
        out.push_back(digits[byte & 0x0F]);
    }
    return out;
}

bool blake3SelfTest(std::string& failure) {
    struct Vector {
        std::string input;
        std::string expected;
    };
    const std::vector<Vector> vectors = {
        {"", "af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262"},
        {"abc", "6437b3ac38465133ffb63b75273a8db548c558465d79db03fd359c6cd5bd9d85"},
    };
    for (const Vector& vector : vectors) {
        std::string actual = hex(blake3(vector.input));
        if (actual != vector.expected) {
            failure = "blake3(\"" + vector.input + "\") = " + actual + ", ожидалось " +
                      vector.expected;
            return false;
        }
    }
    return true;
}

}  // namespace wm
