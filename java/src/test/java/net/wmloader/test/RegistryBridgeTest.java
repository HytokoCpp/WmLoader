// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.TimeUnit;

/**
 * Интеграционная проверка регистрации: поднимает дочерний JVM с нашим агентом и настоящим
 * {@code Bootstrap.bootStrap()}. Проверяется то, что нельзя проверить в процессе теста —
 * что advice на {@code BuiltInRegistries.freeze()} срабатывает внутри реальной инициализации игры,
 * что реестры ещё не заморожены в этот момент и что досчёт id состояний блока выполнен.
 */
public final class RegistryBridgeTest {

    private static final String HOSTILE = "PROBE_";

    public static void main(String[] args) throws Exception {
        TestSupport.requireGame("RegistryBridgeTest");
        Path javaHome = Path.of(System.getProperty("java.home"));
        Path java = javaHome.resolve("bin").resolve("java");
        TestSupport.check(Files.isExecutable(java), "java доступна: " + java);

        Path home = Files.createTempDirectory("wmloader-it-");
        Path agent = TestSupport.repoRoot().resolve("wmloader-agent.jar");
        TestSupport.check(Files.isRegularFile(agent), "агент собран: " + agent);

        writeHome(home);

        // классы ядра берутся из агентского jar (он на класспуте игры как -javaagent),
        // в класспуте процесса — только тестовые классы и игра
        String classpath = String.join(":", List.of(
                TestSupport.referenceJar().toString(),
                TestSupport.repoRoot().resolve("out/test").toString()));
        String mcClasspath = mcClasspath();
        TestSupport.check(!mcClasspath.isBlank(), "собран classpath библиотек Minecraft");

        List<String> command = new ArrayList<>(List.of(
                java.toString(),
                "--enable-native-access=ALL-UNNAMED",
                "-javaagent:" + agent,
                "-Dwmloader.home=" + home,
                "-Dwmloader.java=25",
                "-cp", classpath + ":" + mcClasspath,
                "net.wmloader.test.RegistryProbe"));

        ProcessBuilder builder = new ProcessBuilder(command).redirectErrorStream(true);
        builder.directory(home.toFile());
        Process process = builder.start();
        String output = new String(process.getInputStream().readAllBytes());
        boolean finished = process.waitFor(180, TimeUnit.SECONDS);
        TestSupport.check(finished, "дочерний процесс завершился за 180 с");
        int exit = finished ? process.exitValue() : -1;

        System.out.println("--- вывод дочернего процесса ---");
        boolean verbose = System.getProperty("it.verbose") != null;
        for (String line : output.split("\n")) {
            if (verbose || line.contains(HOSTILE) || line.contains("WmLoader") || line.contains("SEVERE")) {
                System.out.println("  " + line);
            }
        }
        if (verbose) {
            System.out.println("--- команда ---\n  " + String.join(" ", command));
        }
        if (exit != 0 && !verbose) {
            String[] lines = output.split("\n");
            System.out.println("--- хвост вывода при коде " + exit + " ---");
            for (int i = Math.max(0, lines.length - 25); i < lines.length; i++) {
                System.out.println("  " + lines[i]);
            }
        }

        TestSupport.checkEquals(0, exit, "дочерний процесс вернул 0");
        TestSupport.check(output.contains("PROBE_OK"), "проба сообщила PROBE_OK");
        TestSupport.check(output.contains("PROBE_BLOCK_PRESENT=true"), "блок мода попал в BuiltInRegistries.BLOCK");
        TestSupport.check(output.contains("PROBE_ITEM_PRESENT=true"), "предмет мода попал в BuiltInRegistries.ITEM");
        TestSupport.check(!output.contains("PROBE_STATE_ID=-1"), "у состояния блока есть id (досчёт BLOCK_STATE_REGISTRY)");
        TestSupport.check(output.contains("PROBE_RAW_ID=-1"),
                "контроль: блок, зарегистрированный мимо моста, остаётся без id — ловушка 26.3 реальна");
        TestSupport.check(output.contains("PROBE_STATE_IDS_OK=true"), "у всех состояний блока есть id");
        TestSupport.check(output.contains("PROBE_CONTENT_JSON=true"), "контент из content.json зарегистрирован");
        boolean tabOk = output.contains("PROBE_TAB_HAS_ITEM=true");
        boolean componentsUnbound = output.contains("Components not bound yet");
        TestSupport.check(tabOk || componentsUnbound,
                "креатив: либо предмет во вкладке, либо компоненты данных не связаны без мира"
                        + " (в headless-bootstrap это ожидаемо)");
        TestSupport.check(output.matches("(?s).*маршрутов событий: [1-9]\\d*.*"),
                "маршруты событий привязаны (registry + тик)");
        TestSupport.check(output.contains("RegistryBridge"), "мост писал в лог из игры");

        System.exit(TestSupport.finish("RegistryBridgeTest"));
    }

    private static void writeHome(Path home) throws IOException {
        Files.createDirectories(home.resolve("profiles"));
        Files.copy(
                TestSupport.profileFile(),
                home.resolve("profiles").resolve("minecraft-26.3.json"),
                java.nio.file.StandardCopyOption.REPLACE_EXISTING);
        String config = """
                {
                  "profile": "minecraft-26.3",
                  "profilesDir": "profiles",
                  "modsDir": "mods",
                  "nativeLib": "libwmloader.dylib",
                  "mode": "agent",
                  "side": "client",
                  "strict": false,
                  "verify": true,
                  "contentProviders": ["net.wmloader.test.TestBlockContent"],
                  "contentFile": "content.json"
                }
                """;
        Files.writeString(home.resolve("wmloader.json"), config);
        String content = """
                {
                  "blocks": [{ "id": "wmexample:glow_cube", "hardness": 1.5 }],
                  "items": [{ "id": "wmexample:glow_dust", "stack": 64 }]
                }
                """;
        Files.writeString(home.resolve("content.json"), content);
    }

    /** Библиотеки Minecraft из version json: без них Bootstrap.bootStrap() не поднимется. */
    static String mcClasspath() {
        String fromEnv = System.getenv("WM_MC_CLASSPATH");
        if (fromEnv != null && !fromEnv.isBlank()) {
            return fromEnv;
        }
        String home = System.getProperty("user.home");
        Path base = Path.of(home, "Library/Application Support/minecraft");
        Path versionJson = base.resolve("versions/26.3-mcp/26.3-mcp.json");
        if (!Files.isRegularFile(versionJson)) {
            return "";
        }
        try {
            Object root = net.wmloader.profile.Json.parse(Files.readString(versionJson));
            var map = net.wmloader.profile.Json.asMap(root);
            List<String> paths = new ArrayList<>();
            for (Object library : net.wmloader.profile.Json.asList(map.get("libraries"))) {
                var lib = net.wmloader.profile.Json.asMap(library);
                Object downloads = lib.get("downloads");
                if (downloads == null) {
                    continue;
                }
                Object artifact = net.wmloader.profile.Json.asMap(downloads).get("artifact");
                if (artifact == null) {
                    continue;
                }
                String relative = net.wmloader.profile.Json.asString(
                        net.wmloader.profile.Json.asMap(artifact).get("path"));
                Path jar = base.resolve("libraries").resolve(relative);
                if (Files.isRegularFile(jar)) {
                    paths.add(jar.toString());
                }
            }
            return String.join(":", paths);
        } catch (IOException | RuntimeException e) {
            return "";
        }
    }
}
