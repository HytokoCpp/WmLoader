// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

import java.io.Closeable;
import java.io.IOException;
import java.util.List;

/**
 * Источник классов игры: файл jar (офлайн-проверка профиля) или живой загрузчик (агент).
 * Резолв точек выполняется по нему, а не по памяти и не по исходникам.
 */
public interface ClassSource extends Closeable {

    /** Имя класса в форме с точками, например {@code net.minecraft.client.Minecraft}. */
    boolean hasClass(String className);

    /** Пары «имя метода, дескриптор» для класса; пустой список, если класса нет. */
    List<String[]> methods(String className);

    /** Пары «имя поля, дескриптор» для класса. */
    List<String[]> fields(String className);

    /** Байты класса или {@code null}, если класса нет. */
    byte[] bytes(String className) throws IOException;

    String describe();
}
