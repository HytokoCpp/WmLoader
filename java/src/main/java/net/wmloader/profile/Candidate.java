// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;

/**
 * Одна физическая цель точки: класс игры (внутренние имена через точку), имя члена и дескриптор.
 * {@code descVariants} покрывает известный дрейф сигнатур между версиями без правок кода.
 */
public record Candidate(String className, String name, String desc, List<String> descVariants) {

    public Candidate {
        descVariants = List.copyOf(descVariants);
    }

    public static Candidate parse(Object raw, String where) {
        Map<String, Object> map = Json.asMap(raw);
        String className = Json.asString(require(map, "class", where));
        String name = Json.asString(require(map, "name", where));
        String desc = Json.asString(require(map, "desc", where));
        List<String> variants = new ArrayList<>();
        Object rawVariants = map.get("descVariants");
        if (rawVariants != null) {
            for (Object variant : Json.asList(rawVariants)) {
                variants.add(Json.asString(variant));
            }
        }
        return new Candidate(className, name, desc, variants);
    }

    private static Object require(Map<String, Object> map, String key, String where) {
        Object value = map.get(key);
        if (value == null) {
            throw new IllegalArgumentException(where + ": отсутствует обязательное поле '" + key + "' кандидата");
        }
        return value;
    }

    /** Дескрипторы в порядке приоритета: основной, затем варианты. */
    public List<String> descriptors() {
        List<String> all = new ArrayList<>(descVariants.size() + 1);
        all.add(desc);
        all.addAll(descVariants);
        return all;
    }

    public String describe() {
        return className + "#" + name + desc;
    }
}
