// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;

/** Мини-харнесс вместо JUnit: тесты — обычные main(), код возврата = результат. */
public final class TestSupport {

    private static final List<String> FAILURES = new ArrayList<>();
    private static int checks;

    private TestSupport() {
    }

    public static void check(boolean condition, String message) {
        checks++;
        if (!condition) {
            FAILURES.add(message);
            System.out.println("  FAIL " + message);
        }
    }

    public static void checkEquals(Object expected, Object actual, String message) {
        check(String.valueOf(expected).equals(String.valueOf(actual)),
                message + " (ожидалось " + expected + ", получено " + actual + ")");
    }

    public static void checkNotNull(Object value, String message) {
        check(value != null, message + " (получено null)");
    }

    public static int finish(String testName) {
        System.out.println(testName + ": проверок " + checks + ", провалов " + FAILURES.size());
        if (FAILURES.isEmpty()) {
            System.out.println(testName + ": OK");
            return 0;
        }
        for (String failure : FAILURES) {
            System.out.println("  - " + failure);
        }
        return 1;
    }

    public static Path repoRoot() {
        Path cursor = Path.of("").toAbsolutePath();
        for (int depth = 0; depth < 6 && cursor != null; depth++) {
            if (Files.isDirectory(cursor.resolve("profiles"))) {
                return cursor;
            }
            cursor = cursor.getParent();
        }
        throw new IllegalStateException("не найден каталог profiles/ — запускайте тесты из WmLoader/java");
    }

    public static Path profileFile() {
        return repoRoot().resolve("profiles").resolve("minecraft-26.3.json");
    }

    /**
     * Эталонный jar игры. По умолчанию — только официальный клиент:
     * {@code -Dwm.game.jar} → {@code runtime/26.3/} (установка проекта) → {@code WM_GAME_JAR}.
     * Модифицированные сборки принимаются лишь по явному {@code -Dwmlo.modified=true}.
     */
    public static Path referenceJarOrNull() {
        List<String> candidates = new ArrayList<>();
        for (String property : new String[] {"wm.game.jar", "wm.jar"}) {
            String value = System.getProperty(property);
            if (value != null && !value.isBlank()) {
                candidates.add(value);
            }
        }
        Path runtime = repoRoot().getParent().resolve("runtime").resolve("26.3");
        if (Files.isDirectory(runtime)) {
            try (var files = Files.list(runtime)) {
                files.filter(path -> path.toString().endsWith(".jar"))
                        .forEach(path -> candidates.add(path.toString()));
            } catch (IOException ignored) {
                // каталог есть, но прочитать не удалось — просто пропускаем
            }
        }
        String env = System.getenv("WM_GAME_JAR");
        if (env != null && !env.isBlank()) {
            candidates.add(env);
        }
        String home = System.getProperty("user.home");
        if (Boolean.getBoolean("wmlo.modified")) {
            candidates.add(home + "/Library/Application Support/minecraft/versions/26.3-mcp/26.3-mcp.jar");
            candidates.add("/tmp/client263.jar");
        }
        for (String candidate : candidates) {
            Path path = Path.of(candidate);
            if (Files.isRegularFile(path)) {
                return path;
            }
        }
        return null;
    }

    /** Пропуск с внятной причиной: тест не падает, когда официальной установки нет. */
    public static void requireGame(String testName) {
        if (referenceJarOrNull() != null) {
            return;
        }
        System.out.println("SKIP " + testName + ": нет официального jar Minecraft 26.3."
                + " Соберите установку: bash tools/fetch-vanilla.sh (или -Dwm.game.jar=<path>)."
                + " Модифицированные сборки — только по -Dwmlo.modified=true");
        System.exit(0);
    }

    public static Path referenceJar() {
        Path found = referenceJarOrNull();
        if (found == null) {
            // тест не должен падать из-за отсутствия игры: это пропуск, а не провал
            System.out.println("SKIP: нет официального jar Minecraft 26.3."
                    + " Соберите установку: bash tools/fetch-vanilla.sh (или -Dwm.game.jar=<path>)."
                    + " Модифицированные сборки — только по -Dwmlo.modified=true");
            System.exit(0);
        }
        return found;
    }


}
