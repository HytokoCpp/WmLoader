<!-- SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
     SPDX-License-Identifier: LicenseRef-WmLoader-1.0 -->

# ASM 9.11.1 (вендоренный офлайн-комплект)

`asm`, `asm-tree`, `asm-commons`, `asm-util`, `asm-analysis` версии 9.11.1 — взяты из
Maven Central (`org.ow2.asm`) без изменений, лицензия BSD 3-Clause (см. `../../NOTICE`).

Зачем: Java-часть должна собираться без сети. `java/build.sh` умеет брать каталог через
`ASM_DIR`, и `cmake/Java.cmake` передаёт туда именно `third_party/asm`, если у вас нет
своей копии (`-DWMLOADER_ASM_DIR=...`).

Требование к версии — ASM >= 9.9: Java 25 даёт class-файлы major 69, старые ASM их не читают.

Обновление: заменить jar-набор целиком, поправить версию здесь и в `NOTICE`.
