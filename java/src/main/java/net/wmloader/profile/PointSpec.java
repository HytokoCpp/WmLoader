// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.profile;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;

/**
 * Описание одной точки инъекции из профиля версии. Ядро оперирует только {@code id} точки:
 * физические имена живут исключительно в данных профиля.
 */
public record PointSpec(
        String id,
        List<String> sides,
        InjectKind kind,
        List<Candidate> candidates,
        boolean required,
        String onMissing,
        String capture,
        List<String> features,
        String since,
        String mode,
        RedirectSpec redirect,
        Fallback fallback) {

    public PointSpec {
        sides = List.copyOf(sides);
        candidates = List.copyOf(candidates);
        features = List.copyOf(features);
    }

    /** Запасная цель точки (например, redirect-call внутри bootStrap вместо advice на freeze). */
    public record Fallback(InjectKind kind, List<Candidate> candidates, RedirectSpec redirect) {
        public Fallback {
            candidates = List.copyOf(candidates);
        }

        public static Fallback parse(Object raw, String where) {
            Map<String, Object> map = Json.asMap(raw);
            InjectKind kind = InjectKind.parse(Json.asString(map.get("inject")), where + ".fallback");
            List<Candidate> candidates = new ArrayList<>();
            for (Object item : Json.asList(map.get("candidates"))) {
                candidates.add(Candidate.parse(item, where + ".fallback"));
            }
            if (candidates.isEmpty()) {
                throw new IllegalArgumentException(where + ".fallback: пустой список candidates");
            }
            return new Fallback(kind, candidates, RedirectSpec.parse(map.get("redirect"), where + ".fallback"));
        }
    }

    public static PointSpec parse(String id, Object raw) {
        String where = "point '" + id + "'";
        Map<String, Object> map = Json.asMap(raw);

        List<String> sides = new ArrayList<>();
        for (Object side : Json.asList(map.get("sides"))) {
            sides.add(Json.asString(side));
        }
        if (sides.isEmpty()) {
            throw new IllegalArgumentException(where + ": пустой список sides");
        }
        for (String side : sides) {
            if (!side.equals("client") && !side.equals("server")) {
                throw new IllegalArgumentException(where + ": неизвестная сторона '" + side + "'");
            }
        }

        InjectKind kind = InjectKind.parse(Json.asString(map.get("inject")), where);

        List<Candidate> candidates = new ArrayList<>();
        Object rawCandidates = map.get("candidates");
        if (rawCandidates == null) {
            throw new IllegalArgumentException(where + ": отсутствует список candidates");
        }
        for (Object item : Json.asList(rawCandidates)) {
            candidates.add(Candidate.parse(item, where));
        }
        if (candidates.isEmpty()) {
            throw new IllegalArgumentException(where + ": пустой список candidates");
        }

        List<String> features = new ArrayList<>();
        Object rawFeatures = map.get("features");
        if (rawFeatures != null) {
            for (Object feature : Json.asList(rawFeatures)) {
                features.add(Json.asString(feature));
            }
        }

        Fallback fallback = map.get("fallback") == null ? null : Fallback.parse(map.get("fallback"), where);

        return new PointSpec(
                id,
                sides,
                kind,
                candidates,
                Json.optBoolean(map, "required", false),
                Json.optString(map, "onMissing", "warn"),
                Json.optString(map, "capture", "none"),
                features,
                Json.optString(map, "since", ""),
                Json.optString(map, "mode", ""),
                RedirectSpec.parse(map.get("redirect"), where),
                fallback);
    }

    public boolean appliesTo(String side) {
        return sides.contains(side);
    }

    public boolean failLoad() {
        return required && onMissing.equals("fail-load");
    }
}
