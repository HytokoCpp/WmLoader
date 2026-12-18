// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

#include "ring.h"

#include <cstdlib>
#include <unistd.h>

#include "wmloader/wml_api.h"

namespace wml {

namespace {

constexpr std::uint32_t kMagic = 0x31524D57;  // "WMR1"
constexpr std::uint32_t kCtrlBytes = 256;
constexpr std::uint32_t kHdrBytes = 192;
constexpr std::uint32_t kHeadOff = 0x40;
constexpr std::uint32_t kTailOff = 0x80;
constexpr std::uint32_t kRecordHeader = 16;
constexpr std::uint32_t kAlign = 4096;
constexpr std::uint32_t kReplySlotBytes = 32;

std::uint32_t alignUp(std::uint32_t value, std::uint32_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

bool isPowerOfTwo(std::uint32_t value) { return value != 0 && (value & (value - 1)) == 0; }

void storeU32(std::uint8_t* at, std::uint32_t value) { std::memcpy(at, &value, 4); }
void storeU64(std::uint8_t* at, std::uint64_t value) { std::memcpy(at, &value, 8); }
std::uint32_t loadU32(const std::uint8_t* at) {
    std::uint32_t value;
    std::memcpy(&value, at, 4);
    return value;
}

}  // namespace

Ring& Ring::instance() {
    static Ring ring;
    return ring;
}

std::uint8_t* Ring::header(int which) const { return base_ + offsets_[which == 0 ? 0 : 2]; }
std::uint8_t* Ring::data(int which) const { return base_ + offsets_[which == 0 ? 1 : 3]; }

std::uint32_t Ring::capacity(int which) const { return loadU32(header(which) + 0x00); }
std::uint32_t Ring::maxRecord(int which) const { return loadU32(header(which) + 0x04); }

std::uint64_t Ring::readAtomic(const std::uint8_t* at) const {
    auto* value = const_cast<std::uint64_t*>(reinterpret_cast<const std::uint64_t*>(at));
    return __atomic_load_n(value, __ATOMIC_ACQUIRE);
}

void Ring::writeAtomic(std::uint8_t* at, std::uint64_t value) {
    auto* target = reinterpret_cast<std::uint64_t*>(at);
    __atomic_store_n(target, value, __ATOMIC_RELEASE);
}

int32_t Ring::create(int64_t requestedBytes) {
    if (base_ != nullptr) return fail(WML_ERR_EXISTS, "кольцо уже создано");
    RingConfig config;
    if (requestedBytes > 0) {
        // Делим запрошенный объём примерно пополам, приводим к степени двойки.
        std::uint64_t half = static_cast<std::uint64_t>(requestedBytes) / 2;
        std::uint32_t cap = 1u << 16;
        while (static_cast<std::uint64_t>(cap) * 2 <= half && cap < (32u << 20)) cap *= 2;
        config.capacityJ2N = cap;
        config.capacityN2J = cap;
    }
    if (!isPowerOfTwo(config.capacityJ2N) || config.capacityJ2N < 4096 ||
        config.capacityJ2N > (32u << 20)) {
        return fail(WML_ERR_INVALID, "некорректная ёмкость кольца");
    }
    if (config.maxRecord * 8 > config.capacityJ2N) {
        config.maxRecord = config.capacityJ2N / 8;
    }
    if (config.replySlots == 0 || (config.replySlots & (config.replySlots - 1)) != 0) {
        return fail(WML_ERR_INVALID, "replySlots должен быть степенью двойки");
    }

    std::uint32_t j2nHdr = kCtrlBytes;
    std::uint32_t j2nData = j2nHdr + kHdrBytes;
    std::uint32_t n2jHdr = j2nData + config.capacityJ2N;
    std::uint32_t n2jData = n2jHdr + kHdrBytes;
    std::uint32_t replies = n2jData + config.capacityN2J;
    std::uint32_t total = alignUp(replies + config.replySlots * kReplySlotBytes, kAlign);

    void* block = nullptr;
    if (posix_memalign(&block, kAlign, total) != 0 || block == nullptr) {
        return fail(WML_ERR_INTERNAL, "не удалось выделить блок кольца");
    }
    std::memset(block, 0, total);
    base_ = static_cast<std::uint8_t*>(block);
    totalBytes_ = total;
    config_ = config;
    offsets_[0] = j2nHdr;
    offsets_[1] = j2nData;
    offsets_[2] = n2jHdr;
    offsets_[3] = n2jData;
    offsets_[4] = replies;

    // CTRL
    std::uint8_t* ctrl = base_;
    storeU32(ctrl + 0x00, kMagic);
    storeU32(ctrl + 0x04, (1u << 0));  // layoutVersion = 1, flags: bit0 LE
    storeU32(ctrl + 0x08, descHash_);
    storeU32(ctrl + 0x0C, total);
    storeU32(ctrl + 0x10, j2nHdr);
    storeU32(ctrl + 0x14, config.capacityJ2N);
    storeU32(ctrl + 0x18, n2jHdr);
    storeU32(ctrl + 0x1C, config.capacityN2J);
    storeU32(ctrl + 0x20, replies);
    storeU32(ctrl + 0x24, config.replySlots);
    storeU32(ctrl + 0x28, config.maxRecord);
    storeU32(ctrl + 0x2C, config.tickBudgetUs);
    storeU64(ctrl + 0x30, generation_);
    storeU64(ctrl + 0x38, 0);  // coreBuildId заполняет ядро при инициализации
    storeU64(ctrl + 0x40, static_cast<std::uint64_t>(getpid()));
    storeU32(ctrl + 0x48, snapshotHash_);  // хеш схемы снимка мира

    for (int which = 0; which < 2; ++which) {
        std::uint8_t* hdr = header(which);
        storeU32(hdr + 0x00, which == 0 ? config.capacityJ2N : config.capacityN2J);
        storeU32(hdr + 0x04, config.maxRecord);
    }
    log(LogLevel::Info, "кольцо создано: " + std::to_string(total) + " байт, данные J2N @" +
                            std::to_string(j2nData) + ", N2J @" + std::to_string(n2jData));
    return WML_OK;
}

void Ring::destroy() {
    if (base_ == nullptr) return;
    std::free(base_);
    base_ = nullptr;
    totalBytes_ = 0;
}

int32_t Ring::push(int which, std::uint32_t kind, const void* payload, std::uint32_t len,
                   std::uint64_t* outSeq) {
    if (base_ == nullptr) return fail(WML_ERR_NO_RING, "кольцо не создано");
    std::uint32_t cap = capacity(which);
    std::uint32_t maxRec = maxRecord(which);
    if (len > maxRec - kRecordHeader) {
        return fail(WML_ERR_TOO_LARGE, "запись " + std::to_string(len) +
                                           " больше maxRecord " + std::to_string(maxRec));
    }
    std::uint32_t bytes = kRecordHeader + ((len + 7) & ~7u);
    std::uint8_t* hdr = header(which);
    std::uint8_t* buf = data(which);
    std::uint64_t head = readAtomic(hdr + kHeadOff);
    std::uint64_t tail = readAtomic(hdr + kTailOff);
    std::uint64_t used = head - tail;
    if (used + bytes > cap) {
        std::uint64_t dropped = readAtomic(hdr + 0x18) + 1;
        writeAtomic(hdr + 0x18, dropped);
        writeAtomic(hdr + 0x20, readAtomic(hdr + 0x20) + bytes);
        return fail(WML_ERR_BACKPRESSURE, "кольцо полно");
    }
    std::uint32_t offset = static_cast<std::uint32_t>(head & (cap - 1));
    // Маркер переноса, если запись не влезает в хвост. Формат маркера — тот же
    // заголовок записи: {u32 bytes = остаток до конца; u32 kind_flags = PAD; u64 0}.
    if (offset + bytes > cap) {
        std::uint32_t gap = cap - offset;
        if (gap < kRecordHeader) {
            head += gap;  // хвост уже, чем заголовок маркера — просто перепрыгиваем
            offset = 0;
        } else {
            std::uint32_t markerKind = static_cast<std::uint32_t>(WML_KIND_PAD);
            std::uint64_t zero64 = 0;
            std::memcpy(buf + offset + 0, &gap, 4);
            std::memcpy(buf + offset + 4, &markerKind, 4);
            std::memcpy(buf + offset + 8, &zero64, 8);
            head += gap;
            offset = 0;
        }
        if (used + gap + bytes > cap) {
            // Места всё равно нет — откатываем маркер.
            head -= gap;
            writeAtomic(hdr + 0x18, readAtomic(hdr + 0x18) + 1);
            return fail(WML_ERR_BACKPRESSURE, "кольцо полно (после маркера переноса)");
        }
    }
    std::uint64_t seq = (which == 0 ? ++seqInbound_ : ++seqOutbound_);
    std::uint32_t kindFlags = (kind & 0xFFFFu) | 0u;
    std::memcpy(buf + offset + 0, &bytes, 4);
    std::memcpy(buf + offset + 4, &kindFlags, 4);
    std::memcpy(buf + offset + 8, &seq, 8);
    if (len != 0 && payload != nullptr) {
        std::memcpy(buf + offset + kRecordHeader, payload, len);
    }
    if (bytes > len + kRecordHeader) {
        std::memset(buf + offset + kRecordHeader + len, 0, bytes - len - kRecordHeader);
    }
    writeAtomic(hdr + kHeadOff, head + bytes);
    writeAtomic(hdr + 0x28, readAtomic(hdr + 0x28) + 1);  // recordsIn
    writeAtomic(hdr + 0x30, readAtomic(hdr + 0x30) + bytes);
    if (outSeq != nullptr) *outSeq = seq;
    return WML_OK;
}

int32_t Ring::publish(std::uint32_t kind, const void* payload, std::uint32_t len,
                      std::uint64_t* outSeq) {
    return push(0, kind, payload, len, outSeq);
}

int32_t Ring::emit(std::uint32_t kind, const void* payload, std::uint32_t len,
                   std::uint64_t* outSeq) {
    return push(1, kind, payload, len, outSeq);
}

bool Ring::nextInbound(std::uint32_t& kind, const std::uint8_t*& payload, std::uint32_t& len,
                       std::uint64_t& seq) {
    if (base_ == nullptr) return false;
    std::uint8_t* hdr = header(0);
    std::uint32_t cap = capacity(0);
    std::uint64_t head = readAtomic(hdr + kHeadOff);
    std::uint64_t tail = readAtomic(hdr + kTailOff);
    if (head == tail) return false;
    if (head - tail > cap) {
        // потребитель отстал больше ёмкости — состояние испорчено, выравниваем
        writeAtomic(hdr + kTailOff, head);
        return fail(WML_ERR_STATE, "счётчики кольца J2N разошлись");
    }
    std::uint32_t offset = static_cast<std::uint32_t>(tail & (cap - 1));
    std::uint32_t bytes = loadU32(data(0) + offset);
    std::uint16_t rawKind = 0;
    std::memcpy(&rawKind, data(0) + offset + 4, 2);
    if (rawKind == static_cast<std::uint16_t>(WML_KIND_PAD)) {
        // маркер переноса: перепрыгиваем остаток линии, байт — в самом маркере
        std::uint32_t gap = bytes != 0 ? bytes : (cap - offset);
        writeAtomic(hdr + kTailOff, tail + gap);
        return nextInbound(kind, payload, len, seq);
    }
    if (bytes < kRecordHeader || bytes > cap || offset + bytes > cap) {
        writeAtomic(hdr + kTailOff, head);
        return fail(WML_ERR_STATE, "битая запись в кольце J2N");
    }
    kind = rawKind;
    std::memcpy(&seq, data(0) + offset + 8, 8);
    payload = data(0) + offset + kRecordHeader;
    len = bytes - kRecordHeader;
    return true;
}

void Ring::consumeInbound(std::uint32_t bytes) {
    if (base_ == nullptr) return;
    std::uint8_t* hdr = header(0);
    std::uint64_t tail = readAtomic(hdr + kTailOff);
    writeAtomic(hdr + kTailOff, tail + bytes);
}

std::uint8_t* Ring::replySlot(std::uint64_t seq) const {
    if (base_ == nullptr || config_.replySlots == 0) return nullptr;
    std::uint32_t index = static_cast<std::uint32_t>(seq) & (config_.replySlots - 1);
    return base_ + offsets_[4] + index * kReplySlotBytes;
}

int32_t Ring::reply(std::uint64_t seq, int32_t status, int32_t aux, int64_t value) {
    std::uint8_t* slot = replySlot(seq);
    if (slot == nullptr) return fail(WML_ERR_NO_RING, "кольцо не создано");
    std::memcpy(slot + 0x08, &status, 4);
    std::memcpy(slot + 0x0C, &aux, 4);
    std::memcpy(slot + 0x10, &value, 8);
    writeAtomic(slot + 0x00, seq);
    return WML_OK;
}

bool Ring::peekReply(std::uint64_t seq, int32_t& status, int32_t& aux, int64_t& value) const {
    std::uint8_t* slot = replySlot(seq);
    if (slot == nullptr) return false;
    if (readAtomic(slot + 0x00) != seq) return false;
    std::memcpy(&status, slot + 0x08, 4);
    std::memcpy(&aux, slot + 0x0C, 4);
    std::memcpy(&value, slot + 0x10, 8);
    return true;
}

bool Ring::takeReply(std::uint64_t seq, int32_t& status, int32_t& aux, int64_t& value) {
    std::uint8_t* slot = replySlot(seq);
    if (slot == nullptr) return false;
    if (readAtomic(slot + 0x00) != seq) return false;
    std::memcpy(&status, slot + 0x08, 4);
    std::memcpy(&aux, slot + 0x0C, 4);
    std::memcpy(&value, slot + 0x10, 8);
    writeAtomic(slot + 0x00, 0);
    return true;
}

void Ring::setDescHash(std::uint32_t hash) {
    descHash_ = hash;
    if (base_ != nullptr) storeU32(base_ + 0x08, hash);
}

void Ring::setSnapshotHash(std::uint32_t hash) {
    snapshotHash_ = hash;
    if (base_ != nullptr) storeU32(base_ + 0x48, hash);
}

void Ring::layout(int64_t* out, int32_t words) const {
    int64_t values[14] = {0};
    if (base_ != nullptr) {
        values[0] = offsets_[0] + kHeadOff;
        values[1] = offsets_[0] + kTailOff;
        values[2] = config_.capacityJ2N;
        values[3] = config_.capacityJ2N - 1;
        values[4] = offsets_[1];
        values[5] = config_.capacityN2J;
        values[6] = config_.capacityN2J - 1;
        values[7] = offsets_[3];
        values[8] = offsets_[4];
        values[9] = config_.replySlots;
        values[10] = config_.maxRecord;
        values[11] = 1;  // layoutVersion
        values[12] = descHash_;
        values[13] = static_cast<int64_t>(totalBytes_);
    }
    for (int32_t i = 0; i < words && i < 14; ++i) out[i] = values[i];
}

void Ring::stats(int64_t* out, int32_t words) const {
    int64_t values[8] = {0};
    if (base_ != nullptr) {
        const std::uint8_t* j2n = header(0);
        const std::uint8_t* n2j = header(1);
        std::uint64_t j2nHead = readAtomic(j2n + kHeadOff);
        std::uint64_t j2nTail = readAtomic(j2n + kTailOff);
        std::uint64_t n2jHead = readAtomic(n2j + kHeadOff);
        std::uint64_t n2jTail = readAtomic(n2j + kTailOff);
        values[0] = static_cast<int64_t>(readAtomic(j2n + 0x18));
        values[1] = static_cast<int64_t>(readAtomic(j2n + 0x20));
        values[2] = static_cast<int64_t>(readAtomic(n2j + 0x18));
        values[3] = static_cast<int64_t>(readAtomic(n2j + 0x20));
        values[4] = static_cast<int64_t>(j2nHead - j2nTail);
        values[5] = static_cast<int64_t>(n2jHead - n2jTail);
        values[6] = static_cast<int64_t>(readAtomic(j2n + 0x28));
        values[7] = static_cast<int64_t>(readAtomic(n2j + 0x28));
    }
    for (int32_t i = 0; i < words && i < 8; ++i) out[i] = values[i];
}

}  // namespace wml
