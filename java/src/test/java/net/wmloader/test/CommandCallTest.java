// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import net.wmloader.runtime.CommandDispatcher;

/**
 * Разбор записи {@code CALL} из обратного кольца.
 *
 * Ядро пишет только объявленные аргументы, поэтому у {@code wml.snapshot_tick}
 * ({@code argc = 0}) запись — ровно 8 байт заголовка. Ожидание «двух слов всегда»
 * теряло такие команды молча; тест держит оба вида и несходящиеся записи.
 */
public final class CommandCallTest {

    public static void main(String[] args) {
        record Case(String name, byte[] payload, int desc, int argc, long a, long b) {
        }
        Case[] valid = {
            new Case("argc=0: 8 байт заголовка", call(3, 0, 0L, 0L), 3, 0, 0L, 0L),
            new Case("argc=1: одно слово", call(2, 1, 4242L, 0L), 2, 1, 4242L, 0L),
            new Case("argc=2: два слова", call(1, 2, 20L, 22L), 1, 2, 20L, 22L),
        };
        for (Case item : valid) {
            CommandDispatcher.Call parsed = CommandDispatcher.Call.parse(item.payload());
            TestSupport.checkNotNull(parsed, "разобрана команда " + item.name());
            if (parsed == null) {
                continue;
            }
            TestSupport.checkEquals(item.desc(), parsed.desc(), item.name() + ": desc");
            TestSupport.checkEquals(item.argc(), parsed.argc(), item.name() + ": argc");
            TestSupport.checkEquals(item.a(), parsed.a(), item.name() + ": a");
            TestSupport.checkEquals(item.b(), parsed.b(), item.name() + ": b");
        }

        byte[] headerOnly = call(3, 0, 0L, 0L);
        byte[] truncatedHeader = java.util.Arrays.copyOf(headerOnly, 6);
        byte[] argcTwoShort = java.util.Arrays.copyOf(call(1, 2, 20L, 0L), 16);

        TestSupport.check(CommandDispatcher.Call.parse(truncatedHeader) == null,
                "запись короче заголовка (6 байт) не разбирается");
        TestSupport.check(CommandDispatcher.Call.parse(argcTwoShort) == null,
                "argc=2 при 16 байтах не разбирается — аргументов меньше объявленного");
        TestSupport.check(CommandDispatcher.Call.parse(null) == null, "null не разбирается");
        TestSupport.check(CommandDispatcher.Call.parse(call(1, 9, 0L, 0L)) == null,
                "argc=9 не разбирается: у дескриптора таблицы не больше двух аргументов");

        System.exit(TestSupport.finish("CommandCallTest"));
    }

    private static byte[] call(int desc, int argc, long a, long b) {
        int length = 8 + (argc >= 1 ? 8 : 0) + (argc >= 2 ? 8 : 0);
        ByteBuffer buffer = ByteBuffer.allocate(length).order(ByteOrder.LITTLE_ENDIAN);
        buffer.putInt(desc);
        buffer.putInt(argc);
        if (argc >= 1) {
            buffer.putLong(a);
        }
        if (argc >= 2) {
            buffer.putLong(b);
        }
        return buffer.array();
    }
}
