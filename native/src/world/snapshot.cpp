// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0
#include "world/snapshot.h"

#include <atomic>
#include <cstring>

#include "wml_internal.h"
#include "wmloader/wml_api.h"

namespace wml {

namespace {
SnapshotState gState;
// Индекс опубликованного слота; читатели берут его атомарно.
std::atomic<std::uint32_t> gActive{0};
std::atomic<std::uint64_t> gEpoch{0};
std::atomic<std::uint64_t> gTick{0};
std::atomic<bool> gPublished{false};
}  // namespace

void snapshotBegin() {
    // Пишем в слот, который сейчас НЕ активен.
    gState.writeSlot = gActive.load(std::memory_order_acquire) ^ 1u;
    gState.setters = 0;
}

int32_t snapshotSetI64(std::uint32_t key, std::int64_t value) {
    if (key >= kSnapshotKeys) return WML_ERR_INVALID;
    gState.frames[gState.writeSlot][key] = value;
    ++gState.setters;
    return WML_OK;
}

int32_t snapshotSetF64(std::uint32_t key, double value) {
    if (key >= kSnapshotKeys) return WML_ERR_INVALID;
    gState.reals[gState.writeSlot][key] = value;
    ++gState.setters;
    return WML_OK;
}

int32_t snapshotCommit(std::uint64_t tick) {
    gTick.store(tick, std::memory_order_relaxed);
    gEpoch.fetch_add(1, std::memory_order_acq_rel);
    gActive.store(gState.writeSlot, std::memory_order_release);
    gPublished.store(true, std::memory_order_release);
    return WML_OK;
}

int32_t snapshotGetI64(std::uint32_t key, std::int64_t* out) {
    if (key >= kSnapshotKeys || out == nullptr) return WML_ERR_INVALID;
    if (!gPublished.load(std::memory_order_acquire)) return WML_ERR_STATE;
    std::uint32_t slot = gActive.load(std::memory_order_acquire);
    *out = gState.frames[slot][key];
    return WML_OK;
}

int32_t snapshotGetF64(std::uint32_t key, double* out) {
    if (key >= kSnapshotKeys || out == nullptr) return WML_ERR_INVALID;
    if (!gPublished.load(std::memory_order_acquire)) return WML_ERR_STATE;
    std::uint32_t slot = gActive.load(std::memory_order_acquire);
    *out = gState.reals[slot][key];
    return WML_OK;
}

std::uint64_t snapshotTick() { return gTick.load(std::memory_order_relaxed); }
std::uint64_t snapshotEpoch() { return gEpoch.load(std::memory_order_relaxed); }

}  // namespace wml
