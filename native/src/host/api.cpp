// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Реализация C-API (include/wmloader/wml_api.h).
#include "wmloader/wml_api.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <cstring>
#include <vector>

#include "event/bus.h"
#include "meta/wmta2.h"
#include "abi/layout.h"
#include "mod/deps.h"
#include "mod/loader.h"
#include "ring/ring.h"
#include "fault/guard.h"
#include "world/snapshot.h"
#include "wmloader/commands.gen.h"
#include "wmloader/snapshot.gen.h"
#include "wml_internal.h"

namespace {

const char* kBuildId = "0.1.0-m1-2026-12-18";

// Таблица дескрипторов команд (единый источник для Java и натива).
using Descriptor = wml::commands::Descriptor;

std::int32_t gTickEventId = 0;
std::uint64_t gLastTickNanos = 0;

// Очередь отложенных выгрузок: id модов, запрошенных из кода мода.
std::vector<std::string>& pendingUnloads() {
    static std::vector<std::string> queue;
    return queue;
}

std::uint32_t descriptorHash() {
    // Хеш берётся от текста commands.tsv (через сгенерированный digest), поэтому
    // любая правка таблицы меняет descHash и рассинхрон с Java виден на старте.
    wml::Hash32 digest = wml::blake3(std::string(wml::commands::kSourceDigest));
    std::uint32_t hash = 0;
    std::memcpy(&hash, digest.data(), 4);
    return hash;
}

const Descriptor* findDescriptor(std::uint32_t id) {
    for (std::uint32_t i = 0; i < wml::commands::kCount; ++i) {
        if (wml::commands::kDescriptors[i].id == id) return &wml::commands::kDescriptors[i];
    }
    return nullptr;
}

int32_t emitReply(std::uint64_t seq, std::int32_t status, std::int32_t aux, std::int64_t value) {
    wml::Ring& ring = wml::Ring::instance();
    ring.reply(seq, status, aux, value);  // таблица слотов (синхронный путь мода)
    std::uint8_t payload[24];
    wml::PayloadWriter writer{payload, sizeof payload, 0, false};
    writer.u64(seq);
    writer.i32(status);
    writer.i32(aux);
    writer.i64(value);
    if (writer.full) return WML_ERR_INTERNAL;
    // Ответ в обратное кольцо: при переполнении теряется только копия, слот
    // остаётся — обязательная доставка идёт через таблицу слотов.
    std::int32_t rc = ring.emit(WML_KIND_REPLY, payload, writer.used, nullptr);
    if (rc == WML_ERR_BACKPRESSURE) return WML_OK;
    return rc;
}

int32_t handleHello(const wml::PayloadReader& reader, std::uint64_t seq) {
    std::uint32_t layout = reader.u32();
    std::uint32_t descHash = reader.u32();
    std::uint64_t generation = reader.u64();
    if (reader.bad) return emitReply(seq, WML_ERR_INVALID, 0, 0);
    (void)generation;
    if (layout != WML_RING_LAYOUT_VERSION) {
        return emitReply(seq, WML_ERR_INVALID, static_cast<std::int32_t>(layout),
                         WML_RING_LAYOUT_VERSION);
    }
    if (descHash != 0 && descHash != wml::Ring::instance().descHash()) {
        return emitReply(seq, WML_ERR_INVALID, static_cast<std::int32_t>(descHash),
                         static_cast<std::int64_t>(wml::Ring::instance().descHash()));
    }
    return emitReply(seq, WML_OK, 0, static_cast<std::int64_t>(layout));
}

int32_t handleCall(const wml::PayloadReader& reader, std::uint64_t seq) {
    std::uint32_t descId = reader.u32();
    std::uint32_t argc = reader.u32();
    if (reader.bad || argc > 8) return emitReply(seq, WML_ERR_INVALID, 0, 0);
    std::int64_t value = 0;
    std::int32_t status = WML_OK;
    const Descriptor* descriptor = findDescriptor(descId);
    if (descriptor == nullptr || descriptor->argc != argc) {
        return emitReply(seq, WML_ERR_UNKNOWN_DESC, static_cast<std::int32_t>(descId), 0);
    }
    switch (descId) {
        case 1: {  // wml.echo(a, b) = a + b
            std::int64_t a = reader.i64();
            std::int64_t b = reader.i64();
            if (reader.bad) return emitReply(seq, WML_ERR_INVALID, 0, 0);
            value = a + b;
            break;
        }
        case 2: {  // wml.snapshot_get(key): чтение из кеша снимка мира
            std::int64_t key = reader.i64();
            if (reader.bad) return emitReply(seq, WML_ERR_INVALID, 0, 0);
            status = wml::snapshotGetI64(static_cast<std::uint32_t>(key), &value);
            break;
        }
        case 3: value = static_cast<std::int64_t>(wml::snapshotTick()); break;
        case 4: value = static_cast<std::int64_t>(wml::registry().mods.size()); break;
        case 5: value = static_cast<std::int64_t>(wml::subscriberCount()); break;
        case 6: value = static_cast<std::int64_t>(wml::Ring::instance().generation()); break;
        default: status = WML_ERR_UNKNOWN_DESC; break;
    }
    return emitReply(seq, status, static_cast<std::int32_t>(descId), value);
}

int32_t processOneRecord(std::uint32_t kind, const std::uint8_t* payload, std::uint32_t len,
                         std::uint64_t seq, std::int64_t* outRecords) {
    wml::PayloadReader reader{payload, len};
    switch (kind) {
        case WML_KIND_HELLO:
            ++*outRecords;
            return handleHello(reader, seq);
        case WML_KIND_CALL:
            ++*outRecords;
            return handleCall(reader, seq);
        case WML_KIND_EVENT: {
            std::uint32_t eventId = reader.u32();
            std::uint32_t bytes = reader.u32();
            if (reader.bad || reader.used + bytes > len) {
                wml::log(wml::LogLevel::Warn, "битая запись EVENT");
                return WML_ERR_INVALID;
            }
            const std::uint8_t* payloadBytes = payload + reader.used;
            std::int32_t cancelled = 0;
            std::int32_t handled = 0;
            // Если мод объявил тип значения события, ядро создаёт экземпляр по
            // раскладке из .wmMeta, копирует payload и читает поле `cancelled`.
            const std::string* typeFqn = wml::eventTypeFqn(static_cast<std::int32_t>(eventId));
            const wml::MetaType* type =
                typeFqn == nullptr ? nullptr : wml::findTypeAnywhere(*typeFqn);
            if (type != nullptr && type->instanceSize != 0) {
                std::vector<std::uint8_t> instance(type->instanceSize, 0);
                if (type->kind == 2 || type->kind == 4) {
                    // Класс/событие: экземпляр создаёт сам мод (wm_new + поля),
                    // затем из записи копируем только скалярные поля — указатели
                    // из потока не перетирают инициализированные ссылки.
                    if (wml::ModEntry* owner = wml::modOwningType(*type)) {
                        void* live = nullptr;
                        if (wml::ensureSelf(*owner, *type, &live) == WML_OK && live != nullptr) {
                            std::memcpy(instance.data(), live, instance.size());
                            for (const wml::MetaField& field : type->fields) {
                                const wml::MetaType* fieldType =
                                    wml::findTypeAnywhere(field.type);
                                if (fieldType != nullptr &&
                                    (fieldType->kind == 2 || fieldType->kind == 4)) {
                                    continue;  // ссылку не трогаем
                                }
                                if (field.offset + field.size > instance.size()) continue;
                                std::uint8_t* destination = instance.data() + field.offset;
                                std::memset(destination, 0, field.size);
                            }
                        }
                    }
                }
                // Копируем payload только в скалярные поля (по смещениям из меты).
                for (const wml::MetaField& field : type->fields) {
                    const wml::MetaType* fieldType = wml::findTypeAnywhere(field.type);
                    if (fieldType != nullptr && (fieldType->kind == 2 || fieldType->kind == 4)) {
                        continue;
                    }
                    if (field.offset + field.size > instance.size() || field.offset + field.size > bytes) {
                        continue;
                    }
                    std::memcpy(instance.data() + field.offset, payloadBytes + field.offset,
                                field.size);
                }
                // Смещение поля cancelled и признак @cancel — из метаданных события.
                std::int64_t cancelOffset = -1;
                bool stopOnCancel = false;
                for (const wml::MetaField& field : type->fields) {
                    if (field.name == "cancelled" && field.size == 4) cancelOffset = field.offset;
                }
                for (const auto& mod : wml::registry().mods) {
                    for (const wml::MetaEvent& event : mod->meta.events) {
                        if (event.handler.empty()) continue;
                        if (event.on != *typeFqn) continue;
                        if (event.cancel) stopOnCancel = true;
                    }
                }
                handled = wml::dispatch(static_cast<std::int32_t>(eventId), instance.data(),
                                        &cancelled, cancelOffset, stopOnCancel);
                for (const wml::MetaField& field : type->fields) {
                    if (field.name != "cancelled" || field.size != 4) continue;
                    std::int32_t value = 0;
                    std::memcpy(&value, instance.data() + field.offset, 4);
                    if (value != 0) cancelled = 1;
                }
            } else {
                // Тип не объявлен: отдаём обработчикам сырой payload как есть.
                handled = wml::dispatch(static_cast<std::int32_t>(eventId),
                                        const_cast<std::uint8_t*>(payloadBytes), &cancelled);
            }
            std::uint8_t result[16];
            wml::PayloadWriter writer{result, sizeof result, 0, false};
            writer.u32(eventId);
            writer.u32(static_cast<std::uint32_t>(cancelled));
            writer.i32(handled);
            writer.i32(0);
            wml::Ring::instance().emit(WML_KIND_EVENT_RESULT, result, writer.used, nullptr);
            ++*outRecords;
            return WML_OK;
        }
        case WML_KIND_TICK: {
            std::uint64_t tick = reader.u64();
            std::uint64_t nanos = reader.u64();
            if (reader.bad) return WML_ERR_INVALID;
            ++*outRecords;
            if (gTickEventId == 0) return WML_OK;
            const std::string* typeFqn = wml::eventTypeFqn(gTickEventId);
            const wml::MetaType* type = typeFqn == nullptr ? nullptr : wml::findTypeAnywhere(*typeFqn);
            if (type == nullptr) {
                // Тик назначен, но тип события не объявлен: молчать нельзя — иначе
                // мод «не видит игру» без единого сообщения.
                static std::int32_t warnedFor = -1;
                if (warnedFor != gTickEventId) {
                    warnedFor = gTickEventId;
                    wml::log(wml::LogLevel::Warn,
                             "тик назначен событию " + std::to_string(gTickEventId) +
                                 ", но тип его значения не зарегистрирован "
                                 "(wml_bind_event) — тики обработчикам не идут");
                }
                std::uint8_t result[16];
                wml::PayloadWriter writer{result, sizeof result, 0, false};
                writer.u32(static_cast<std::uint32_t>(gTickEventId));
                writer.u32(0);
                writer.i32(0);
                writer.i32(WML_ERR_UNKNOWN_DESC);
                wml::Ring::instance().emit(WML_KIND_EVENT_RESULT, result, writer.used, nullptr);
                return WML_OK;
            }
            std::uint64_t size = type->instanceSize != 0 ? type->instanceSize : type->size;
            if (size == 0) size = 16;
            std::vector<std::uint8_t> instance(static_cast<std::size_t>(size), 0);
            // Класс/событие как payload: экземпляр создаёт мод (ссылочные поля
            // инициализируются, состояние живёт между тиками).
            if (type->kind == 2 || type->kind == 4) {
                if (wml::ModEntry* owner = wml::modOwningType(*type)) {
                    void* live = nullptr;
                    if (wml::ensureSelf(*owner, *type, &live) == WML_OK && live != nullptr) {
                        std::memcpy(instance.data(), live, std::min<std::size_t>(size, type->instanceSize));
                    }
                }
            }
            std::uint64_t dtNanos = gLastTickNanos == 0 || nanos < gLastTickNanos
                                        ? 0
                                        : nanos - gLastTickNanos;
            gLastTickNanos = nanos;
            for (const wml::MetaField& field : type->fields) {
                std::uint8_t* destination = instance.data() + field.offset;
                if (field.name == "tick") {
                    if (field.size == 8) std::memcpy(destination, &tick, 8);
                    else if (field.size == 4) {
                        std::uint32_t value = static_cast<std::uint32_t>(tick);
                        std::memcpy(destination, &value, 4);
                    }
                } else if (field.name == "nanos") {
                    if (field.size == 8) std::memcpy(destination, &nanos, 8);
                } else if (field.name == "dt") {
                    double millis = static_cast<double>(dtNanos) / 1000000.0;
                    if (field.size == 4) {
                        float value = static_cast<float>(millis);
                        std::memcpy(destination, &value, 4);
                    } else if (field.size == 8) {
                        std::memcpy(destination, &millis, 8);
                    }
                } else if (field.name == "dtMs") {
                    std::uint64_t millis = dtNanos / 1000000ull;
                    if (field.size == 4) {
                        std::uint32_t value = static_cast<std::uint32_t>(millis);
                        std::memcpy(destination, &value, 4);
                    } else if (field.size == 8) {
                        std::memcpy(destination, &millis, 8);
                    }
                }
            }
            std::int32_t cancelled = 0;
            int32_t handled = wml::dispatch(gTickEventId, instance.data(), &cancelled);
            // Ответ и на тик: Java видит, что обработчики отработали.
            std::uint8_t result[16];
            wml::PayloadWriter writer{result, sizeof result, 0, false};
            writer.u32(static_cast<std::uint32_t>(gTickEventId));
            writer.u32(static_cast<std::uint32_t>(cancelled));
            writer.i32(handled);
            writer.i32(0);
            wml::Ring::instance().emit(WML_KIND_EVENT_RESULT, result, writer.used, nullptr);
            return WML_OK;
        }
        case WML_KIND_LOG: {
            std::int32_t level = reader.i32();
            std::uint32_t textLen = 0;
            const char* text = reader.str(textLen);
            if (!reader.bad && text != nullptr) {
                wml::log(level >= 2 ? wml::LogLevel::Warn : wml::LogLevel::Info,
                         std::string("мод: ") + std::string(text, textLen));
            }
            ++*outRecords;
            return WML_OK;
        }
        case WML_KIND_SHUTDOWN:
            ++*outRecords;
            wml::unloadAll();
            return WML_OK;
        default:
            wml::log(wml::LogLevel::Warn, "неизвестный kind записи: " + std::to_string(kind) +
                                              " seq=" + std::to_string(seq) +
                                              " len=" + std::to_string(len));
            return WML_ERR_INVALID;
    }
}

}  // namespace

extern "C" {

int32_t wml_abi_version(void) { return WML_ABI_VERSION; }

const char* wml_build_id(void) { return kBuildId; }

const char* wml_last_error(void) { return wml::lastError().c_str(); }

int32_t wml_meta_probe(const char* meta_path, wml_meta_info* out) { wml::setError(std::string());
    if (meta_path == nullptr || out == nullptr) return WML_ERR_INVALID;
    wml::Meta meta;
    std::string error;
    if (!wml::readMeta(meta_path, meta, error)) return wml::fail(WML_ERR_META, error);
    std::memset(out, 0, sizeof *out);
    out->format_version = meta.formatVersion;
    out->compiler_hi = meta.compiler >> 8;
    out->compiler_lo = meta.compiler & 0xFF;
    out->flags = meta.flags;
    out->hash_algorithm = (meta.flags >> 8) & 0xFF;
    out->file_bytes = static_cast<std::int64_t>(meta.bytes);
    out->type_count = static_cast<std::int32_t>(meta.types.size());
    out->func_count = static_cast<std::int32_t>(meta.funcs.size());
    out->event_count = static_cast<std::int32_t>(meta.events.size());
    out->vtable_count = static_cast<std::int32_t>(meta.vtables.size());
    out->const_count = static_cast<std::int32_t>(meta.consts.size());
    out->requires_count = static_cast<std::int32_t>(meta.requiresList.size());
    out->resolved_count = static_cast<std::int32_t>(meta.resolved.size());
    out->trailer_matches_abi = meta.trailerMatchesAbi() ? 1 : 0;
    std::snprintf(out->target, sizeof out->target, "%s", meta.target.c_str());
    std::snprintf(out->library, sizeof out->library, "%s", meta.library.c_str());
    std::snprintf(out->package, sizeof out->package, "%s", meta.packageName.c_str());
    std::snprintf(out->version, sizeof out->version, "%s", meta.packageVersion.c_str());
    std::string abi = wml::hex(meta.abiHash);
    std::string binary = wml::hex(meta.binaryHash);
    std::snprintf(out->abi_hash, sizeof out->abi_hash, "%s", abi.c_str());
    std::snprintf(out->binary_hash, sizeof out->binary_hash, "%s", binary.c_str());
    return WML_OK;
}

int32_t wml_test_crash(int32_t kind) {
    // Только для тестов изоляции падений: даёт настоящий SIGSEGV/SIGABRT внутри
    // вызова мода. В продакшн-пути не используется.
    if (kind == 1) {
        volatile int* null_pointer = nullptr;
        *null_pointer = 1;
        return 0;
    }
    if (kind == 2) {
        std::abort();
    }
    return WML_ERR_INVALID;
}

int32_t wml_hash_file(const char* path, const char* algorithm, char* out_hex,
                      int32_t out_size) {
    if (path == nullptr || out_hex == nullptr || out_size < 65) return WML_ERR_INVALID;
    std::vector<std::uint8_t> bytes;
    std::string error;
    if (!wml::readFileBytes(path, bytes, error)) return wml::fail(WML_ERR_IO, error);
    wml::Hash32 digest{};
    if (algorithm != nullptr && std::strcmp(algorithm, "wrkmine") == 0) {
        digest = wml::wmCompatibleBlake3(bytes.data(), bytes.size());
    } else {
        digest = wml::blake3(bytes.data(), bytes.size());
    }
    std::string text = wml::hex(digest);
    std::snprintf(out_hex, static_cast<std::size_t>(out_size), "%s", text.c_str());
    return WML_OK;
}

int32_t wml_ring_create(int64_t requested_bytes, int64_t* out_address,
                        int64_t* out_actual_bytes) {
    wml::setError(std::string());
    wml::Ring& ring = wml::Ring::instance();
    std::int32_t rc = ring.create(requested_bytes);
    if (rc != WML_OK) return rc;
    ring.setDescHash(descriptorHash());
    ring.setSnapshotHash(wml_snapshot_schema());
    if (out_address != nullptr) out_address[0] = reinterpret_cast<int64_t>(ring.base());
    if (out_actual_bytes != nullptr) {
        out_actual_bytes[0] = static_cast<int64_t>(ring.totalBytes());
    }
    return WML_OK;
}

int32_t wml_ring_destroy(void) {
    wml::Ring::instance().destroy();
    return WML_OK;
}

int32_t wml_ring_layout(int64_t* out, int32_t words) {
    if (out == nullptr || words < 14) return WML_ERR_INVALID;
    if (!wml::Ring::instance().alive()) return WML_ERR_NO_RING;
    wml::Ring::instance().layout(out, words);
    return WML_OK;
}

int32_t wml_ring_stats(int64_t* out, int32_t words) {
    if (out == nullptr || words < 8) return WML_ERR_INVALID;
    if (!wml::Ring::instance().alive()) return WML_ERR_NO_RING;
    wml::Ring::instance().stats(out, words);
    return WML_OK;
}

int32_t wml_publish(int32_t kind, const void* payload, int32_t len, int64_t* out_seq) {
    if (kind <= 0 || len < 0) return WML_ERR_INVALID;
    std::uint64_t seq = 0;
    std::int32_t rc = wml::Ring::instance().publish(static_cast<std::uint32_t>(kind), payload,
                                                    static_cast<std::uint32_t>(len), &seq);
    if (rc == WML_OK && out_seq != nullptr) out_seq[0] = static_cast<int64_t>(seq);
    return rc;
}

int32_t wml_pump(int64_t budget_us, int64_t* out_records) {
    wml::Ring& ring = wml::Ring::instance();
    if (!ring.alive()) return WML_ERR_NO_RING;
    std::int64_t processed = 0;
    struct timespec start{};
    clock_gettime(CLOCK_MONOTONIC, &start);
    while (true) {
        std::uint32_t kind = 0;
        std::uint32_t len = 0;
        std::uint64_t seq = 0;
        const std::uint8_t* payload = nullptr;
        if (!ring.nextInbound(kind, payload, len, seq)) break;
        // Размер записи нужен для продвижения tail: он лежит в её заголовке.
        std::uint32_t recordBytes = 0;
        std::memcpy(&recordBytes, payload - 16, 4);
        std::int32_t rc = processOneRecord(kind, payload, len, seq, &processed);
        ring.consumeInbound(recordBytes);
        if (rc != WML_OK && rc != WML_ERR_BACKPRESSURE) {
            wml::log(wml::LogLevel::Warn, "обработка записи kind=" + std::to_string(kind) +
                                              " вернула " + std::to_string(rc));
        }
        if (budget_us > 0) {
            struct timespec now{};
            clock_gettime(CLOCK_MONOTONIC, &now);
            std::int64_t elapsedUs = (now.tv_sec - start.tv_sec) * 1000000LL +
                                     (now.tv_nsec - start.tv_nsec) / 1000LL;
            if (elapsedUs >= budget_us) break;
        }
    }
    // Отложенные выгрузки (запрошенные из кода мода) исполняем на границе пампа,
    // когда стек мода уже не активен.
    if (!pendingUnloads().empty()) {
        std::vector<std::string> queued;
        queued.swap(pendingUnloads());
        for (const std::string& id : queued) wml::unloadMod(id);
    }
    if (out_records != nullptr) out_records[0] = processed;
    return WML_OK;
}

int32_t wml_barrier(void) {
    // Память кольца согласована: producer и consumer — один и тот же поток
    // (контракт §5), поэтому барьер сводится к полному fence.
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    return WML_OK;
}

int32_t wml_submit(int32_t desc_id, int64_t a, int64_t b, int64_t* out_seq) { wml::setError(std::string());
    const Descriptor* descriptor = findDescriptor(static_cast<std::uint32_t>(desc_id));
    if (descriptor == nullptr) return WML_ERR_UNKNOWN_DESC;
    std::uint8_t payload[32];
    wml::PayloadWriter writer{payload, sizeof payload, 0, false};
    writer.u32(static_cast<std::uint32_t>(desc_id));
    writer.u32(descriptor->argc);
    if (descriptor->argc >= 1) writer.i64(a);
    if (descriptor->argc >= 2) writer.i64(b);
    // ВАЖНО: команда мода идёт в ОБРАТНОЕ кольцо (N2J) — её producer там натив.
    // Писать в J2N нельзя: его producer — Java, а кольцо SPSC, и два producer'а
    // ломают head/записи (симптом — мусор в заголовках и падение потребителя).
    std::uint64_t seq = 0;
    std::int32_t rc = wml::Ring::instance().emit(WML_KIND_CALL, payload, writer.used, &seq);
    if (rc == WML_OK && out_seq != nullptr) out_seq[0] = static_cast<int64_t>(seq);
    return rc;
}

namespace {

int32_t executeDescriptor(std::uint32_t descId, std::int64_t a, std::int64_t b,
                          std::int64_t* outValue) {
    if (findDescriptor(descId) == nullptr) return WML_ERR_UNKNOWN_DESC;
    switch (descId) {
        case 1: *outValue = a + b; return WML_OK;
        case 2: return wml::snapshotGetI64(static_cast<std::uint32_t>(a), outValue);
        case 3: *outValue = static_cast<std::int64_t>(wml::snapshotTick()); return WML_OK;
        case 4: *outValue = static_cast<std::int64_t>(wml::registry().mods.size()); return WML_OK;
        case 5: *outValue = static_cast<std::int64_t>(wml::subscriberCount()); return WML_OK;
        case 6: *outValue = static_cast<std::int64_t>(wml::Ring::instance().generation());
            return WML_OK;
        default: return WML_ERR_UNKNOWN_DESC;
    }
}

}  // namespace

int32_t wml_execute(int32_t desc_id, int64_t a, int64_t b, int32_t* out_status,
                    int64_t* out_value) {
    wml::setError(std::string());
    std::int64_t value = 0;
    std::int32_t rc = executeDescriptor(static_cast<std::uint32_t>(desc_id), a, b, &value);
    if (out_status != nullptr) out_status[0] = rc;
    if (out_value != nullptr && rc == WML_OK) out_value[0] = value;
    return rc;
}

int32_t wml_complete(int64_t seq, int32_t status, int64_t value) {
    wml::Ring& ring = wml::Ring::instance();
    if (!ring.alive()) return WML_ERR_NO_RING;
    ring.reply(static_cast<std::uint64_t>(seq), status, 0, value);
    std::uint8_t payload[24];
    wml::PayloadWriter writer{payload, sizeof payload, 0, false};
    writer.u64(static_cast<std::uint64_t>(seq));
    writer.i32(status);
    writer.i32(0);
    writer.i64(value);
    ring.emit(WML_KIND_REPLY, payload, writer.used, nullptr);
    return WML_OK;
}

int32_t wml_take_result(int64_t seq, int32_t* out_status, int64_t* out_value) {
    std::int32_t status = 0;
    std::int32_t aux = 0;
    std::int64_t value = 0;
    if (!wml::Ring::instance().takeReply(static_cast<std::uint64_t>(seq), status, aux, value)) {
        return WML_ERR_STATE;
    }
    (void)aux;
    if (out_status != nullptr) out_status[0] = status;
    if (out_value != nullptr) out_value[0] = value;
    return WML_OK;
}

int32_t wml_load_all(const char* mods_dir, const char* options_json, int32_t flags) { wml::setError(std::string());
    (void)options_json;
    if (mods_dir == nullptr) return WML_ERR_INVALID;
    wml::installModFaultHook();
    return wml::loadAll(mods_dir, flags);
}

int32_t wml_mod_count(void) {
    return static_cast<int32_t>(wml::registry().mods.size());
}

int32_t wml_mod_get(int32_t index, wml_mod_info* out) {
    if (out == nullptr) return WML_ERR_INVALID;
    wml::Registry& reg = wml::registry();
    if (index < 0 || static_cast<std::size_t>(index) >= reg.mods.size()) return WML_ERR_INVALID;
    const wml::ModEntry& mod = *reg.mods[static_cast<std::size_t>(index)];
    std::memset(out, 0, sizeof *out);
    out->index = index;
    out->status = mod.status;
    out->type_count = static_cast<std::int32_t>(mod.meta.types.size());
    out->func_count = static_cast<std::int32_t>(mod.meta.funcs.size());
    out->event_count = static_cast<std::int32_t>(mod.meta.events.size());
    out->from_source = mod.fromSource ? 1 : 0;
    out->call_abi = mod.meta.aggregatesByPointer() ? 1 : 0;
    out->meta_format = mod.meta.formatVersion;
    out->build_ms = mod.buildMs;
    std::snprintf(out->package, sizeof out->package, "%s", mod.meta.packageName.c_str());
    std::snprintf(out->version, sizeof out->version, "%s", mod.meta.packageVersion.c_str());
    std::snprintf(out->mod_name, sizeof out->mod_name, "%s", mod.id.c_str());
    std::snprintf(out->library, sizeof out->library, "%s", mod.libPath.c_str());
    std::string abi = wml::hex(mod.meta.abiHash);
    std::string binary = wml::hex(mod.meta.binaryHash);
    std::snprintf(out->abi_hash, sizeof out->abi_hash, "%s", abi.c_str());
    std::snprintf(out->binary_hash, sizeof out->binary_hash, "%s", binary.c_str());
    std::snprintf(out->reason, sizeof out->reason, "%s", mod.reason.c_str());
    return WML_OK;
}

// ── мостовые обёртки без out-параметров (для .wmLink модов) ─────────────
// Мод не может передать out-указатель, поэтому значения возвращаются напрямую,
// а «нет данных» — нулём (свежесть кадра мод проверяет по полю `tick`).

int64_t wml_query_v(int32_t key) {
    std::int64_t value = 0;
    return wml_query(key, &value) == WML_OK ? value : 0;
}

double wml_query_f64_v(int32_t key) {
    double value = 0.0;
    return wml_query_f64(key, &value) == WML_OK ? value : 0.0;
}

int64_t wml_take_result_v(int64_t seq) {
    std::int32_t status = 0;
    std::int64_t value = 0;
    return wml_take_result(seq, &status, &value) == WML_OK ? value : 0;
}

int32_t wml_take_status_v(int64_t seq) {
    // PEEK: слот не обнуляется. 0 — ответ есть, WML_ERR_STATE (-16) — ответа нет.
    // Значение забирает только wml_take_result_v (он и обнуляет слот).
    std::int32_t status = 0;
    std::int32_t aux = 0;
    std::int64_t value = 0;
    if (!wml::Ring::instance().peekReply(static_cast<std::uint64_t>(seq), status, aux, value)) {
        return WML_ERR_STATE;
    }
    return status;
}

int32_t wml_unload_mod2(const char* mod_id, int64_t len) {
    if (mod_id == nullptr || len <= 0) return WML_ERR_INVALID;
    return wml_unload_mod(std::string(mod_id, static_cast<std::size_t>(len)).c_str());
}

int32_t wml_unload_mod(const char* mod_id) {
    if (mod_id == nullptr) return WML_ERR_INVALID;
    std::string id = mod_id;
    // guardActive() истинно, когда мы внутри кода мода — тогда только очередь.
    if (wml::faultsActive()) {
        pendingUnloads().push_back(id);
        wml::log(wml::LogLevel::Info, "выгрузка мода " + id + " отложена до конца пампа");
        return WML_OK;
    }
    return wml::unloadMod(id);
}

int32_t wml_unload_all(void) {
    wml::setError(std::string());
    return wml::unloadAll();
}

int32_t wml_call(const char* symbol, const char* signature, const int64_t* args, int32_t argc,
                 int64_t* out_value, void* out_buffer, int64_t out_capacity) {
    wml::setError(std::string());
    return wml::callExport(symbol, signature, args, argc, out_value, 1, out_buffer, out_capacity);
}

int32_t wml_call2(const char* symbol, const char* signature, const int64_t* args, int32_t argc,
                  int64_t* out_words, int32_t out_word_count, void* out_buffer,
                  int64_t out_capacity) {
    wml::setError(std::string());
    if (out_words == nullptr || out_word_count < 1) return WML_ERR_INVALID;
    if (out_word_count > 2) out_word_count = 2;
    return wml::callExport(symbol, signature, args, argc, out_words, out_word_count, out_buffer,
                           out_capacity);
}

int32_t wml_layout_of(int32_t mod_index, const char* type_text, wml_value_layout* out) {
    if (type_text == nullptr || out == nullptr) return WML_ERR_INVALID;
    wml::Registry& reg = wml::registry();
    if (mod_index < 0 || static_cast<std::size_t>(mod_index) >= reg.mods.size()) {
        return WML_ERR_INVALID;
    }
    const wml::ModEntry& mod = *reg.mods[static_cast<std::size_t>(mod_index)];
    wml::ValueLayout layout;
    std::string error;
    if (!wml::layoutOf(mod.meta, type_text, layout, error)) {
        return wml::fail(WML_ERR_UNSUPPORTED, error);
    }
    std::memset(out, 0, sizeof *out);
    out->known = layout.known ? 1 : 0;
    out->is_pointer = layout.isPointer ? 1 : 0;
    out->is_tagged = layout.isTagged ? 1 : 0;
    out->is_aggregate = layout.isAggregate ? 1 : 0;
    out->size = static_cast<int64_t>(layout.size);
    out->align = static_cast<int64_t>(layout.align);
    out->tag_offset = static_cast<int64_t>(layout.tagOffset);
    out->ok_offset = static_cast<int64_t>(layout.okOffset);
    out->fail_offset = static_cast<int64_t>(layout.failOffset);
    return WML_OK;
}

int32_t wml_poll(int32_t* out_kind, void* out_payload, int32_t capacity, int32_t* out_len,
                 int64_t* out_seq) {
    wml::Ring& ring = wml::Ring::instance();
    if (!ring.alive()) return WML_ERR_NO_RING;
    std::uint32_t kind = 0;
    std::uint32_t len = 0;
    std::uint64_t seq = 0;
    const std::uint8_t* payload = nullptr;
    // Для N2J потребитель — вызывающий; Ring::nextInbound читает J2N, поэтому для
    // обратного кольца используем отдельный путь через layout.
    std::int64_t layout[14] = {0};
    ring.layout(layout, 14);
    std::uint8_t* block = const_cast<std::uint8_t*>(ring.base());
    const std::uint32_t cap = static_cast<std::uint32_t>(layout[5]);
    const std::uint32_t dataOff = static_cast<std::uint32_t>(layout[7]);
    std::uint64_t head = 0;
    std::uint64_t tail = 0;
    std::memcpy(&head, block + layout[0] + 64, 8);   // head N2J = dataOff-192+0x40
    std::memcpy(&tail, block + layout[0] + 128, 8);  // tail N2J
    (void)head;
    (void)tail;
    // head/tail обратного кольца лежат в его заголовке: dataOff - 0xC0 + смещение.
    std::uint8_t* hdr = block + dataOff - 0xC0;
    std::uint64_t n2jHead = 0;
    std::uint64_t n2jTail = 0;
    std::memcpy(&n2jHead, hdr + 0x40, 8);
    std::memcpy(&n2jTail, hdr + 0x80, 8);
    if (n2jHead == n2jTail) return WML_ERR_STATE;
    std::uint32_t offset = static_cast<std::uint32_t>(n2jTail & (cap - 1));
    std::uint32_t bytes = 0;
    std::memcpy(&bytes, block + dataOff + offset, 4);
    std::uint32_t kindFlags = 0;
    std::memcpy(&kindFlags, block + dataOff + offset + 4, 4);
    std::uint16_t rawKind = static_cast<std::uint16_t>(kindFlags & 0xFFFF);
    if (rawKind == WML_KIND_PAD) {
        std::uint64_t gap = bytes != 0 ? bytes : (cap - offset);
        std::uint64_t next = n2jTail + gap;
        __atomic_store_n(reinterpret_cast<std::uint64_t*>(hdr + 0x80), next, __ATOMIC_RELEASE);
        return WML_ERR_STATE;
    }
    kind = rawKind;
    std::memcpy(&seq, block + dataOff + offset + 8, 8);
    payload = block + dataOff + offset + 16;
    len = bytes >= 16 ? bytes - 16 : 0;
    if (out_kind != nullptr) out_kind[0] = static_cast<int32_t>(kind);
    if (out_seq != nullptr) out_seq[0] = static_cast<int64_t>(seq);
    if (out_len != nullptr) out_len[0] = static_cast<int32_t>(len);
    if (out_payload != nullptr && capacity > 0) {
        std::int32_t copy = static_cast<std::int32_t>(len);
        if (copy > capacity) copy = capacity;
        std::memcpy(out_payload, payload, static_cast<std::size_t>(copy));
    }
    std::uint64_t next = n2jTail + bytes;
    __atomic_store_n(reinterpret_cast<std::uint64_t*>(hdr + 0x80), next, __ATOMIC_RELEASE);
    return WML_OK;
}

int32_t wml_dep_count(void) {
    return static_cast<int32_t>(wml::registry().deps.size());
}

int32_t wml_dep_get(int32_t index, wml_dep_info* out) {
    if (out == nullptr) return WML_ERR_INVALID;
    wml::Registry& reg = wml::registry();
    if (index < 0 || static_cast<std::size_t>(index) >= reg.deps.size()) return WML_ERR_INVALID;
    const wml::DepEntry& dep = reg.deps[static_cast<std::size_t>(index)];
    std::memset(out, 0, sizeof *out);
    out->index = index;
    out->ok = dep.ok ? 1 : 0;
    out->version_pinned = dep.pinned ? 1 : 0;
    out->library_loaded = dep.libraryLoaded ? 1 : 0;
    std::snprintf(out->package, sizeof out->package, "%s", dep.package.c_str());
    std::snprintf(out->range, sizeof out->range, "%s", dep.range.c_str());
    std::snprintf(out->resolved_version, sizeof out->resolved_version, "%s",
                  dep.resolvedVersion.c_str());
    std::string expected = wml::hex(dep.expectedAbi);
    std::string actual = wml::hex(dep.actualAbi);
    std::snprintf(out->abi_hash, sizeof out->abi_hash, "%s", expected.c_str());
    std::snprintf(out->actual_abi_hash, sizeof out->actual_abi_hash, "%s", actual.c_str());
    std::snprintf(out->library, sizeof out->library, "%s", dep.libraryPath.c_str());
    std::snprintf(out->reason, sizeof out->reason, "%s", dep.reason.c_str());
    return WML_OK;
}

int64_t wml_generation(void) {
    return static_cast<int64_t>(wml::Ring::instance().generation());
}

int32_t wml_reload_mod(const char* mod_id) { wml::setError(std::string());
    return wml::reloadMod(mod_id == nullptr ? std::string() : std::string(mod_id));
}

int32_t wml_subscribe2(int32_t event_id, int32_t prio, const void* fn_ctx_pair) {
    if (fn_ctx_pair == nullptr) return WML_ERR_INVALID;
    void* words[2] = {nullptr, nullptr};
    std::memcpy(words, fn_ctx_pair, sizeof words);
    return wml::subscribe(event_id, prio, words[0], words[1]);
}

// ── мостовые обёртки для модов (см. api/org.wmloader.api/Wm.wmLink) ──────
// Мод вызывает их через `@native`; сигнатуры совпадают с объявлением в .wmLink,
// поэтому здесь нет out-параметров.

int32_t wml_unsubscribe2(int32_t event_id, const void* fn_ctx_pair) {
    if (fn_ctx_pair == nullptr) return WML_ERR_INVALID;
    void* words[2] = {nullptr, nullptr};
    std::memcpy(words, fn_ctx_pair, sizeof words);
    return wml::unsubscribe(event_id, words[0], words[1]);
}

int32_t wml_register_event2(int32_t event_id, const char* type_name, int64_t len) {
    if (type_name == nullptr || len <= 0) return WML_ERR_INVALID;
    return wml::registerEventType(event_id, std::string(type_name, static_cast<std::size_t>(len)));
}

int32_t wml_submit3(int32_t desc_id, int64_t a, int64_t b) {
    std::int64_t seq = 0;
    std::int32_t rc = wml_submit(desc_id, a, b, &seq);
    if (rc != WML_OK) return rc;
    return static_cast<int32_t>(seq);
}

void wml_log2(int32_t level, const char* text, int64_t len) {
    if (text == nullptr || len <= 0) return;
    wml::log(level >= 2 ? wml::LogLevel::Warn : wml::LogLevel::Info,
             std::string("мод: ") + std::string(text, static_cast<std::size_t>(len)));
}

int32_t wml_bind_event(int32_t event_id, const char* event_fqn) { wml::setError(std::string());
    return wml_bind_event2(event_id, event_fqn, nullptr);
}

int32_t wml_bind_event2(int32_t event_id, const char* event_fqn, const char* self_alias) { wml::setError(std::string());
    if (event_fqn == nullptr || event_fqn[0] == '\0') return WML_ERR_INVALID;
    const std::string fqn = event_fqn;
    const wml::MetaType* payloadType = wml::findTypeAnywhere(fqn);
    if (payloadType == nullptr) {
        return wml::fail(WML_ERR_META, "тип значения события `" + fqn + "` не найден");
    }
    int32_t bound = 0;
    for (auto& mod : wml::registry().mods) {
        if (mod->status != WML_MOD_LOADED) continue;
        for (const wml::MetaEvent& event : mod->meta.events) {
            // `on` — тип значения события («org.wmloader.api/GameEvent»); `fqn` —
            // тип самого обработчика («com.wml.evt/Watch»).
            if (event.on != fqn || event.handler.empty()) continue;
            // self — экземпляр САМОГО события (`event.fqn`), а не его payload:
            // состояние обработчика (`atomic var`/`val`) живёт в нём, и размер
            // берётся из его `instanceSize` (дефект WMLO-7 №2).
            const wml::MetaType* handlerType = wml::findTypeAnywhere(event.fqn);
            void* instance = nullptr;
            int32_t rc = WML_OK;
            if (self_alias != nullptr && self_alias[0] != '\0') {
                // Экземпляр обработчика — тот, что создал `mount` мода: состояние,
                // настроенное в `on load`, сохраняется.
                instance = wml::mountInstance(*mod, self_alias);
                if (instance == nullptr) {
                    log(wml::LogLevel::Warn, std::string("нет wm_mount$") + self_alias +
                                                 " в моде " + mod->id + " — берём wm_new");
                } else if (handlerType != nullptr) {
                    // Экземпляр из mount мог остаться с нулевыми ссылочными полями
                    // (mount появился в v1.1.1 и заполняет их не всегда) — дозаполняем
                    // так же, как для собственного экземпляра.
                    wml::initializeReferenceFields(*mod, *handlerType, instance, 0);
                }
            }
            if (instance == nullptr) {
                if (handlerType == nullptr) {
                    return wml::fail(WML_ERR_META, "тип обработчика `" + event.fqn +
                                                       "` не найден в метаданных");
                }
                rc = wml::ensureSelf(*mod, *handlerType, &instance);
                if (rc != WML_OK) return rc;
            }
            void* handler = wml::resolveSymbol(*mod, event.handler);
            if (handler == nullptr) {
                return wml::fail(WML_ERR_SYMBOL, "нет символа обработчика `" + event.handler + "`");
            }
            wml::setSubscriptionOwner(mod.get());
            rc = wml::subscribe(event_id, event.prio, handler, instance);
            wml::setSubscriptionOwner(nullptr);
            if (rc == WML_ERR_EXISTS) rc = WML_OK;
            if (rc != WML_OK) return rc;
            ++bound;
            wml::log(wml::LogLevel::Info,
                     "событие " + event.fqn + " (on " + event.on + ") → номер " +
                         std::to_string(event_id) + ", prio " + std::to_string(event.prio));
        }
    }
    if (bound == 0) {
        return wml::fail(WML_ERR_META, "нет обработчиков события `" + fqn + "` в загруженных модах");
    }
    return wml::registerEventType(event_id, fqn);
}

int32_t wml_subscribe(int32_t event_id, int32_t prio, void* fn, void* ctx) {
    return wml::subscribe(event_id, prio, fn, ctx);
}

int32_t wml_unsubscribe(int32_t event_id, void* fn, void* ctx) {
    return wml::unsubscribe(event_id, fn, ctx);
}

int32_t wml_query_f64(int32_t key, double* out_value) {
    if (out_value == nullptr) return WML_ERR_INVALID;
    return wml::snapshotGetF64(static_cast<std::uint32_t>(key), out_value);
}

uint32_t wml_snapshot_schema(void) {
    wml::Hash32 digest = wml::blake3(std::string(wml::snapshot::kSourceDigest));
    std::uint32_t hash = 0;
    std::memcpy(&hash, digest.data(), 4);
    return hash;
}

int32_t wml_snapshot_begin(void) {
    wml::snapshotBegin();
    return WML_OK;
}

int32_t wml_snapshot_set_i64(uint32_t key, int64_t value) {
    return wml::snapshotSetI64(key, value);
}

int32_t wml_snapshot_set_f64(uint32_t key, double value) {
    return wml::snapshotSetF64(key, value);
}

int32_t wml_snapshot_commit(int64_t tick) {
    return wml::snapshotCommit(static_cast<std::uint64_t>(tick));
}

int64_t wml_snapshot_tick(void) { return static_cast<int64_t>(wml::snapshotTick()); }

int64_t wml_snapshot_epoch(void) { return static_cast<int64_t>(wml::snapshotEpoch()); }

int32_t wml_query(int32_t key, int64_t* out_value) { wml::setError(std::string());
    if (out_value == nullptr) return WML_ERR_INVALID;
    return wml::snapshotGetI64(static_cast<std::uint32_t>(key), out_value);
}

int32_t wml_set_tick_event(int32_t event_id) {
    gTickEventId = event_id;
    gLastTickNanos = 0;
    return WML_OK;
}

int32_t wml_dispatch(int32_t event_id, void* event_ptr, int32_t* out_cancelled) {
    // Семантика @cancel берётся из метаданных: смещение поля `cancelled` и признак
    // «событие отменяемое» — по типу, привязанному к номеру события.
    std::int64_t cancelOffset = -1;
    bool stopOnCancel = false;
    const std::string* typeFqn = wml::eventTypeFqn(event_id);
    if (typeFqn != nullptr) {
        if (const wml::MetaType* type = wml::findTypeAnywhere(*typeFqn)) {
            for (const wml::MetaField& field : type->fields) {
                if (field.name == "cancelled" && field.size == 4) cancelOffset = field.offset;
            }
        }
        for (const auto& mod : wml::registry().mods) {
            for (const wml::MetaEvent& event : mod->meta.events) {
                if (event.on == *typeFqn && event.cancel) stopOnCancel = true;
            }
        }
    }
    // Сторож на весь вход: даже если падение случится вне цикла обработчиков
    // (например, в нашем коде подготовки), процесс не умрёт.
    wml::GuardFrame frame;
    int32_t signal = WML_GUARD_ENTER(frame);
    int32_t handled = 0;
    if (signal == 0) {
        handled = wml::dispatch(event_id, event_ptr, out_cancelled, cancelOffset, stopOnCancel);
    }
    wml::guardDone(frame);
    if (signal != 0) {
        wml::log(wml::LogLevel::Error, std::string("wml_dispatch: падение (") +
                                           wml::signalName(signal) + ")");
        return WML_ERR_INTERNAL;
    }
    return handled > 0 ? WML_OK : WML_ERR_STATE;
}

void wml_shutdown(void) {
    wml::unloadAll();
    wml::clearSubscribers();
    wml::Ring::instance().destroy();
}

}  // extern "C"
