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
        java.util.List<String> contentProviders) {

    public static final String DEFAULT_PROFILE = "minecraft-26.3";

    public static WmConfig defaults() {
        return new WmConfig(DEFAULT_PROFILE, "profiles", "mods", WmBridge.defaultLibraryName(),
                "agent", "auto", false, false, java.util.List.of());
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
        return new WmConfig(
                Json.optString(root, "profile", defaults.profileId),
                Json.optString(root, "profilesDir", defaults.profilesDir),
                Json.optString(root, "modsDir", defaults.modsDir),
                Json.optString(root, "nativeLib", defaults.nativeLib),
                Json.optString(root, "mode", defaults.mode),
                Json.optString(root, "side", defaults.side),
                Json.optBoolean(root, "strict", defaults.strict),
                Json.optBoolean(root, "verify", defaults.verify),
                java.util.List.copyOf(providers));
    }

    public Path profileFile(Path home) {
        return home.resolve(profilesDir).resolve(profileId + ".json");
    }

    public Path nativeLibrary(Path home) {
        return WmBridge.resolve(home, nativeLib);
    }
}
