// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.bootstrap;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Map;
import net.wmloader.bridge.WmBridge;
import net.wmloader.profile.Json;

/**
 * Конфиг загрузчика ({@code wmloader.json} в {@code -Dwmloader.home}).
 * Всё, что зависит от версии игры и окружения, живёт здесь или в профиле версии — не в коде.
 */
public record WmConfig(
        String profileId,
        String profilesDir,
        String modsDir,
        String nativeLib,
        String mode,
        String side,
        boolean strict,
        boolean verify,
        java.util.List<String> contentProviders,
        java.util.List<EventBinding> events,
        boolean loadBuild,
        int pumpBudgetMicros,
        String contentFile,
        int tickEventId,
        boolean verifyCreative,
        boolean publishSnapshot) {

    /**
     * Привязка события из метаданных мода к числовому id, который понимает ядро.
     * {@code point} — точка профиля, из которой Java публикует это событие
     * ({@code item.use}, {@code block.attack} …); пусто — только привязка в ядре,
     * публикует кто-то другой (например, сам мод через {@code wml_dispatch}).
     */
    public record EventBinding(int id, String fqn, String point) {
    }

    public static final String DEFAULT_PROFILE = "minecraft-26.3";

    public static WmConfig defaults() {
        return new WmConfig(DEFAULT_PROFILE, "profiles", "mods", WmBridge.defaultLibraryName(),
                "agent", "auto", false, false, java.util.List.of(), java.util.List.of(), false, 2000,
                "content.json", -1, false, true);
    }

    public static WmConfig load(Path home) throws IOException {
        Path file = home.resolve("wmloader.json");
        if (!Files.isRegularFile(file)) {
            return defaults();
        }
        Map<String, Object> root = Json.parseObject(Files.readString(file, StandardCharsets.UTF_8));
        WmConfig defaults = defaults();
        java.util.List<String> providers = new java.util.ArrayList<>();
        if (root.get("contentProviders") != null) {
            for (Object provider : Json.asList(root.get("contentProviders"))) {
                providers.add(Json.asString(provider));
            }
        }
        java.util.List<EventBinding> events = new java.util.ArrayList<>();
        if (root.get("events") != null) {
            for (Object item : Json.asList(root.get("events"))) {
                Map<String, Object> binding = Json.asMap(item);
                events.add(new EventBinding(
                        Json.asInt(binding.get("id")), Json.asString(binding.get("fqn")),
                        Json.optString(binding, "point", "")));
            }
        }
        return new WmConfig(
                Json.optString(root, "profile", defaults.profileId),
                Json.optString(root, "profilesDir", defaults.profilesDir),
                Json.optString(root, "modsDir", defaults.modsDir),
                Json.optString(root, "nativeLib", defaults.nativeLib),
                Json.optString(root, "mode", defaults.mode),
                Json.optString(root, "side", defaults.side),
                Json.optBoolean(root, "strict", defaults.strict),
                Json.optBoolean(root, "verify", defaults.verify),
                java.util.List.copyOf(providers),
                java.util.List.copyOf(events),
                Json.optBoolean(root, "loadBuild", defaults.loadBuild),
                Json.optInt(root, "pumpBudgetMicros", defaults.pumpBudgetMicros),
                Json.optString(root, "contentFile", defaults.contentFile),
                Json.optInt(root, "tickEventId", defaults.tickEventId),
                Json.optBoolean(root, "verifyCreative", defaults.verifyCreative),
                Json.optBoolean(root, "publishSnapshot", defaults.publishSnapshot));
    }

    public Path profileFile(Path home) {
        return home.resolve(profilesDir).resolve(profileId + ".json");
    }

    public Path nativeLibrary(Path home) {
        return WmBridge.resolve(home, nativeLib);
    }
}
