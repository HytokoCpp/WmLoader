// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

/** Тесты, которым не нужны ни jar игры, ни ядро, ни компилятор: обычный {@code test} в Gradle. */
public final class FastTests {

    private FastTests() {
    }

    public static void main(String[] args) {
        System.exit(TestSuite.run(
                "AdviceExecutionTest",
                "RingBufferTest",
                "FieldHookTest",
                "EventBusTest",
                "CommandCallTest",
                "SnapshotSchemaTest"));
    }
}
