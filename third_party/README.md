<!-- SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
     SPDX-License-Identifier: LicenseRef-WmLoader-1.0 -->

# third_party — сторонние компоненты

В этом каталоге лежит ровно один сторонний компонент: **ASM** — библиотека для чтения и записи
байткода Java, на ней работает трансформер точек инъекции. Ничего другого мы не вендорим;
компилятор WrkMine и его `stdlib` в репозиторий не входят.

## ASM 9.11.1

Взято из Maven Central, файлы не изменялись. Сверить можно двумя способами: по контрольной
сумме (ниже и в `asm/SHA256SUMS`, проверка одной командой) или скачав архив заново по ссылке.

| файл | sha256 | откуда |
|---|---|---|
| `asm/asm-9.11.1.jar` | `ae4e6e10d59d0a1500317764b21881ad883f8550e33c66e6142f7032c6fb566c` | https://repo1.maven.org/maven2/org/ow2/asm/asm/9.11.1/asm-9.11.1.jar |
| `asm/asm-tree-9.11.1.jar` | `2b15c3c1b288a9fad3bb2cd6d988ba9521554914ed1f2a2029141fa3f483154a` | https://repo1.maven.org/maven2/org/ow2/asm/asm-tree/9.11.1/asm-tree-9.11.1.jar |
| `asm/asm-commons-9.11.1.jar` | `6a5095ec53726156a78b2cd2efd45bc4e877754eca7c234f61224a53d6bfa661` | https://repo1.maven.org/maven2/org/ow2/asm/asm-commons/9.11.1/asm-commons-9.11.1.jar |
| `asm/asm-util-9.11.1.jar` | `23fdffacdfc38f447cbd8b80e058f462451fa5d4709e437067d530fa6513579d` | https://repo1.maven.org/maven2/org/ow2/asm/asm-util/9.11.1/asm-util-9.11.1.jar |
| `asm/asm-analysis-9.11.1.jar` | `3a91769287d0a186333d6e384e5d4eec37e4b8f705dcf920ff4aea4cc452fac2` | https://repo1.maven.org/maven2/org/ow2/asm/asm-analysis/9.11.1/asm-analysis-9.11.1.jar |

Проверка на месте:

```bash
cd third_party/asm && shasum -a 256 -c SHA256SUMS
```

Лицензия ASM — BSD 3-Clause, Copyright (c) 2000-2011 INRIA, France Telecom (полный текст на
asm.ow2.io и в POM-файлах Maven). Мы её не меняли и не релоцировали классы: архивы кладутся
в `wmloader-agent.jar` как есть, а конфликт версий с чужой ASM на класспуте игры решается
порядком загрузки агента (агент идёт первым).

## Почему архивы лежат в репозитории

Java-часть должна собираться без сети: `java/build.sh` берёт каталог из `ASM_DIR`, а
`cmake/Java.cmake` передаёт туда `third_party/asm`. Это единственные бинарные файлы в
репозитории; всё остальное — исходники.
