// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package wmfixture;

/** Класс с полем для проверки field-get/field-put без зависимости от Minecraft. */
public final class Counter {

    private int total;

    public Counter() {
    }

    public int add(int delta) {
        total = total + delta;
        return total;
    }

    public int read() {
        return total;
    }
}
