# WmLoader — Java-часть

<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

Сторона загрузчика, которая живёт в JVM: профиль версии как данные, трансформер на ASM,
агент (`premain`), мост в нативное ядро через `java.lang.foreign`, регистрация контента,
креатив, шина событий и публикация снимка мира.

Никакого Fabric/Forge/Mixin: только JDK 25 и ASM.

## Сборка

Gradle-проект на Kotlin DSL, toolchain 25. ASM берётся локально из `../third_party/asm`
(офлайн); если каталога нет — из Maven Central.

```bash
cd WmLoader/java
./gradlew jar agentJar          # или: gradle jar agentJar
```

| артефакт | что внутри |
|---|---|
| `build/libs/wmloader.jar` | классы ядра |
| `build/libs/wmloader-agent.jar` | ядро + ASM, релоцированный в `net.wmloader.shaded.asm`, манифест `Premain-Class` |

Требования: JDK 25 (Gradle берёт toolchain сам), каталог `../third_party/asm` с `asm*.jar`.

## Запуск игры

Задачи берут **официальную ванильную установку** из каталога проекта: `runtime/<id>/`
(`<id>.json`, `<id>.jar`, `libraries/**`). Её готовит поток сборки (`tools/fetch-vanilla.sh`).
Модифицированные сборки (`26.3-mcp`, `HytoCraft`) по умолчанию не используются: подключить
их можно только явно (`-Pversion=26.3-mcp` или `-PminecraftHome=…`), и в лог уходит предупреждение,
что это не ванильный клиент.

```bash
./gradlew runServer                       # dedicated-сервер, без окна — основной способ смотреть логи
./gradlew runClient                       # настоящий клиент (открывает окно, нужно разрешение владельца)
```

Параметры:

| флаг | смысл |
|---|---|
| `-Pversion=26.3` | id версии (по умолчанию `26.3`, официальный клиент) |
| `-PruntimeDir=runtime` | каталог официальных установок |
| `-PminecraftHome=<dir>` | явно взять установку в формате лаунчера (в лог идёт предупреждение) |
| `-Pmods=run/mods` | каталог модов (по умолчанию `run/mods`); внутри — подкаталог на мод с `*.dylib` + `*.wmMeta` |
| `-Pnative=<path>` | путь к `libwmloader.dylib`; иначе ищется в `WM_NATIVE_LIB`, `../build/*/native`, `../build-native` |
| `-PrequireNative=true` | не запускать игру, если ядро не найдено |
| `-Passets=<dir>` | каталог assets; иначе `runtime/<id>/assets`, иначе (только на чтение) из лаунчера |
| `-PgameDir=…`, `-PrunDir=run` | каталог запуска (там `wmloader.json`, `logs/`, `mods/`, `server/`) |
| `-Pusername=…` | имя игрока для клиента |

Что делает задача перед стартом:

1. ищет клиент (официальная установка → явный `-PminecraftHome`) и падает с внятным сообщением,
   если ничего нет — тихого отката на чужой клиент не бывает;
2. находит нативное ядро и **пишет его абсолютный путь** в `run/wmloader.json` (относительные
   пути раньше приводили к «ядро не найдено»); не нашло — предупреждение до старта игры
   (или отказ при `-PrequireNative=true`);
3. собирает classpath и JVM-аргументы из version json, добавляет
   `-javaagent:wmloader-agent.jar`, `--enable-native-access=ALL-UNNAMED`,
   `--sun-misc-unsafe-memory-access=allow` (иначе JDK 25 ругается на LWJGL), для клиента —
   `-XstartOnFirstThread`;
4. кладёт `profiles/minecraft-26.3.json` в каталог запуска и создаёт `wmloader.json`, если его нет.

## Где логи

| файл | что там |
|---|---|
| `run/logs/wmloader.log` | лог загрузчика: резолв профиля, установка трансформера, подключение ядра, моды, регистрация контента, итог по шине |
| консоль Gradle | то же самое плюс вывод игры |

Что искать в `wmloader.log`:

```
профиль minecraft-26.3: Minecraft 26.3, точек 46, Java 25
трансформер установлен: классов в индексе 10, точек 30
нативное ядро подключено: libwmloader.dylib abi 2 build …
мод 0 wmexample [loaded] meta v3 callAbi 1
блок wmexample:glow_cube: состояний 1, все с id
RegistryBridge: зарегистрировано 3 записей [block …, item …]
креатив-приёмка: вкладка 'itemGroup.buildingBlocks' содержит 476 стаков, из них контента 1 [wmexample:glow_cube]
итог: трансформировано классов 9, срабатываний advice 2784; шина: тиков 718, записей в натив 718; …
```

Проблемы читаются так:

| строка | что значит |
|---|---|
| `нативное ядро не найдено` | ядро не собрано или путь неверный: `cmake -G Ninja -S ../native -B ../build/native && cmake --build ../build/native` |
| `нет символов: [...]` | ядро и java-часть разной сборки — пересоберите ядро |
| `ABI ядра N, java-сторона ждёт 2` | то же самое, расхождение ABI |
| `мод … [failed] причина: неподдерживаемая версия формата .wmMeta` | мод собран другой версией компилятора — пересоберите `wrkmine build` |
| `аудит: N состояний без id` | блок станет воздухом: не досчитан `BLOCK_STATE_REGISTRY` |
| `FAULT` в итоговой строке шины | мод уронил обработчик; ядро изолирует, смотрите `reason` мода |

## Добавить свой мод

```bash
mkdir -p run/mods/my-mod
wrkmine build path/to/mod --out run/mods/my-mod     # → lib<Mod>.dylib + <Mod>.wmMeta
./gradlew runServer -Pmods=run/mods
```

Контент (блоки/предметы) объявляется либо Java-провайдером в `wmloader.json`
(`"contentProviders": ["net.wmloader.examples.ExampleContent"]`, класс на класспуте игры),
либо данными в `content.json` рядом с конфигом:

```json
{ "blocks": [{ "id": "wmexample:glow_cube", "hardness": 1.5 }],
  "items":  [{ "id": "wmexample:glow_dust", "stack": 64 }],
  "blockItems": ["wmexample:glow_cube"] }
```

`blockItems` по умолчанию — все объявленные блоки: без предмета блок не выдашь и не увидишь
в креативе.

## Тесты

```bash
./gradlew testFast      # без jar игры: инъекторы, кольцо, поля, шина
./gradlew testGame      # нужен client.jar (+ для части тестов libwmloader.dylib и wrkmine)
```

`test` в Gradle отключён намеренно: тесты — обычные `main()`, их гоняет `testFast`/`testGame`
(каждый в отдельной JVM, изоляция полная). Эталонный jar: `-Dwm.game.jar=<path>` → `runtime/26.3/` → `WM_GAME_JAR`; модифицированная сборка —
только по `-Dwmlo.modified=true`. Если официальной установки нет, игровые тесты печатают `SKIP`
с командой сборки установки, а не падают. Ядро — `-Dwmloader.native=<path>`.

Полный набор тем же кодом без Gradle: `./run-tests.sh` (использует `build.sh`, если Gradle нет).
