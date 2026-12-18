// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.minecraft.world.item;

/**
 * Заглушка для тестов: Java-сторона читает игру отражением <b>по именам классов</b>,
 * поэтому проверять контракт можно двойником с тем же полным именем — без запуска
 * игры и без бутстрапа реестров. Настоящий {@code ItemStack} в тесте не нужен:
 * проверяются имена методов, которые {@code EventPayload} зовёт.
 */
public final class ItemStack {

    private final Object item;
    private final int count;

    public ItemStack(Object item, int count) {
        this.item = item;
        this.count = count;
    }

    public Object getItem() {
        return item;
    }

    public int getCount() {
        return count;
    }
}
