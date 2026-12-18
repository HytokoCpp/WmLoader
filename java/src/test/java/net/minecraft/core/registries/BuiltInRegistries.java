// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.minecraft.core.registries;

/**
 * Заглушка реестров: {@code getId} отвечает фиксированным номером, поэтому тест
 * событий сверяет числа, а не «что-то непустое».
 */
public final class BuiltInRegistries {

    public static final Registry ITEM = new Registry(41);
    public static final Registry BLOCK = new Registry(17);

    private BuiltInRegistries() {
    }

    /** Мини-реестр с одним фиксированным номером. */
    public static final class Registry {

        private final int id;

        Registry(int id) {
            this.id = id;
        }

        public int getId(Object value) {
            return value == null ? -1 : id;
        }
    }
}
