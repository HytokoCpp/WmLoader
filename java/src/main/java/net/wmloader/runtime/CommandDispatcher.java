// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.runtime;

import net.wmloader.bridge.WmBridge;

/**
 * Исполнение команд мода ({@code WML_KIND_CALL} в обратном кольце).
 *
 * Таблица дескрипторов — {@code native/api/commands.tsv}, единственный источник правды;
 * номера повторяются здесь ({@code WmlCommands} — генерируется в нативный каталог и в
 * сборку Java не входит), поэтому {@code tools/check-all.sh} сверяет их вместе с ядром.
 *
 * Разделение честное: команды, чьё состояние живёт в Java (эхо, чтение снимка), Java и
 * исполняет; команды про состояние ядра (число модов, поколение, обработчиков) исполняет
 * ядро через {@code wml_execute} — иначе Java пришлось бы дублировать чужой учёт.
 */
public final class CommandDispatcher {

    /** Команды из api/commands.tsv. */
    public static final int WML_ECHO = 1;
    public static final int WML_SNAPSHOT_GET = 2;
    public static final int WML_SNAPSHOT_TICK = 3;

    /** Коды ядра: 0 — успех, -3 — неизвестный дескриптор. */
    public static final int OK = 0;
    public static final int ERR_UNKNOWN_DESC = -3;

    /** Разобранная команда мода: дескриптор, число аргументов и сами аргументы. */
    public record Call(int desc, int argc, long a, long b) {

        /**
         * Разбор записи {@code CALL {u32 desc; u32 argc; i64 a; i64 b}}.
         *
         * Ядро пишет только объявленные аргументы: у {@code argc = 0} запись — 8 байт
         * заголовка. Поэтому длина сверяется с {@code argc}, а не с максимумом: иначе
         * команда без аргументов терялась бы молча. {@code null} — запись не сходится.
         */
        public static Call parse(byte[] payload) {
            if (payload == null || payload.length < 8) {
                return null;
            }
            int desc = readInt(payload, 0);
            int argc = readInt(payload, 4);
            if (argc < 0 || argc > 2) {
                return null;
            }
            if (payload.length < 8 + 8L * argc) {
                return null;
            }
            long a = argc >= 1 ? readLong(payload, 8) : 0L;
            long b = argc >= 2 ? readLong(payload, 16) : 0L;
            return new Call(desc, argc, a, b);
        }

        private static int readInt(byte[] payload, int offset) {
            return (payload[offset] & 0xFF)
                    | (payload[offset + 1] & 0xFF) << 8
                    | (payload[offset + 2] & 0xFF) << 16
                    | (payload[offset + 3] & 0xFF) << 24;
        }

        private static long readLong(byte[] payload, int offset) {
            long value = 0;
            for (int index = 0; index < 8; index++) {
                value |= (long) (payload[offset + index] & 0xFF) << (8 * index);
            }
            return value;
        }
    }

    private final WmBridge bridge;

    public CommandDispatcher(WmBridge bridge) {
        this.bridge = bridge;
    }

    /**
     * Исполнить дескриптор. {@code out[0]} — значение ответа.
     * Возвращает статус: 0 — успех, иначе код ядра (как в {@code wml_execute}).
     */
    public int execute(int desc, long a, long b, long[] out) {
        switch (desc) {
            case WML_ECHO:
                out[0] = a + b;
                return OK;
            case WML_SNAPSHOT_GET: {
                int[] status = new int[1];
                long value = bridge.query((int) a, status);
                out[0] = value;
                return status[0];
            }
            case WML_SNAPSHOT_TICK:
                out[0] = bridge.snapshotTick();
                return OK;
            default:
                return delegate(desc, a, b, out);
        }
    }

    /** Команды о состоянии ядра — у ядра и спрашиваем; неизвестная остаётся неизвестной. */
    private int delegate(int desc, long a, long b, long[] out) {
        int[] status = new int[1];
        long[] value = new long[1];
        int rc = bridge.execute(desc, a, b, status, value);
        if (rc == OK) {
            out[0] = value[0];
            return status[0];
        }
        return rc == ERR_UNKNOWN_DESC ? ERR_UNKNOWN_DESC : rc;
    }
}
