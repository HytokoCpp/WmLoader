// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Кольцевой буфер JVM ↔ нативно (§5 отчёта). Раскладка байт-в-байт:
//
//  блок, выровненный на 4096:
//    +0x000  CTRL      256 B
//    +0x100  J2N_HDR   192 B (head@+0x40, tail@+0x80 — разные cache line)
//    +0x1C0  J2N_DATA  capacity (степень двойки, 64-выровнено)
//    …       N2J_HDR   192 B
//    …       N2J_DATA  capacity
//    …       REPLIES   slots × 32 B
//
//  запись: {u32 bytes; u32 kind_flags; u64 seq; payload…}, bytes кратно 8.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>

#include "wml_internal.h"

namespace wml {

struct RingConfig {
    std::uint32_t capacityJ2N = 1u << 20;
    std::uint32_t capacityN2J = 1u << 20;
    std::uint32_t maxRecord = 64u << 10;
    std::uint32_t replySlots = 256;
    std::uint32_t tickBudgetUs = 2000;
};

class Ring {
public:
    static Ring& instance();

    int32_t create(int64_t requestedBytes);
    void destroy();
    bool alive() const { return base_ != nullptr; }

    const std::uint8_t* base() const { return base_; }
    std::uint64_t totalBytes() const { return totalBytes_; }

    // JVM → нативно
    int32_t publish(std::uint32_t kind, const void* payload, std::uint32_t len,
                    std::uint64_t* outSeq);
    // нативно → JVM (внутренний producer)
    int32_t emit(std::uint32_t kind, const void* payload, std::uint32_t len,
                 std::uint64_t* outSeq);

    // Чтение записей J2N в порядке публикации; 0 — пусто.
    // Возвращает true и заполняет поля при наличии записи.
    bool nextInbound(std::uint32_t& kind, const std::uint8_t*& payload, std::uint32_t& len,
                     std::uint64_t& seq);
    void consumeInbound(std::uint32_t bytes);

    // Ответ на команду через таблицу слотов.
    int32_t reply(std::uint64_t seq, int32_t status, int32_t aux, int64_t value);
    bool takeReply(std::uint64_t seq, int32_t& status, int32_t& aux, int64_t& value);
    // Только чтение ответа: слот остаётся занятым (для «проверить статус»).
    bool peekReply(std::uint64_t seq, int32_t& status, int32_t& aux, int64_t& value) const;

    void layout(int64_t* out, int32_t words) const;
    void stats(int64_t* out, int32_t words) const;

    std::uint64_t generation() const { return generation_; }
    void setGeneration(std::uint64_t value) { generation_ = value; }
    std::uint32_t descHash() const { return descHash_; }
    // Хеши выставляются ПОСЛЕ create(), поэтому сеттеры пишут и в CTRL: иначе
    // слова 0x08/0x48 остались бы нулями (Java сверяет их строго).
    void setDescHash(std::uint32_t hash);
    void setSnapshotHash(std::uint32_t hash);

private:
    struct Cursor {
        std::uint32_t capacity = 0;
        std::uint32_t maxRecord = 0;
        std::uint64_t head = 0;  // producer
        std::uint64_t tail = 0;  // consumer
        std::uint64_t droppedRecords = 0;
        std::uint64_t droppedBytes = 0;
        std::uint64_t recordsIn = 0;
        std::uint64_t bytesIn = 0;
        std::uint64_t consumerLagMax = 0;
        std::uint32_t producerPid = 0;
        std::uint32_t consumerPid = 0;
    };

    std::uint8_t* header(int which) const;
    std::uint8_t* data(int which) const;
    std::uint32_t capacity(int which) const;
    std::uint32_t maxRecord(int which) const;
    std::uint64_t readAtomic(const std::uint8_t* at) const;
    void writeAtomic(std::uint8_t* at, std::uint64_t value);
    int32_t push(int which, std::uint32_t kind, const void* payload, std::uint32_t len,
                 std::uint64_t* outSeq);
    std::uint8_t* replySlot(std::uint64_t seq) const;

    std::uint8_t* base_ = nullptr;
    std::uint64_t totalBytes_ = 0;
    RingConfig config_;
    std::uint32_t offsets_[6] = {0, 0, 0, 0, 0, 0};  // j2nHdr, j2nData, n2jHdr, n2jData, replies, -
    std::uint64_t generation_ = 1;
    std::uint32_t descHash_ = 0;
    std::uint32_t snapshotHash_ = 0;
    std::uint64_t seqInbound_ = 0;
    std::uint64_t seqOutbound_ = 0;
};

// Хелпер кодирования payload'ов.
struct PayloadWriter {
    std::uint8_t* data;
    std::uint32_t capacity;
    std::uint32_t used = 0;
    bool full = false;
    void u32(std::uint32_t value) {
        if (used + 4 > capacity) { full = true; return; }
        std::memcpy(data + used, &value, 4);
        used += 4;
    }
    void i32(std::int32_t value) { u32(static_cast<std::uint32_t>(value)); }
    void u64(std::uint64_t value) {
        if (used + 8 > capacity) { full = true; return; }
        std::memcpy(data + used, &value, 8);
        used += 8;
    }
    void i64(std::int64_t value) { u64(static_cast<std::uint64_t>(value)); }
    void bytes(const void* src, std::uint32_t len) {
        if (used + len > capacity) { full = true; return; }
        std::memcpy(data + used, src, len);
        used += len;
    }
    void str(const char* text) {
        std::uint32_t len = text == nullptr ? 0 : static_cast<std::uint32_t>(std::strlen(text));
        u32(len);
        if (len != 0) bytes(text, len);
    }
};

struct PayloadReader {
    const std::uint8_t* data = nullptr;
    std::uint32_t size = 0;
    mutable std::uint32_t used = 0;
    mutable bool bad = false;
    std::uint32_t u32() const {
        if (used + 4 > size) { bad = true; return 0; }
        std::uint32_t v;
        std::memcpy(&v, data + used, 4);
        used += 4;
        return v;
    }
    std::int32_t i32() const { return static_cast<std::int32_t>(const_cast<PayloadReader*>(this)->u32()); }
    std::uint64_t u64() const {
        if (used + 8 > size) { bad = true; return 0; }
        std::uint64_t v;
        std::memcpy(&v, data + used, 8);
        used += 8;
        return v;
    }
    std::int64_t i64() const { return static_cast<std::int64_t>(const_cast<PayloadReader*>(this)->u64()); }
    const char* str(std::uint32_t& len) const {
        len = u32();
        if (bad || used + len > size) { bad = true; len = 0; return nullptr; }
        const char* text = reinterpret_cast<const char*>(data + used);
        used += len;
        return text;
    }
};

}  // namespace wml
