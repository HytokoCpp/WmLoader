// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.meta;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * Чтение {@code .wmMeta} (WMTA/2…4) — ровно столько, сколько нужно Java-стороне,
 * чтобы собрать payload события: типы с полями (имя, тип, смещение, размер).
 *
 * Формат разбирается по факту, как его читает ядро ({@code native/src/meta/wmta2.cpp});
 * единственное различие — здесь нет разбора таблиц функций и зависимостей: секции
 * пропускаются по счётчикам, потому что кадр события их не касается.
 */
public final class WmMeta {

    private static final int MAX_COUNT = 1 << 20;
    private static final int MAX_STRING = 1 << 20;

    public static final int KIND_STRUCT = 1;
    public static final int KIND_CLASS = 2;
    public static final int KIND_INTERFACE = 3;
    public static final int KIND_EVENT = 4;
    public static final int KIND_NATIVE = 5;
    public static final int KIND_ENUM = 6;

    /** Одно поле типа: имя, тип из меты, смещение от начала значения, размер. */
    public record Field(String name, String type, long offset, long size) {
    }

    public record Type(int kind, String fqn, long size, long align, long instanceSize, List<Field> fields) {

        public String name() {
            int slash = fqn.lastIndexOf('/');
            return slash < 0 ? fqn : fqn.substring(slash + 1);
        }

        public Field field(String name) {
            for (Field field : fields) {
                if (field.name().equals(name)) {
                    return field;
                }
            }
            return null;
        }
    }

    public record Event(String fqn, String on, int prio, boolean cancel) {
    }

    private final int formatVersion;
    private final String target;
    private final String packageName;
    private final List<Type> types;
    private final List<Event> events;

    private WmMeta(int formatVersion, String target, String packageName, List<Type> types, List<Event> events) {
        this.formatVersion = formatVersion;
        this.target = target;
        this.packageName = packageName;
        this.types = types;
        this.events = events;
    }

    public int formatVersion() {
        return formatVersion;
    }

    public String target() {
        return target;
    }

    public String packageName() {
        return packageName;
    }

    public List<Type> types() {
        return types;
    }

    public List<Event> events() {
        return events;
    }

    /**
     * Тип по имени из меты: {@code "pkg/Type"}, {@code "Type"} или {@code "Type$arg"}.
     * {@code null} — в этой мете такого типа нет.
     */
    public Type findType(String query) {
        for (Type type : types) {
            if (type.fqn().equals(query) || type.name().equals(query)) {
                return type;
            }
        }
        for (Type type : types) {
            if (type.fqn().endsWith("/" + query)) {
                return type;
            }
        }
        return null;
    }

    public static WmMeta read(Path path) throws IOException {
        return parse(Files.readAllBytes(path), path.toString());
    }

    public static WmMeta parse(byte[] bytes, String origin) throws IOException {
        Reader reader = new Reader(ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN), origin);
        if (bytes.length < 12 || bytes[0] != 'W' || bytes[1] != 'M' || bytes[2] != 'T' || bytes[3] != 'A') {
            throw reader.bad("нет сигнатуры WMTA");
        }
        reader.position(4);
        int formatVersion = reader.u16();
        if (formatVersion < 2 || formatVersion > 4) {
            throw reader.bad("формат .wmMeta " + formatVersion + ", поддерживаются 2, 3 и 4");
        }
        reader.u16();
        int flags = reader.u32();
        String target = reader.str();
        String library = reader.str();
        if (formatVersion >= 3) {
            reader.str();
        }
        reader.skip(32);
        reader.skip(32);
        boolean nativeFuncs = (flags & 2) != 0 || formatVersion >= 4;

        String packageName = "";
        int packages = reader.count();
        for (int index = 0; index < packages; index++) {
            String name = reader.str();
            reader.str();
            if (!name.isEmpty()) {
                packageName = name;
            }
        }
        skipPairs(reader, reader.count());
        skipPairs(reader, reader.count());
        int resolved = reader.count();
        for (int index = 0; index < resolved; index++) {
            reader.str();
            reader.str();
            reader.str();
            reader.skip(32);
            int symbols = reader.count();
            for (int symbol = 0; symbol < symbols; symbol++) {
                reader.str();
            }
        }

        List<Type> types = new ArrayList<>();
        int typeCount = reader.count();
        for (int index = 0; index < typeCount; index++) {
            int kind = reader.u32();
            String fqn = reader.str();
            long size = reader.u64();
            long align = reader.u64();
            long instanceSize = reader.u64();
            reader.str();
            int fieldCount = reader.count();
            List<Field> fields = new ArrayList<>(fieldCount);
            for (int fieldIndex = 0; fieldIndex < fieldCount; fieldIndex++) {
                String name = reader.str();
                String type = reader.str();
                long offset = reader.u64();
                long fieldSize = reader.u64();
                fields.add(new Field(name, type, offset, fieldSize));
            }
            skipStrings(reader, reader.count());
            skipStrings(reader, reader.count());
            types.add(new Type(kind, fqn, size, align, instanceSize, List.copyOf(fields)));
        }

        skipPairs(reader, reader.count());
        int funcs = reader.count();
        for (int index = 0; index < funcs; index++) {
            reader.str();
            reader.str();
            reader.str();
            reader.str();
            reader.u8();
            if (nativeFuncs) {
                reader.u32();
                reader.str();
                reader.str();
            }
        }
        int vtables = reader.count();
        for (int index = 0; index < vtables; index++) {
            reader.str();
            skipStrings(reader, reader.count());
        }
        List<Event> events = new ArrayList<>();
        int eventCount = reader.count();
        for (int index = 0; index < eventCount; index++) {
            String fqn = reader.str();
            String on = reader.str();
            int prio = reader.i32();
            boolean cancel = reader.u8() != 0;
            reader.str();
            reader.str();
            events.add(new Event(fqn, on, prio, cancel));
        }
        reader.skip(32);
        reader.checkExhausted();
        return new WmMeta(formatVersion, target, packageName, List.copyOf(types), List.copyOf(events));
    }

    private static void skipPairs(Reader reader, int count) throws IOException {
        for (int index = 0; index < count; index++) {
            reader.str();
            reader.str();
        }
    }

    private static void skipStrings(Reader reader, int count) throws IOException {
        for (int index = 0; index < count; index++) {
            reader.str();
        }
    }

    private static final class Reader {

        private final ByteBuffer buffer;
        private final String origin;

        Reader(ByteBuffer buffer, String origin) {
            this.buffer = buffer;
            this.origin = origin;
        }

        void position(int value) {
            buffer.position(value);
        }

        int u8() throws IOException {
            need(1);
            return buffer.get() & 0xFF;
        }

        int u16() throws IOException {
            need(2);
            return buffer.getShort() & 0xFFFF;
        }

        int u32() throws IOException {
            need(4);
            return buffer.getInt();
        }

        int i32() throws IOException {
            need(4);
            return buffer.getInt();
        }

        long u64() throws IOException {
            need(8);
            return buffer.getLong();
        }

        String str() throws IOException {
            int length = u32();
            if (length < 0 || length > MAX_STRING) {
                throw bad("неправдоподобная длина строки: " + length);
            }
            need(length);
            byte[] bytes = new byte[length];
            buffer.get(bytes);
            return new String(bytes, StandardCharsets.UTF_8);
        }

        void skip(int bytes) throws IOException {
            need(bytes);
            buffer.position(buffer.position() + bytes);
        }

        int count() throws IOException {
            int value = u32();
            if (value < 0 || value > MAX_COUNT) {
                throw bad("неправдоподобный счётчик записей: " + value);
            }
            return value;
        }

        void checkExhausted() throws IOException {
            if (buffer.hasRemaining()) {
                throw bad("лишние байты после trailer: " + buffer.remaining());
            }
        }

        private void need(int bytes) throws IOException {
            if (buffer.remaining() < bytes) {
                throw bad("файл усечён на смещении " + buffer.position());
            }
        }

        IOException bad(String message) {
            return new IOException("<" + origin + ">: " + message);
        }
    }
}
