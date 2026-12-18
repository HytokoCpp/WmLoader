// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.runtime;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

/**
 * Отражение по именам без классов игры на компиляции: агент собирается без jar игры,
 * а профиль версии не должен требовать правок Java-кода.
 *
 * Возвращает {@code null}, если метода/поля в этой сборке игры нет, и никогда не
 * выпускает исключение: и кадр мира, и payload события обязаны пережить несовпадение
 * имён, а не уронить игру внутри чужого метода.
 */
public final class Mirror {

    private static final Map<String, Method> METHODS = new ConcurrentHashMap<>();
    private static final Map<String, Field> FIELDS = new ConcurrentHashMap<>();
    private static final Method NONE = mirrorNone();

    private static Method mirrorNone() {
        try {
            return Mirror.class.getDeclaredMethod("mirrorNone");
        } catch (NoSuchMethodException e) {
            throw new IllegalStateException(e);
        }
    }

    private Mirror() {
    }

    /** Вызов метода без аргументов. */
    public static Object call(Object target, String name) {
        return call(target, name, new Class<?>[0], new Object[0]);
    }

    /** Вызов метода с одним аргументом. */
    public static Object call(Object target, String name, Class<?> type, Object value) {
        return call(target, name, new Class<?>[] {type}, new Object[] {value});
    }

    /** Вызов метода с двумя аргументами. */
    public static Object call(Object target, String name,
            Class<?> type0, Object value0, Class<?> type1, Object value1) {
        return call(target, name, new Class<?>[] {type0, type1}, new Object[] {value0, value1});
    }

    public static Object call(Object target, String name, Class<?>[] types, Object[] values) {
        if (target == null) {
            return null;
        }
        Method method = method(target.getClass(), name, types);
        if (method == null) {
            return null;
        }
        try {
            return method.invoke(target, values);
        } catch (Throwable t) {
            return null;
        }
    }

    /** Метод по имени и сигнатуре (кеш общий на класс и сигнатуру); {@code null} — нет такого. */
    public static Method method(Class<?> type, String name, Class<?>... types) {
        StringBuilder key = new StringBuilder(type.getName()).append('#').append(name);
        for (Class<?> parameter : types) {
            key.append(':').append(parameter.getName());
        }
        Method cached = METHODS.get(key.toString());
        if (cached != null) {
            return cached == NONE ? null : cached;
        }
        Method resolved = null;
        for (Class<?> current = type; current != null && resolved == null; current = current.getSuperclass()) {
            for (Method candidate : current.getDeclaredMethods()) {
                if (!candidate.getName().equals(name) || candidate.getParameterCount() != types.length) {
                    continue;
                }
                Class<?>[] actual = candidate.getParameterTypes();
                boolean matches = true;
                for (int index = 0; index < types.length; index++) {
                    if (!actual[index].isAssignableFrom(types[index]) && !types[index].isAssignableFrom(actual[index])) {
                        matches = false;
                        break;
                    }
                }
                if (matches) {
                    candidate.setAccessible(true);
                    resolved = candidate;
                    break;
                }
            }
        }
        METHODS.put(key.toString(), resolved == null ? NONE : resolved);
        return resolved;
    }

    /** Поле по имени (в том числе приватное) или {@code null}. */
    public static Object field(Object target, String name) {
        if (target == null) {
            return null;
        }
        String cacheKey = target.getClass().getName() + '#' + name;
        Field cached = FIELDS.get(cacheKey);
        if (cached == null) {
            for (Class<?> current = target.getClass(); current != null; current = current.getSuperclass()) {
                try {
                    Field field = current.getDeclaredField(name);
                    field.setAccessible(true);
                    FIELDS.put(cacheKey, field);
                    cached = field;
                    break;
                } catch (NoSuchFieldException ignored) {
                    // поднимаемся к предку
                }
            }
            if (cached == null) {
                return null;
            }
        }
        try {
            return cached.get(target);
        } catch (Throwable t) {
            return null;
        }
    }

    /** Статический вызов по имени класса — для {@code Minecraft.getInstance()} и подобного. */
    public static Object staticCall(String className, String name) {
        try {
            Class<?> type = Class.forName(className, false, Mirror.class.getClassLoader());
            Method method = type.getMethod(name);
            return method.invoke(null);
        } catch (Throwable t) {
            return null;
        }
    }

    /** Статический вызов метода класса реестра: {@code BuiltInRegistries.ITEM.getId(item)}. */
    public static Object staticCall(String className, String fieldName, String name, Class<?> type, Object value) {
        try {
            Class<?> owner = Class.forName(className, false, Mirror.class.getClassLoader());
            Object registry = owner.getField(fieldName).get(null);
            return call(registry, name, type, value);
        } catch (Throwable t) {
            return null;
        }
    }

    /** Наследует ли объект класс с таким именем (по всей цепочке предков, включая интерфейсы). */
    public static boolean isA(Object value, String className) {
        if (value == null) {
            return false;
        }
        for (Class<?> current = value.getClass(); current != null; current = current.getSuperclass()) {
            if (current.getName().equals(className)) {
                return true;
            }
            for (Class<?> implemented : current.getInterfaces()) {
                if (implemented.getName().equals(className)) {
                    return true;
                }
            }
        }
        return false;
    }

    public static long asLong(Object value) {
        if (value instanceof Boolean bool) {
            return bool ? 1 : 0;
        }
        return value instanceof Number number ? number.longValue() : 0L;
    }

    public static double asDouble(Object value) {
        return value instanceof Number number ? number.doubleValue() : 0.0;
    }

    public static int asInt(Object value) {
        return (int) asLong(value);
    }
}
