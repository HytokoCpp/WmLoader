// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/** Загрузка и валидация профиля версии. Ошибка валидации — до загрузки классов игры. */
public final class ProfileLoader {

    public static final int SCHEMA = 1;

    private ProfileLoader() {
    }

    public static VersionProfile load(Path file) throws IOException {
        String text = Files.readString(file, StandardCharsets.UTF_8);
        return parse(text, file.toString());
    }

    public static VersionProfile parse(String text, String origin) {
        Map<String, Object> root;
        try {
            root = Json.parseObject(text);
        } catch (RuntimeException e) {
            throw new IllegalArgumentException(origin + ": некорректный JSON — " + e.getMessage(), e);
        }

        int schema = Json.optInt(root, "schema", -1);
        if (schema != SCHEMA) {
            throw new IllegalArgumentException(
                    origin + ": неподдерживаемая схема профиля " + schema + ", ожидается " + SCHEMA);
        }

        String id = Json.asString(require(root, "id", origin));
        Map<String, Object> game = Json.asMap(root.get("game"));
        Map<String, Object> java = root.get("java") == null ? Map.of() : Json.asMap(root.get("java"));
        Map<String, Object> entrypointsRaw = root.get("entrypoints") == null
                ? Map.of()
                : Json.asMap(root.get("entrypoints"));
        Map<String, Object> mappings = root.get("mappings") == null
                ? Map.of()
                : Json.asMap(root.get("mappings"));

        Map<String, String> entrypoints = new LinkedHashMap<>();
        for (Map.Entry<String, Object> entry : entrypointsRaw.entrySet()) {
            entrypoints.put(entry.getKey(), Json.asString(entry.getValue()));
        }

        List<String> vmArgs = new ArrayList<>();
        if (java.get("vmArgs") != null) {
            for (Object arg : Json.asList(java.get("vmArgs"))) {
                vmArgs.add(Json.asString(arg));
            }
        }

        Map<String, PointSpec> points = new LinkedHashMap<>();
        Object rawPoints = require(root, "points", origin);
        for (Map.Entry<String, Object> entry : Json.asMap(rawPoints).entrySet()) {
            if (points.containsKey(entry.getKey())) {
                throw new IllegalArgumentException(origin + ": повторяющийся id точки '" + entry.getKey() + "'");
            }
            points.put(entry.getKey(), PointSpec.parse(entry.getKey(), entry.getValue()));
        }
        if (points.isEmpty()) {
            throw new IllegalArgumentException(origin + ": профиль не содержит ни одной точки");
        }

        return new VersionProfile(
                schema,
                id,
                Json.optString(game, "name", "unknown"),
                Json.optInt(game, "worldVersion", -1),
                Json.optInt(game, "protocol", -1),
                Json.optInt(java, "major", 21),
                vmArgs,
                entrypoints,
                Json.optString(mappings, "type", "none"),
                points);
    }

    private static Object require(Map<String, Object> map, String key, String origin) {
        Object value = map.get(key);
        if (value == null) {
            throw new IllegalArgumentException(origin + ": отсутствует обязательное поле '" + key + "'");
        }
        return value;
    }
}
