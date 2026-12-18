// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.runtime;

import java.io.IOException;
import java.io.PrintStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.time.LocalTime;
import java.time.format.DateTimeFormatter;
import java.util.logging.Level;
import java.util.logging.Logger;

/**
 * Лог ядра. Пишет и в stdout игры (чтобы было видно в логе лаунчера), и в файл рядом с профилем:
 * без этого диагностика режима A теряется среди вывода Minecraft.
 */
public final class WmLog {

    private static final Logger DELEGATE = Logger.getLogger("WmLoader");
    private static final DateTimeFormatter TIME = DateTimeFormatter.ofPattern("HH:mm:ss.SSS");
    private static volatile Path file;

    private WmLog() {
    }

    public static void bindFile(Path logFile) {
        file = logFile;
        try {
            Files.createDirectories(logFile.getParent());
        } catch (IOException e) {
            warn("не создан каталог логов " + logFile.getParent() + ": " + e);
        }
    }

    public static void info(String message) {
        emit("INFO", message, null);
    }

    /** Диагностика уровня ниже info: пишется только в файл при включённом подробном логе. */
    public static void fine(String message) {
        if (Boolean.getBoolean("wmloader.verbose")) {
            write("FINE", message, null);
        }
    }

    public static void warn(String message) {
        emit("WARN", message, null);
    }

    public static void error(String message) {
        emit("ERROR", message, null);
    }

    public static void error(String message, Throwable t) {
        emit("ERROR", message, t);
    }

    /** Сообщение, без которого запуск не имеет смысла: печатается даже при выключенном логе. */
    public static void fatal(String message) {
        PrintStream err = System.err;
        err.println("[WmLoader] FATAL: " + message);
        write("FATAL", message, null);
    }

    public static void block(String text) {
        for (String line : text.split("\n")) {
            write("INFO", line, null);
        }
        DELEGATE.info(text);
    }

    private static void emit(String level, String message, Throwable error) {
        DELEGATE.log("ERROR".equals(level) || "FATAL".equals(level) ? Level.SEVERE : Level.INFO, message);
        write(level, message, error);
        if (error != null) {
            DELEGATE.log(Level.SEVERE, message, error);
        }
    }

    private static void write(String level, String message, Throwable error) {
        String line = "[" + LocalTime.now().format(TIME) + "] [" + level + "] " + message + System.lineSeparator();
        Path target = file;
        if (target != null) {
            try {
                Files.writeString(
                        target,
                        line,
                        StandardCharsets.UTF_8,
                        StandardOpenOption.CREATE,
                        StandardOpenOption.APPEND);
            } catch (IOException ignored) {
                // лог не должен убивать запуск
            }
        }
        if (error != null) {
            ioExceptionTrace(error);
        }
    }

    private static void ioExceptionTrace(Throwable error) {
        Path target = file;
        if (target == null) {
            return;
        }
        try (PrintStream out = new PrintStream(
                Files.newOutputStream(target, StandardOpenOption.CREATE, StandardOpenOption.APPEND),
                true,
                StandardCharsets.UTF_8)) {
            error.printStackTrace(out);
        } catch (IOException ignored) {
            // игнорируем
        }
    }
}
