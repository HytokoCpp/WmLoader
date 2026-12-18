// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.test;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import net.wmloader.bridge.WmBridge;
import net.wmloader.runtime.SnapshotKeys;

/**
 * Схема снимка мира: ключи Java-стороны совпадают с {@code native/api/snapshot.tsv},
 * а константа {@link SnapshotKeys#SCHEMA_WORD} — с тем, что ядро считает от
 * {@link SnapshotKeys#SOURCE_DIGEST}.
 *
 * Без этой проверки расхождение полей видно только в живой игре: мод читает не то
 * поле и получает нули. blake3 в Java не считается — слово схемы сверяется
 * настоящим хешером ядра ({@code wml_hash_file}) на файле с текстом дайджеста.
 */
public final class SnapshotSchemaTest {

    public static void main(String[] args) throws Exception {
        Path repoRoot = TestSupport.repoRoot().getParent();
        Path table = repoRoot.resolve("native/api/snapshot.tsv");
        TestSupport.check(Files.isRegularFile(table), "таблица полей на месте: " + table);
        checkTable(Files.readAllLines(table));

        Path lib = Path.of(System.getProperty("wmloader.native", "/tmp/wmloader-build/libwmloader.dylib"));
        if (!Files.isRegularFile(lib)) {
            System.out.println("SnapshotSchemaTest: ядро " + lib + " не найдено — сверка схемы с ядром пропущена");
            System.exit(TestSupport.finish("SnapshotSchemaTest"));
        }
        WmBridge bridge = WmBridge.open(lib);
        try {
            TestSupport.checkEquals(SnapshotKeys.SCHEMA_WORD, bridge.snapshotSchema(),
                    "wml_snapshot_schema() совпадает с Java SCHEMA_WORD");
            Path digestFile = Files.createTempFile("wm-digest-", ".txt");
            Files.writeString(digestFile, SnapshotKeys.SOURCE_DIGEST);
            String hex = bridge.hashFileText(digestFile, "blake3");
            System.out.println("  blake3(" + SnapshotKeys.SOURCE_DIGEST.substring(0, 16) + "…) = " + hex);
            long word = littleEndianWord(hex);
            TestSupport.checkEquals(SnapshotKeys.SCHEMA_WORD, word,
                    "SCHEMA_WORD = первые 4 байта blake3(SOURCE_DIGEST) как LE u32");
            Files.deleteIfExists(digestFile);

            bridge.createRing(-1);
            System.out.println("  CTRL+0x48 после создания кольца: 0x"
                    + Long.toHexString(bridge.ctrlSnapshotHash()));
        } finally {
            bridge.shutdown();
            bridge.close();
        }
        System.exit(TestSupport.finish("SnapshotSchemaTest"));
    }

    /** Ключи, имена и типы из tsv против констант Java-стороны. */
    private static void checkTable(List<String> lines) {
        record Row(int key, String name, String type) {
        }
        List<Row> rows = new ArrayList<>();
        for (String line : lines) {
            if (line.isBlank() || line.startsWith("#")) {
                continue;
            }
            String[] parts = line.split("\t");
            if (parts.length < 3) {
                continue;
            }
            rows.add(new Row(Integer.parseInt(parts[0].trim()), parts[1].trim(), parts[2].trim()));
        }
        TestSupport.checkEquals(SnapshotKeys.FIELD_COUNT, rows.size(), "полей в таблице столько же, сколько в Java");
        for (Row row : rows) {
            switch (row.name()) {
                case "tick" -> TestSupport.checkEquals(SnapshotKeys.TICK, row.key(), "ключ tick");
                case "game_time" -> TestSupport.checkEquals(SnapshotKeys.GAME_TIME, row.key(), "ключ game_time");
                case "day_time" -> TestSupport.checkEquals(SnapshotKeys.DAY_TIME, row.key(), "ключ day_time");
                case "day_count" -> TestSupport.checkEquals(SnapshotKeys.DAY_COUNT, row.key(), "ключ day_count");
                case "dimension" -> TestSupport.checkEquals(SnapshotKeys.DIMENSION, row.key(), "ключ dimension");
                case "dedicated" -> TestSupport.checkEquals(SnapshotKeys.DEDICATED, row.key(), "ключ dedicated");
                case "paused" -> TestSupport.checkEquals(SnapshotKeys.PAUSED, row.key(), "ключ paused");
                case "player_present" -> TestSupport.checkEquals(SnapshotKeys.PLAYER_PRESENT, row.key(), "ключ player_present");
                case "px" -> TestSupport.checkEquals(SnapshotKeys.PX, row.key(), "ключ px");
                case "py" -> TestSupport.checkEquals(SnapshotKeys.PY, row.key(), "ключ py");
                case "pz" -> TestSupport.checkEquals(SnapshotKeys.PZ, row.key(), "ключ pz");
                case "yaw" -> TestSupport.checkEquals(SnapshotKeys.YAW, row.key(), "ключ yaw");
                case "pitch" -> TestSupport.checkEquals(SnapshotKeys.PITCH, row.key(), "ключ pitch");
                case "health" -> TestSupport.checkEquals(SnapshotKeys.HEALTH, row.key(), "ключ health");
                case "max_health" -> TestSupport.checkEquals(SnapshotKeys.MAX_HEALTH, row.key(), "ключ max_health");
                case "food" -> TestSupport.checkEquals(SnapshotKeys.FOOD, row.key(), "ключ food");
                case "xp_level" -> TestSupport.checkEquals(SnapshotKeys.XP_LEVEL, row.key(), "ключ xp_level");
                case "on_ground" -> TestSupport.checkEquals(SnapshotKeys.ON_GROUND, row.key(), "ключ on_ground");
                case "selected_slot" -> TestSupport.checkEquals(SnapshotKeys.SELECTED_SLOT, row.key(), "ключ selected_slot");
                case "player_count" -> TestSupport.checkEquals(SnapshotKeys.PLAYER_COUNT, row.key(), "ключ player_count");
                case "entity_count" -> TestSupport.checkEquals(SnapshotKeys.ENTITY_COUNT, row.key(), "ключ entity_count");
                case "rain_level" -> TestSupport.checkEquals(SnapshotKeys.RAIN_LEVEL, row.key(), "ключ rain_level");
                case "moon_phase" -> TestSupport.checkEquals(SnapshotKeys.MOON_PHASE, row.key(), "ключ moon_phase");
                default -> TestSupport.check(false, "имя поля из таблицы знает Java: " + row.name());
            }
        }
    }

    private static long littleEndianWord(String hex) {
        long value = 0;
        for (int index = 0; index < 8; index += 2) {
            long pair = Long.parseLong(hex.substring(index, index + 2), 16);
            value |= pair << (index * 4);
        }
        return value & 0xFFFFFFFFL;
    }
}
