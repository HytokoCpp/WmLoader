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
     * Эталонный jar игры. Порядок: системное свойство, переменная окружения, известные пути на машине.
     * Тест обязан проверять профиль на настоящем jar, а не на подделке.
     */
    public static Path referenceJar() {
        List<String> candidates = new ArrayList<>();
        String property = System.getProperty("wm.jar");
        if (property != null) {
            candidates.add(property);
        }
        String env = System.getenv("WM_REFERENCE_JAR");
        if (env != null) {
            candidates.add(env);
        }
        String home = System.getProperty("user.home");
        candidates.add(home + "/Library/Application Support/minecraft/versions/26.3-mcp/26.3-mcp.jar");
        candidates.add("/tmp/client263.jar");

        for (String candidate : candidates) {
            Path path = Path.of(candidate);
            if (Files.isRegularFile(path)) {
                return path;
            }
        }
        throw new IllegalStateException(
                "не найден эталонный client.jar: задайте -Dwm.jar=<path> (проверено: " + candidates + ")");
    }

    public static void requireJar() throws IOException {
        if (!Files.isRegularFile(referenceJar())) {
            throw new IOException("эталонный jar недоступен");
        }
    }
}
