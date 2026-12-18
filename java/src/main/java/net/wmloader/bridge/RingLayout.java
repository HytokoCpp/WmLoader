// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

package net.wmloader.bridge;

/**
 * Раскладка блока кольца, полученная от ядра функцией {@code wml_ring_layout}.
 * Смещения — данные, а не константы Java-стороны: при смене раскладки в ядре меняется только
 * {@code layout_version}, и Java либо принимает её, либо отказывается работать.
 */
public record RingLayout(
        long headOffset,
        long tailOffset,
        int capacityJ2n,
        int maskJ2n,
        long dataOffsetJ2n,
        int capacityN2j,
        int maskN2j,
        long dataOffsetN2j,
        long replyOffset,
        int replySlots,
        int maxRecord,
        int layoutVersion,
        long descHash,
        long totalBytes) {

    /** Версия раскладки, которую понимает эта сборка Java-стороны. */
    public static final int SUPPORTED_VERSION = 1;

    public static final int WORDS = 14;

    /** @throws IllegalStateException если ядро вернуло незнакомую версию раскладки. */
    public static RingLayout fromWords(long[] words) {
        if (words == null || words.length < WORDS) {
            throw new IllegalStateException("wml_ring_layout вернул " + (words == null ? 0 : words.length)
                    + " значений, ожидалось " + WORDS);
        }
        int version = (int) words[11];
        if (version != SUPPORTED_VERSION) {
            throw new IllegalStateException("раскладка кольца версии " + version
                    + ", эта сборка WmLoader понимает только " + SUPPORTED_VERSION
                    + " — обновите java-часть");
        }
        return new RingLayout(
                words[0],
                words[1],
                (int) words[2],
                (int) words[3],
                words[4],
                (int) words[5],
                (int) words[6],
                words[7],
                words[8],
                (int) words[9],
                (int) words[10],
                version,
                words[12],
                words[13]);
    }

    public String describe() {
        return "layout v" + layoutVersion + ": j2n cap=" + capacityJ2n + " data@" + dataOffsetJ2n
                + ", n2j cap=" + capacityN2j + " data@" + dataOffsetN2j
                + ", maxRecord=" + maxRecord + ", total=" + totalBytes;
    }
}
