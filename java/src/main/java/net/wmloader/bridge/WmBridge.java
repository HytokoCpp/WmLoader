package net.wmloader.bridge;

import java.io.File;
import java.io.IOException;
import java.lang.foreign.Arena;
import java.lang.foreign.Linker;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.SymbolLookup;
import java.nio.file.Path;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Optional;
import java.util.logging.Logger;

/**
 * Мост Java → нативное ядро (колония WMLO-3).
 *
 * В M1 мост только загружает библиотеку ядра и подтверждает наличие символов: сигнатуры C-API
 * приходят из {@code native/include/wmloader/wml_api.h}, и до их публикации создавать
 * {@code downcallHandle} с угаданными дескрипторами нельзя — ошибка дескриптора это не
 * «не работает», а падение процесса. Поэтому вызовы появятся в M2, а сейчас проверяется
 * готовность: имена из {@link #REQUIRED_SYMBOLS}, найденные через {@code SymbolLookup}.
 */
public final class WmBridge implements AutoCloseable {

    private static final Logger LOG = Logger.getLogger("WmLoader");

    /** Имена символов ядра. Единственное место, которое правится при появлении wml_api.h. */
    public static final String[] REQUIRED_SYMBOLS = {
        "wml_api_version", "wml_ring_create", "wml_load_all", "wml_pump", "wml_shutdown"
    };

    private final Path library;
    private final Arena arena;
    private final SymbolLookup lookup;
    private final Map<String, MemorySegment> symbols;

    private WmBridge(Path library, Arena arena, SymbolLookup lookup, Map<String, MemorySegment> symbols) {
        this.library = library;
        this.arena = arena;
        this.lookup = lookup;
        this.symbols = symbols;
    }

    /**
     * Загружает библиотеку ядра через {@link System#load}: штатный учёт загрузчика не даст
     * загрузить одну и ту же библиотеку дважды (в отличие от {@code SymbolLookup.libraryLookup}).
     */
    public static WmBridge open(Path dylib) throws IOException {
        Path absolute = dylib.toAbsolutePath();
        if (!absolute.toFile().isFile()) {
            throw new IOException("библиотека ядра не найдена: " + absolute);
        }
        System.load(absolute.toString());
        Arena arena = Arena.ofShared();
        SymbolLookup lookup = SymbolLookup.loaderLookup();
        Map<String, MemorySegment> found = new LinkedHashMap<>();
        for (String symbol : REQUIRED_SYMBOLS) {
            Optional<MemorySegment> address = lookup.find(symbol);
            address.ifPresent(segment -> found.put(symbol, segment));
        }
        WmBridge bridge = new WmBridge(absolute, arena, lookup, found);
        if (found.size() != REQUIRED_SYMBOLS.length) {
            StringBuilder missing = new StringBuilder();
            for (String symbol : REQUIRED_SYMBOLS) {
                if (!found.containsKey(symbol)) {
                    missing.append(missing.length() == 0 ? "" : ", ").append(symbol);
                }
            }
            LOG.warning("в " + absolute.getFileName() + " отсутствуют символы: " + missing
                    + " — мост остаётся в режиме проверки, события в натив не уходят");
        }
        return bridge;
    }

    public boolean has(String symbol) {
        return symbols.containsKey(symbol);
    }

    public Optional<MemorySegment> address(String symbol) {
        return Optional.ofNullable(symbols.get(symbol));
    }

    public SymbolLookup lookup() {
        return lookup;
    }

    public Arena arena() {
        return arena;
    }

    public Path library() {
        return library;
    }

    public String describe() {
        return library.getFileName() + " (" + symbols.size() + "/" + REQUIRED_SYMBOLS.length + " символов)";
    }

    /** Имя библиотеки ядра для профиля запуска: {@code libwmloader.dylib} / {@code .so} / {@code .dll}. */
    public static String defaultLibraryName() {
        String os = System.getProperty("os.name", "").toLowerCase();
        if (os.contains("mac")) {
            return "libwmloader.dylib";
        }
        if (os.contains("win")) {
            return "wmloader.dll";
        }
        return "libwmloader.so";
    }

    public static Path resolve(Path home, String configured) {
        Path candidate = Path.of(configured);
        return candidate.isAbsolute() ? candidate : home.resolve(candidate);
    }

    @Override
    public void close() {
        arena.close();
    }

    @Override
    public String toString() {
        return "WmBridge[" + new File(library.toString()).getName() + "]";
    }
}
