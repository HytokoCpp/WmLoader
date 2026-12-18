// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * Запуск тестов как отдельных JVM: каждый тест — обычный {@code main} с кодом возврата,
 * поэтому изоляция полная (один тест не портит состояние другого), а Gradle видит общий итог.
 */
final class TestSuite {

    private TestSuite() {
    }

    static int run(String... mains) {
        String java = System.getProperty("java.home") + File.separator + "bin" + File.separator + "java";
        String classpath = System.getProperty("java.class.path");
        List<String> failed = new ArrayList<>();
        for (String main : mains) {
            List<String> command = new ArrayList<>();
            command.add(java);
            command.add("--enable-native-access=ALL-UNNAMED");
            String nativeLib = System.getProperty("wmloader.native");
            if (nativeLib != null) {
                command.add("-Dwmloader.native=" + nativeLib);
            }
            // пробрасываем всё, что нужно дочерним тестам: путь к игре и разрешение модифицированной сборки
            for (String property : new String[] {"wm.jar", "wm.game.jar", "wmlo.modified"}) {
                String value = System.getProperty(property);
                if (value != null && !value.isBlank()) {
                    command.add("-D" + property + "=" + value);
                }
            }
            String envJar = System.getenv("WM_GAME_JAR");
            if (envJar != null && !envJar.isBlank()) {
                command.add("-Dwm.game.jar=" + envJar);
            }
            command.add("-cp");
            command.add(classpath);
            command.add("net.wmloader.test." + main.trim());
            System.out.println("=== " + main.trim());
            try {
                Process process = new ProcessBuilder(command).inheritIO().start();
                int exit = process.waitFor();
                if (exit != 0) {
                    failed.add(main.trim() + " (exit " + exit + ")");
                }
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                failed.add(main.trim() + " (прерван)");
            } catch (Exception e) {
                failed.add(main.trim() + " (" + e + ")");
            }
        }
        if (failed.isEmpty()) {
            System.out.println("наборы тестов: все прошли (" + mains.length + ")");
            return 0;
        }
        System.out.println("наборы тестов: провалы " + failed);
        return 1;
    }
}
