// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.bridge;

import java.lang.foreign.Arena;
import java.lang.foreign.FunctionDescriptor;
import java.lang.foreign.Linker;
import java.lang.foreign.MemoryLayout;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.SymbolLookup;
import java.lang.foreign.ValueLayout;
import java.lang.invoke.MethodHandle;
import java.lang.invoke.VarHandle;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Optional;
import java.util.concurrent.atomic.AtomicLong;
import java.util.logging.Logger;

/**
 * Мост Java → нативное ядро. Прототипы и коды возврата взяты из
 * {@code native/include/wmloader/wml_api.h} (WML_ABI_VERSION = 2), а не из описаний.
 *
 * Правила, которые здесь соблюдаются:
 * - ABI-версия сверяется при открытии; при расхождении мост не открывается вовсе;
 * - {@code wml_publish} и {@code wml_ring_stats} вызываются с {@code Linker.Option.critical},
 *   {@code wml_pump} — нет (внутри исполняется код мода: аллокации и мьютекс арены строк);
 * - никаких блокирующих вызовов с игрового потока: публикация возвращает
 *   {@code WML_ERR_BACKPRESSURE} и учитывается, а не ждёт.
 */
public final class WmBridge implements AutoCloseable {

    private static final Logger LOG = Logger.getLogger("WmLoader");

    /** Совпадает с WML_ABI_VERSION в заголовке. */
    public static final int ABI_VERSION = 2;

    /** Коды возврата (wml_api.h). */
    public static final int OK = 0;
    public static final int ERR_BACKPRESSURE = -2;
    public static final int ERR_NO_RING = -8;
    public static final int ERR_STATE = -16;

    /** Флаги wml_load_all. */
    public static final int LOAD_VERIFY = 0x1;
    public static final int LOAD_BUILD = 0x2;

    /** Виды записей кольца. */
    public static final int KIND_HELLO = 0x0001;
    public static final int KIND_CALL = 0x0002;
    public static final int KIND_EVENT = 0x0003;
    public static final int KIND_TICK = 0x0004;
    public static final int KIND_LOG = 0x0005;
    public static final int KIND_SHUTDOWN = 0x0006;

    /** Статусы мода (wml_api.h). */
    public static final int MOD_LOADED = 0;
    public static final int MOD_SKIPPED = 1;
    public static final int MOD_FAILED = 2;
    public static final int MOD_UNLOADED = 3;

    public static final String[] REQUIRED = {
        "wml_abi_version", "wml_barrier", "wml_bind_event", "wml_bind_event2", "wml_build_id",
        "wml_call", "wml_call2", "wml_complete", "wml_dep_count", "wml_dep_get", "wml_execute",
        "wml_dispatch", "wml_generation", "wml_hash_file", "wml_layout_of",
        "wml_last_error", "wml_load_all", "wml_meta_probe", "wml_mod_count", "wml_mod_get",
        "wml_poll", "wml_publish", "wml_pump", "wml_query",
        "wml_query_f64", "wml_reload_mod", "wml_ring_create", "wml_ring_destroy", "wml_ring_layout",
        "wml_ring_stats", "wml_set_tick_event", "wml_shutdown", "wml_snapshot_begin",
        "wml_snapshot_commit", "wml_snapshot_epoch", "wml_snapshot_schema", "wml_snapshot_set_f64",
        "wml_snapshot_set_i64",
        "wml_snapshot_tick", "wml_submit", "wml_subscribe", "wml_take_result",
        "wml_unload_all", "wml_unload_mod", "wml_unload_mod2", "wml_unsubscribe",
        "wml_query_v", "wml_take_result_v", "wml_take_status_v"
    };

    /** wml_mod_info из заголовка, pack(8). Проверяется тестом на равенство 912. */
    public static final MemoryLayout MOD_INFO = MemoryLayout.structLayout(
                    ValueLayout.JAVA_INT.withName("index"),
                    ValueLayout.JAVA_INT.withName("status"),
                    ValueLayout.JAVA_INT.withName("type_count"),
                    ValueLayout.JAVA_INT.withName("func_count"),
                    ValueLayout.JAVA_INT.withName("event_count"),
                    ValueLayout.JAVA_INT.withName("from_source"),
                    ValueLayout.JAVA_INT.withName("call_abi"),
                    ValueLayout.JAVA_INT.withName("meta_format"),
                    ValueLayout.JAVA_LONG.withName("build_ms"),
                    MemoryLayout.sequenceLayout(160, ValueLayout.JAVA_BYTE).withName("package_name"),
                    MemoryLayout.sequenceLayout(64, ValueLayout.JAVA_BYTE).withName("version"),
                    MemoryLayout.sequenceLayout(64, ValueLayout.JAVA_BYTE).withName("mod_name"),
                    MemoryLayout.sequenceLayout(192, ValueLayout.JAVA_BYTE).withName("library"),
                    MemoryLayout.sequenceLayout(65, ValueLayout.JAVA_BYTE).withName("abi_hash"),
                    MemoryLayout.sequenceLayout(65, ValueLayout.JAVA_BYTE).withName("binary_hash"),
                    MemoryLayout.sequenceLayout(256, ValueLayout.JAVA_BYTE).withName("reason"))
            .withName("wml_mod_info");

    private static final long O_INDEX = offset("index");
    private static final long O_STATUS = offset("status");
    private static final long O_TYPE_COUNT = offset("type_count");
    private static final long O_FUNC_COUNT = offset("func_count");
    private static final long O_EVENT_COUNT = offset("event_count");
    private static final long O_FROM_SOURCE = offset("from_source");
    private static final long O_CALL_ABI = offset("call_abi");
    private static final long O_META_FORMAT = offset("meta_format");
    private static final long O_BUILD_MS = offset("build_ms");
    private static final long O_PACKAGE = offset("package_name");
    private static final long O_VERSION = offset("version");
    private static final long O_MOD_NAME = offset("mod_name");
    private static final long O_LIBRARY = offset("library");
    private static final long O_ABI_HASH = offset("abi_hash");
    private static final long O_BINARY_HASH = offset("binary_hash");
    private static final long O_REASON = offset("reason");

    private static final VarHandle INT = ValueLayout.JAVA_INT.varHandle();
    private static final VarHandle LONG = ValueLayout.JAVA_LONG.varHandle();
    private static final VarHandle FLOAT = ValueLayout.JAVA_FLOAT_UNALIGNED.varHandle();
    private static final VarHandle DOUBLE = ValueLayout.JAVA_DOUBLE.varHandle();
    private static final VarHandle INT_UNALIGNED = ValueLayout.JAVA_INT_UNALIGNED.varHandle();

    private final Path library;
    private final Arena arena;
    private final Map<String, MemorySegment> symbols;
    private final MethodHandle abiVersion;
    private final MethodHandle buildId;
    private final MethodHandle lastError;
    private final MethodHandle ringCreate;
    private final MethodHandle ringDestroy;
    private final MethodHandle ringLayout;
    private final MethodHandle ringStats;
    private final MethodHandle publish;
    private final MethodHandle pump;
    private final MethodHandle barrier;
    private final MethodHandle loadAll;
    private final MethodHandle modCount;
    private final MethodHandle modGet;
    private final MethodHandle unloadAll;
    private final MethodHandle poll;
    private final MethodHandle bindEvent;
    private final MethodHandle setTickEvent;
    private final MethodHandle complete;
    private final MethodHandle execute;
    private final MethodHandle dispatch;
    private final MethodHandle shutdownFn;
    private final MethodHandle snapshotBegin;
    private final MethodHandle snapshotSetI64;
    private final MethodHandle snapshotSetF64;
    private final MethodHandle snapshotCommit;
    private final MethodHandle snapshotTickFn;
    private final MethodHandle snapshotSchemaFn;
    private final MethodHandle queryFn;
    private final MethodHandle queryF64Fn;
    private final MethodHandle hashFileFn;

    private final MemorySegment scratch;
    private final long scratchHead;
    private final MemorySegment tickPayload;
    private final AtomicLong published = new AtomicLong();
    private final AtomicLong backpressure = new AtomicLong();
    private volatile RingLayout layout;
    private volatile MemorySegment ringBlock;
    private volatile long ringAddress;
    private volatile int abiVersionSeen = -1;

    private WmBridge(Path library, Arena arena, Map<String, MemorySegment> symbols) {
        this.library = library;
        this.arena = arena;
        this.symbols = symbols;
        Linker linker = Linker.nativeLinker();
        Linker.Option critical = Linker.Option.critical(true);

        this.abiVersion = handle(linker, "wml_abi_version", FunctionDescriptor.of(ValueLayout.JAVA_INT));
        this.buildId = handle(linker, "wml_build_id", FunctionDescriptor.of(ValueLayout.ADDRESS));
        this.lastError = handle(linker, "wml_last_error", FunctionDescriptor.of(ValueLayout.ADDRESS));
        this.ringCreate = handle(linker, "wml_ring_create",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_LONG, ValueLayout.ADDRESS, ValueLayout.ADDRESS));
        this.ringDestroy = handle(linker, "wml_ring_destroy", FunctionDescriptor.of(ValueLayout.JAVA_INT));
        this.ringLayout = handle(linker, "wml_ring_layout",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.JAVA_INT));
        this.ringStats = handle(linker, "wml_ring_stats",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.JAVA_INT), critical);
        this.publish = handle(linker, "wml_publish",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.ADDRESS,
                        ValueLayout.JAVA_INT, ValueLayout.ADDRESS), critical);
        this.pump = handle(linker, "wml_pump",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_LONG, ValueLayout.ADDRESS));
        this.barrier = handle(linker, "wml_barrier", FunctionDescriptor.of(ValueLayout.JAVA_INT));
        this.loadAll = handle(linker, "wml_load_all",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.ADDRESS, ValueLayout.JAVA_INT));
        this.modCount = handle(linker, "wml_mod_count", FunctionDescriptor.of(ValueLayout.JAVA_INT));
        this.modGet = handle(linker, "wml_mod_get",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.ADDRESS));
        this.unloadAll = handle(linker, "wml_unload_all", FunctionDescriptor.of(ValueLayout.JAVA_INT));
        this.poll = handle(linker, "wml_poll",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.ADDRESS,
                        ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.ADDRESS));
        this.bindEvent = handle(linker, "wml_bind_event",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.ADDRESS));
        this.complete = handle(linker, "wml_complete",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_LONG,
                        ValueLayout.JAVA_INT, ValueLayout.JAVA_LONG));
        this.execute = handle(linker, "wml_execute",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.JAVA_LONG,
                        ValueLayout.JAVA_LONG, ValueLayout.ADDRESS, ValueLayout.ADDRESS));
        this.setTickEvent = handle(linker, "wml_set_tick_event",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT));
        this.dispatch = handle(linker, "wml_dispatch",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.ADDRESS));
        this.shutdownFn = handle(linker, "wml_shutdown", FunctionDescriptor.ofVoid());
        // Снимок мира: begin → set_* → commit пишут только в общий блок кольца,
        // аллокаций и вызовов в мод внутри нет — critical допустим.
        this.snapshotBegin = handle(linker, "wml_snapshot_begin",
                FunctionDescriptor.of(ValueLayout.JAVA_INT), critical);
        this.snapshotSetI64 = handle(linker, "wml_snapshot_set_i64",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.JAVA_LONG), critical);
        this.snapshotSetF64 = handle(linker, "wml_snapshot_set_f64",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.JAVA_DOUBLE), critical);
        this.snapshotCommit = handle(linker, "wml_snapshot_commit",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_LONG), critical);
        this.snapshotTickFn = handle(linker, "wml_snapshot_tick",
                FunctionDescriptor.of(ValueLayout.JAVA_LONG), critical);
        this.snapshotSchemaFn = handle(linker, "wml_snapshot_schema",
                FunctionDescriptor.of(ValueLayout.JAVA_INT), critical);
        this.queryFn = handle(linker, "wml_query",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.ADDRESS), critical);
        this.hashFileFn = handle(linker, "wml_hash_file",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.ADDRESS, ValueLayout.ADDRESS,
                        ValueLayout.ADDRESS, ValueLayout.JAVA_INT));
        this.queryF64Fn = handle(linker, "wml_query_f64",
                FunctionDescriptor.of(ValueLayout.JAVA_INT, ValueLayout.JAVA_INT, ValueLayout.ADDRESS), critical);

        this.scratch = arena.allocate(64 * 1024, 8);
        this.scratchHead = 0;
        this.tickPayload = arena.allocate(8, 4);
    }

    private MethodHandle handle(Linker linker, String name, FunctionDescriptor descriptor, Linker.Option... options) {
        MemorySegment symbol = symbols.get(name);
        if (symbol == null) {
            return null;
        }
        return linker.downcallHandle(symbol, descriptor, options);
    }

    private static long offset(String name) {
        return MOD_INFO.byteOffset(MemoryLayout.PathElement.groupElement(name));
    }

    /**
     * Загружает библиотеку ядра и сверяет ABI. {@code System.load} — чтобы одна и та же
     * библиотека не оказалась загруженной дважды (в отличие от {@code SymbolLookup.libraryLookup}).
     */
    public static WmBridge open(Path dylib) throws java.io.IOException {
        Path absolute = dylib.toAbsolutePath();
        if (!absolute.toFile().isFile()) {
            throw new java.io.IOException("библиотека ядра не найдена: " + absolute);
        }
        try {
            System.load(absolute.toString());
        } catch (UnsatisfiedLinkError e) {
            throw new java.io.IOException("ядро не загрузилось (" + absolute + "): " + e.getMessage(), e);
        }
        Arena arena = Arena.ofShared();
        SymbolLookup lookup = SymbolLookup.loaderLookup();
        Map<String, MemorySegment> found = new LinkedHashMap<>();
        List<String> missing = new ArrayList<>();
        for (String symbol : REQUIRED) {
            Optional<MemorySegment> address = lookup.find(symbol);
            if (address.isPresent()) {
                found.put(symbol, address.get());
            } else {
                missing.add(symbol);
            }
        }
        if (!missing.isEmpty()) {
            arena.close();
            throw new java.io.IOException("в " + absolute.getFileName() + " нет символов: " + missing
                    + " — ядро и java-часть разной сборки");
        }
        WmBridge bridge = new WmBridge(absolute, arena, found);
        int abi = bridge.abi();
        if (abi != ABI_VERSION) {
            arena.close();
            throw new java.io.IOException("ABI ядра " + abi + ", java-сторона ждёт " + ABI_VERSION
                    + " — ядро и java-часть разной сборки");
        }
        return bridge;
    }

    public int abi() {
        if (abiVersionSeen < 0) {
            try {
                abiVersionSeen = (int) abiVersion.invokeExact();
            } catch (Throwable t) {
                throw new IllegalStateException("wml_abi_version не вызвалась: " + t, t);
            }
        }
        return abiVersionSeen;
    }

    public String buildId() {
        try {
            MemorySegment pointer = (MemorySegment) buildId.invokeExact();
            return string(pointer, 64);
        } catch (Throwable t) {
            LOG.warning("wml_build_id не прочитан: " + t);
            return "?";
        }
    }

    public String lastErrorText() {
        try {
            return string((MemorySegment) lastError.invokeExact(), 4096);
        } catch (Throwable t) {
            return "(нет текста: " + t + ")";
        }
    }

    private static String string(MemorySegment address, long max) {
        if (address == null || address.address() == 0) {
            return "";
        }
        return address.reinterpret(max).getString(0);
    }

    // ── кольцо ──────────────────────────────────────────────────────────────

    /** Создаёт кольцо и читает раскладку от ядра; {@code requestedBytes <= 0} — умолчание ядра. */
    public RingLayout createRing(long requestedBytes) {
        MemorySegment outAddress = arena.allocate(8, 8);
        MemorySegment outBytes = arena.allocate(8, 8);
        int status = callInt(ringCreate, requestedBytes, outAddress, outBytes);
        if (status != OK) {
            throw new IllegalStateException("wml_ring_create: " + status + " (" + lastErrorText() + ")");
        }
        long address = (long) LONG.get(outAddress, 0L);
        long total = (long) LONG.get(outBytes, 0L);
        MemorySegment block = MemorySegment.ofAddress(address).reinterpret(total);
        MemorySegment words = arena.allocate(8L * RingLayout.WORDS, 8);
        int layoutStatus = callInt(ringLayout, words, RingLayout.WORDS);
        if (layoutStatus != OK) {
            throw new IllegalStateException("wml_ring_layout: " + layoutStatus + " (" + lastErrorText() + ")");
        }
        long[] values = new long[RingLayout.WORDS];
        for (int i = 0; i < RingLayout.WORDS; i++) {
            values[i] = (long) LONG.get(words, i * 8L);
        }
        RingLayout parsed = RingLayout.fromWords(values);
        this.ringBlock = block;
        this.ringAddress = address;
        this.layout = parsed;
        LOG.info("кольцо ядра: адрес 0x" + Long.toHexString(address) + ", " + total + " байт, " + parsed.describe());
        return parsed;
    }

    public boolean hasRing() {
        return ringBlock != null;
    }

    public RingLayout layout() {
        return layout;
    }

    public MemorySegment ringBlock() {
        return ringBlock;
    }

    public long ringAddress() {
        return ringAddress;
    }

    /** Статистика кольца: 8 значений, порядок из заголовка. */
    public long[] ringStats() {
        MemorySegment words = arena.allocate(64, 8);
        int status;
        try {
            status = (int) ringStats.invokeExact(words, 8);
        } catch (Throwable t) {
            throw new IllegalStateException("wml_ring_stats: " + t, t);
        }
        if (status != OK) {
            throw new IllegalStateException("wml_ring_stats: " + status + " (" + lastErrorText() + ")");
        }
        long[] values = new long[8];
        for (int i = 0; i < 8; i++) {
            values[i] = (long) LONG.get(words, i * 8L);
        }
        return values;
    }

    /** Публикация записи: единственный «горячий» вызов, допустимый с critical. */
    public int publish(int kind, byte[] payload, int length) {
        RingLayout current = layout;
        if (current != null && length > current.maxRecord()) {
            // заранее локально: не гоняем в натив заведомо обречённую запись
            return -7;
        }
        if (length > scratch.byteSize()) {
            return -7;
        }
        MemorySegment buffer = scratch.asSlice(scratchHead, Math.max(length, 0));
        if (length > 0) {
            MemorySegment.copy(payload, 0, buffer, ValueLayout.JAVA_BYTE, 0L, length);
        }
        MemorySegment outSeq = arena.allocate(8, 8);
        int status;
        try {
            status = (int) publish.invokeExact(kind, buffer, length, outSeq);
        } catch (Throwable t) {
            throw new IllegalStateException("wml_publish: " + t, t);
        }
        if (status == OK) {
            published.incrementAndGet();
        } else if (status == ERR_BACKPRESSURE) {
            backpressure.incrementAndGet();
        }
        return status;
    }

    /** Обрабатывает J2N с игрового потока. Не critical: внутри код мода. */
    public long pump(long budgetMicros) {
        MemorySegment outRecords = arena.allocate(8, 8);
        int status;
        try {
            status = (int) pump.invokeExact(budgetMicros, outRecords);
        } catch (Throwable t) {
            throw new IllegalStateException("wml_pump: " + t, t);
        }
        if (status != OK) {
            LOG.fine(() -> "wml_pump: " + status + " (" + lastErrorText() + ")");
            return 0;
        }
        return (long) LONG.get(outRecords, 0L);
    }

    public int barrier() {
        try {
            return (int) barrier.invokeExact();
        } catch (Throwable t) {
            throw new IllegalStateException("wml_barrier: " + t, t);
        }
    }

    /** Одна запись, прочитанная из N2J. */
    public record Reply(int kind, byte[] payload, long seq) {
    }

    /** Читает запись из обратного кольца; {@code null} — записей нет. */
    public Reply takeReply() {
        MemorySegment outKind = arena.allocate(4, 4);
        MemorySegment outLen = arena.allocate(4, 4);
        MemorySegment outSeq = arena.allocate(8, 8);
        int captured = layout == null ? 1024 : Math.max(layout.maxRecord(), 64);
        MemorySegment buffer = arena.allocate(captured, 8);
        int status = callInt(poll, outKind, buffer, captured, outLen, outSeq);
        if (status != OK) {
            return null;
        }
        int kind = (int) INT.get(outKind, 0L);
        int length = (int) INT.get(outLen, 0L);
        long seq = (long) LONG.get(outSeq, 0L);
        byte[] payload = new byte[Math.max(0, Math.min(length, captured))];
        if (payload.length > 0) {
            MemorySegment.copy(buffer, 0L, MemorySegment.ofArray(payload), 0L, payload.length);
        }
        return new Reply(kind, payload, seq);
    }

    /**
     * Хеш файла алгоритмом ядра ({@code "blake3"} или {@code "wrkmine"}) — 64 hex-символа.
     * Нужен, чтобы сверять {@code SOURCE_DIGEST} схемы снимка без blake3 в Java.
     */
    public String hashFileText(Path path, String algorithm) {
        MemorySegment file = arena.allocateFrom(path.toAbsolutePath().toString());
        MemorySegment name = arena.allocateFrom(algorithm);
        MemorySegment out = arena.allocate(65, 1);
        int status = callInt(hashFileFn, file, name, out, 65);
        if (status != OK) {
            throw new IllegalStateException("wml_hash_file(" + path + ", " + algorithm + "): " + status
                    + " (" + lastErrorText() + ")");
        }
        return out.getString(0);
    }

    public int ringDestroy() {
        return callInt(ringDestroy);
    }

    /** Смещение хеша схемы снимка мира в CTRL (см. native/src/ring/ring.cpp). */
    public static final long CTRL_SNAPSHOT_HASH = 0x48;

    /** Хеш схемы снимка, который ядро записало в CTRL при создании кольца; -1 — блока нет. */
    public long ctrlSnapshotHash() {
        MemorySegment block = ringBlock;
        if (block == null) {
            return -1;
        }
        return ((int) INT.get(block, CTRL_SNAPSHOT_HASH)) & 0xFFFFFFFFL;
    }

    /** Ожидание ядра: хеш схемы снимка мира (первые 4 байта blake3 от SOURCE_DIGEST). */
    public long snapshotSchema() {
        if (snapshotSchemaFn == null) {
            return -1;
        }
        try {
            return (int) snapshotSchemaFn.invokeExact() & 0xFFFFFFFFL;
        } catch (Throwable t) {
            throw new IllegalStateException("wml_snapshot_schema: " + t, t);
        }
    }

    // ── снимок мира ─────────────────────────────────────────────────────────

    /** Начать кадр: ядро пишет в неактивный слот, активный остаётся читаемым. */
    public int snapshotBegin() {
        return callInt(snapshotBegin);
    }

    public int snapshotSetI64(int key, long value) {
        try {
            return (int) snapshotSetI64.invokeExact(key, value);
        } catch (Throwable t) {
            throw new IllegalStateException("wml_snapshot_set_i64: " + t, t);
        }
    }

    public int snapshotSetF64(int key, double value) {
        try {
            return (int) snapshotSetF64.invokeExact(key, value);
        } catch (Throwable t) {
            throw new IllegalStateException("wml_snapshot_set_f64: " + t, t);
        }
    }

    /** Атомарная публикация кадра: с этого момента моды видят его целиком. */
    public int snapshotCommit(long tick) {
        try {
            return (int) snapshotCommit.invokeExact(tick);
        } catch (Throwable t) {
            throw new IllegalStateException("wml_snapshot_commit: " + t, t);
        }
    }

    /** Тик последнего опубликованного кадра; 0 — снимок ещё ни разу не публиковался. */
    public long snapshotTick() {
        if (snapshotTickFn == null) {
            return 0;
        }
        try {
            return (long) snapshotTickFn.invokeExact();
        } catch (Throwable t) {
            throw new IllegalStateException("wml_snapshot_tick: " + t, t);
        }
    }

    /**
     * Чтение кадра тем же путём, что видит мод ({@code wml_query}).
     * Возвращает значение, {@code out[0]} — статус ядра (0 — поле есть).
     */
    public long query(int key, int[] outStatus) {
        MemorySegment value = arena.allocate(8, 8);
        int status = callInt(queryFn, key, value);
        if (outStatus != null && outStatus.length > 0) {
            outStatus[0] = status;
        }
        return status == OK ? (long) LONG.get(value, 0L) : 0;
    }

    public double queryF64(int key, int[] outStatus) {
        MemorySegment value = arena.allocate(8, 8);
        int status = callInt(queryF64Fn, key, value);
        if (outStatus != null && outStatus.length > 0) {
            outStatus[0] = status;
        }
        return status == OK ? (double) DOUBLE.get(value, 0L) : 0.0;
    }

    // ── моды ────────────────────────────────────────────────────────────────

    public int loadAll(Path modsDir, int flags) {
        MemorySegment path = arena.allocateFrom(modsDir.toAbsolutePath().toString());
        return callInt(loadAll, path, MemorySegment.NULL, flags);
    }

    public int unloadAll() {
        return callInt(unloadAll);
    }

    public int modCount() {
        return callInt(modCount);
    }

    public record ModInfo(
            int index,
            int status,
            int typeCount,
            int funcCount,
            int eventCount,
            int fromSource,
            int callAbi,
            int metaFormat,
            long buildMs,
            String packageName,
            String version,
            String modName,
            String library,
            String abiHash,
            String binaryHash,
            String reason) {

        public String statusText() {
            return switch (status) {
                case MOD_LOADED -> "loaded";
                case MOD_SKIPPED -> "skipped";
                case MOD_FAILED -> "failed";
                case MOD_UNLOADED -> "unloaded";
                default -> "status=" + status;
            };
        }
    }

    public List<ModInfo> mods() {
        List<ModInfo> result = new ArrayList<>();
        int count = modCount();
        for (int i = 0; i < count; i++) {
            MemorySegment info = arena.allocate(MOD_INFO);
            int status = callInt(modGet, i, info);
            if (status != OK) {
                LOG.warning("wml_mod_get(" + i + "): " + status + " (" + lastErrorText() + ")");
                continue;
            }
            result.add(new ModInfo(
                    (int) INT.get(info, O_INDEX),
                    (int) INT.get(info, O_STATUS),
                    (int) INT.get(info, O_TYPE_COUNT),
                    (int) INT.get(info, O_FUNC_COUNT),
                    (int) INT.get(info, O_EVENT_COUNT),
                    (int) INT.get(info, O_FROM_SOURCE),
                    (int) INT.get(info, O_CALL_ABI),
                    (int) INT.get(info, O_META_FORMAT),
                    (long) LONG.get(info, O_BUILD_MS),
                    info.getString(O_PACKAGE),
                    info.getString(O_VERSION),
                    info.getString(O_MOD_NAME),
                    info.getString(O_LIBRARY),
                    info.getString(O_ABI_HASH),
                    info.getString(O_BINARY_HASH),
                    info.getString(O_REASON)));
        }
        return result;
    }

    // ── события ─────────────────────────────────────────────────────────────

    public int bindEvent(int eventId, String eventFqn) {
        MemorySegment name = arena.allocateFrom(eventFqn);
        return callInt(bindEvent, eventId, name);
    }

    /**
     * Тик игрока как событие мода: ядро НЕ диспетчеризует {@code WML_KIND_TICK} само
     * (в {@code wml_pump} эта запись только считается), поэтому Java зовёт {@code wml_dispatch}
     * с payload события {@code {f32 dt; u32 tick}} — ровно как в {@code TickEvent.wmData}.
     */
    public int dispatchTick(int eventId, float dt, int tick) {
        FLOAT.set(tickPayload, 0L, dt);
        INT_UNALIGNED.set(tickPayload, 4L, tick);
        MemorySegment outCancelled = arena.allocate(4, 4);
        return callInt(dispatch, eventId, tickPayload, outCancelled);
    }

    /**
     * Привязка события тика: ядро само заполняет поля payload по именам и раздаёт
     * записи {@code WML_KIND_TICK} обработчикам. Прямой {@code wml_dispatch} для тика
     * вызывать нельзя — обработчик получит каждый тик дважды.
     */
    public int setTickEvent(int eventId) {
        if (setTickEvent == null) {
            LOG.warning("в ядре нет wml_set_tick_event — тик до модов не дойдёт");
            return -1;
        }
        return callInt(setTickEvent, eventId);
    }

    /**
     * Ответ Java на команду мода: ядро кладёт результат в слот {@code seq},
     * откуда мод заберёт его через {@code wml_take_result}.
     */
    public int complete(long seq, int status, long value) {
        try {
            return (int) complete.invokeExact(seq, status, value);
        } catch (Throwable t) {
            throw new IllegalStateException("wml_complete: " + t, t);
        }
    }

    /** Прямой вызов команды без кольца: тесты и локальные команды ядра. */
    public int execute(int descId, long a, long b, int[] outStatus, long[] outValue) {
        MemorySegment status = arena.allocate(4, 4);
        MemorySegment value = arena.allocate(8, 8);
        int rc;
        try {
            rc = (int) execute.invokeExact(descId, a, b, status, value);
        } catch (Throwable t) {
            throw new IllegalStateException("wml_execute: " + t, t);
        }
        if (outStatus != null && outStatus.length > 0) {
            outStatus[0] = (int) INT.get(status, 0L);
        }
        if (outValue != null && outValue.length > 0) {
            outValue[0] = (long) LONG.get(value, 0L);
        }
        return rc;
    }

    public int dispatch(int eventId, long eventPointer) {
        MemorySegment outCancelled = arena.allocate(4, 4);
        MemorySegment pointer = eventPointer == 0
                ? MemorySegment.NULL
                : MemorySegment.ofAddress(eventPointer);
        return callInt(dispatch, eventId, pointer, outCancelled);
    }

    // ── завершение ──────────────────────────────────────────────────────────

    public void shutdown() {
        try {
            shutdownFn.invokeExact();
        } catch (Throwable t) {
            LOG.warning("wml_shutdown: " + t);
        }
        ringBlock = null;
    }

    public String describe() {
        return library.getFileName() + " abi " + abi() + " build " + buildId()
                + ", публикаций " + published.get() + ", отказов по backpressure " + backpressure.get();
    }

    public long published() {
        return published.get();
    }

    public long backpressured() {
        return backpressure.get();
    }

    /** Имя библиотеки ядра для конфигурации: {@code libwmloader.dylib} / {@code .so} / {@code .dll}. */
    public static String defaultLibraryName() {
        String os = System.getProperty("os.name", "").toLowerCase();
        if (os.contains("mac")) {
            return "libwmloader.dylib";
        }
        if (os.contains("win")) {
            return "wmloader.dll";
        }
        return "libwmloader.so";
    }

    public static Path resolve(Path home, String configured) {
        Path candidate = Path.of(configured);
        return candidate.isAbsolute() ? candidate : home.resolve(candidate);
    }

    @Override
    public void close() {
        arena.close();
    }

    private int callInt(MethodHandle handle) {
        if (handle == null) {
            return ERR_NO_RING;
        }
        try {
            return (int) handle.invokeExact();
        } catch (Throwable t) {
            throw new IllegalStateException("нативный вызов не удался: " + t, t);
        }
    }

    private int callInt(MethodHandle handle, Object... args) {
        try {
            return (int) handle.invokeWithArguments(args);
        } catch (Throwable t) {
            throw new IllegalStateException("нативный вызов не удался: " + t, t);
        }
    }
}
