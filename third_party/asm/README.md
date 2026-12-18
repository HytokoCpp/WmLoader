<!-- SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
     SPDX-License-Identifier: LicenseRef-WmLoader-1.0 -->

# ASM 9.11.1 (вендоренный офлайн-комплект)

Провенанс, sha256 каждого архива и ссылки на Maven Central — в [`../README.md`](../README.md)
и в `SHA256SUMS` рядом с архивами (`shasum -a 256 -c SHA256SUMS`).

`java/build.sh` берёт каталог через `ASM_DIR`, `cmake/Java.cmake` передаёт туда этот каталог,
поэтому Java-часть собирается без сети. Требование к версии — ASM >= 9.9: Java 25 выпускает
class-файлы major 69, более старые ASM их не читают.
