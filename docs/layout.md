<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# Карта репозитория

Что где лежит, зачем и что можно менять, не спрашивая автора. Порядок чтения для новичка —
тот же, что в [quickstart.md](quickstart.md): `README.md` → `docs/` → `examples/`.

```
WmLoader/
  CMakeLists.txt        корневая сборка: ядро, wmprofile, тесты
  README.md             что это, предусловия, сборка, контракт WrkMine
  CHANGELOG.md          что менялось по версиям
  LICENSE, NOTICE       PolyForm Strict 1.0.0 + сторонние компоненты
  AI-NOTICE.md, llms.txt  правила для ИИ-ассистентов и краткая сводка
  cmake/                cmake-модули: поиск WrkMine, сборка Java, локальные пути
  native/               нативное ядро (C++20): мета, ABI, моды, кольцо, события
  java/                 Java-часть: агент, трансформер, мост, реестр, профиль
  tools/                служебные скрипты и генератор профиля запуска
  tests/                интеграционные, живые и нагрузочные проверки
  examples/             моды-образцы и их selftest-скрипты
  docs/                 эта документация
  third_party/          ASM (BSD-3), без изменений
```

## `native/` — нативное ядро

| Путь | Что внутри |
|---|---|
| `include/wmloader/wml_api.h` | **публичный C-API** ядра: 40+ функций, коды `WML_ERR_*`, структуры `wml_mod_info`, `wml_meta_info` |
| `src/meta/` | разбор `.wmMeta` (WMTA/2, 3, 4), проверка целостности и битов `flags` |
| `src/abi/` | сигнатуры, раскладка типов, вызов экспортов мода (`wml_call`) |
| `src/mod/` | скан `mods/`, кеш сборки, зависимости, `dlopen`/`wm_init`, выгрузка |
| `src/event/` | подписки, `@prio`, `@cancel`, диспетчеризация |
| `src/ring/` | SPSC-кольцо J2N/N2J: публикация, памп, ответы, счётчики |
| `src/host/` | реализация C-API: `wml_submit`, `wml_set_tick_event`, снимок, команды |
| `src/fault/` | сторож падений мода: сигнал → `FAULT` → мод выключается |
| `src/world/` | снимок мира (ключи — `api/snapshot.tsv`) |
| `api/org.wmloader.api/` | **пакет для мода**: `Wm.wmLink` (мост), `GameEvent.wmClass` |
| `api/snapshot.tsv` | таблица «ключ → поле снимка» — единственный источник правды |
| `generated/` | код, сгенерированный из таблиц (`snapshot.gen.h`, `WmlSnapshot.java`) |
| `tools/wml_smoke/` | самопроверка ядра: `hash`, `meta`, `state`, `tick`, `guard`, `deps` |
| `docs/native-api.md` | внутреннее устройство: раскладка кольца, порядок проверок |
| `tests/` | фикстуры модов для проверок ядра |

Менять: только вместе с владельцем ядра. Публичный контракт — `wml_api.h` и формат `.wmMeta`:
изменение ломает моды, поэтому оно идёт через `WML_ABI_VERSION` и биты `flags`.

## `java/` — Java-часть

| Путь | Что внутри |
|---|---|
| `src/main/java/net/wmloader/bootstrap/` | `WmPremain` (агент режима A), `WmBootstrap` (свой ClassLoader), `WmConfig` |
| `src/main/java/net/wmloader/transform/` | ASM-трансформер и инъекторы точек |
| `src/main/java/net/wmloader/profile/` | профиль версии, резолвер точек, `PointIndex` |
| `src/main/java/net/wmloader/bridge/` | `WmBridge` — FFM-мост к ядру, `RingBuffer` |
| `src/main/java/net/wmloader/runtime/` | шина событий, хуки, журнал `WmLog`, `WmRuntime` |
| `src/main/java/net/wmloader/registry/` | регистрация блоков/предметов (`RegistryBridge`, `JsonContent`), креатив |
| `profiles/minecraft-26.3.json` | **профиль версии** — данные, а не код: новая версия = новый JSON |
| `build.sh` / `build.gradle.kts` / `gradlew` | сборка: офлайн `javac` (+ `jar`) или Gradle |
| `run/` | рабочий каталог `runServer`/`runClient`: `wmloader.json`, `mods/`, `logs/` |

Менять: только вместе с владельцем Java-части. Точки инъекции живут в профиле, поэтому новая
версия игры не требует правок Java-кода.

## `tools/` — скрипты и профиль запуска

| Путь | Что внутри |
|---|---|
| `wmprofile/` | генератор и проверка профиля запуска (`versions`, `generate`, `install`, `check`) |
| `run-client.sh` | обёртка над Gradle-задачами `runClient`/`runServer` |
| `install.sh`, `fetch-vanilla.sh` | установка загрузчика и скачивание ванильного jar |
| `check-all.sh`, `check-spdx.sh`, `nightly-report.sh` | сводные проверки и отчёты |
| `git-hooks/commit-msg` | хук, отклоняющий сообщения коммитов с чужими трейлерами |

Менять: осторожно; это общие для всех потоков скрипты. Свою версию лучше писать рядом и
предлагать правку, чем ломать чужой прогон.

## `tests/` — проверки

| Путь | Что внутри |
|---|---|
| `integration/` | сборка модов, мета, кэш, `dlopen`, C-ABI (ctest) |
| `live/` | живой прогон в настоящей игре: `run.sh`, `check_log.sh`, режимы `server`/`content`/`crash-*` |
| `bench/` | стенд производительности (`wmlo_bench`, TSV-результаты) |
| `mods/` | моды-фикстуры для ctest |

## `examples/` — моды-образцы

Каждый каталог — самостоятельный мод со своим `README.md` и `selftest.sh`:

| Пример | Чему учит |
|---|---|
| `hello-block` | блок и предмет через Java-провайдер контента |
| `mod` | минимальный мод: `on load`/`on unload`, событие тика |
| `tick-logic` | логика на тике: окно, порог, состояние |
| `event-guard` | приоритеты и `@cancel` |
| `flagship` | «Фонарь»: блок, предмет, событие использования, кулдаун, снимок, команда |
| `self-subscribe` | подписка из кода мода через мост |
| `self-unload` | мод сам просит выгрузить себя |
| `graceful-exit` | мод отказывается работать по условию и не падает |
| `read-world` | чтение снимка мира |
| `world-cmd` | команда «мод → игра» и ответ на неё |
| `multi-field` | несколько ссылочных полей одного типа в событии |
| `harness/` | общий хост для selftest-скриптов |

Менять: **можно** — это учебные моды. Свой мод лучше писать рядом, взяв один из них за образец.

## `docs/` — что вы читаете

| Файл | Кому |
|---|---|
| `index.md` | оглавление и статус |
| `quickstart.md` | от клона до мода в игре |
| `modding-guide.md` | руководство автора мода |
| `api-reference.md` | граница мода, событие, тик, C-API, формат меты |
| `cookbook.md` | десять готовых рецептов |
| `troubleshooting.md` | частые отказы |
| `layout.md` | эта карта |

Менять: **можно** — это документация. Если команда в документе не сработала, это баг документа:
прогоните её и пришлите правку.

## Что можно менять, не спрашивая

| Каталог | Правило |
|---|---|
| `docs/` | свободно: править, дополнять, исправлять команды |
| `examples/` | свободно: новый пример или правка существующего |
| свой отдельный мод вне репозитория | свободно — это ваш код |
| `native/`, `java/` | только с владельцем: публичный контракт и поведение загрузчика |
| `tools/`, `tests/`, `cmake/` | осторожно: общие прогоны, ошибка ломает проверки всем |
| `third_party/` | нельзя: ASM и BLAKE3 вендорены под своими лицензиями |
| `LICENSE`, `NOTICE`, `AI-NOTICE.md`, `llms.txt` | нельзя: лицензию и уведомления менять запрещено |

## Поток сборки и проверок

```bash
cp cmake/local-paths.cmake.example cmake/local-paths.cmake
cmake -G Ninja -S . -B build -DWMLOADER_BUILD_NATIVE=ON && cmake --build build
cd build && ctest --output-on-failure          # интеграционные проверки
cd .. && bash tests/live/run.sh                # живой прогон (сервер без окна)
./tools/check-spdx.sh                          # SPDX-шапки во всех файлах
```
