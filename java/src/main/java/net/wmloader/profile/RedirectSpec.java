// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

import java.util.Map;

/**
 * Описание подмены вызова. Хендлер задаётся явно (владелец/имя/дескриптор) — трансформер не
 * угадывает форму: неверный дескриптор это не «не сработало», а {@code NoSuchMethodError} в игре.
 */
public record RedirectSpec(
        String owner, String name, String desc, String handlerOwner, String handlerName, String handlerDesc) {

    public static RedirectSpec parse(Object raw, String where) {
        if (raw == null) {
            return null;
        }
        Map<String, Object> map = Json.asMap(raw);
        return new RedirectSpec(
                Json.asString(require(map, "owner", where)),
                Json.asString(require(map, "name", where)),
                Json.asString(require(map, "desc", where)),
                Json.asString(require(map, "handlerOwner", where)),
                Json.asString(require(map, "handlerName", where)),
                Json.asString(require(map, "handlerDesc", where)));
    }

    private static Object require(Map<String, Object> map, String key, String where) {
        Object value = map.get(key);
        if (value == null) {
            throw new IllegalArgumentException(where + ".redirect: отсутствует поле '" + key + "'");
        }
        return value;
    }

    public String describe() {
        return owner + "." + name + desc + " -> " + handlerOwner + "." + handlerName + handlerDesc;
    }
}
