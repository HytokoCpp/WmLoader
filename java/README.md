<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# WmLoader — Java-часть (M1)

Скелет Java-стороны загрузчика: профиль версии как данные, резолв точек против настоящего jar,
трансформер на ASM, `premain`-агент, мост к нативному ядру и кольцевой буфер.

Ничего от Fabric/Forge/Mixin: только JDK 25 и ASM (вложен в агент).

## Сборка

Gradle на машине нет, поэтому сборка — `javac` + `jar`; ASM берётся из `../third_party/asm`:

```bash
cd WmLoader/java
./build.sh
```

Переменные среды:

- `JAVA_HOME` — если не задан, берётся `$(/usr/libexec/java_home -v 25)`; на Linux задайте явно. Нужна именно JDK 25.
- `ASM_DIR` — **главный источник ASM: `third_party/asm/`** (вендоренный комплект, каталог потока сборки).
  Если его нет, скрипт падает обратно на `java/lib/asm/`, но этого каталога в репозитории нет:
  ASM живёт только в `third_party/asm/`, дубликатов не держим.

Артефакты:

| файл | назначение |
|---|---|
| `wmloader.jar` | классы ядра (для `-cp` и для режима B) |
| `wmloader-agent.jar` | ядро + ASM, самодостаточный `-javaagent` |

## Тесты

```bash
WM_REFERENCE_JAR=/path/to/client.jar ./run-tests.sh
```

Без `WM_REFERENCE_JAR` берётся первый найденный путь из `~/Library/Application Support/minecraft/versions/26.3-mcp/26.3-mcp.jar`
и `/tmp/client263.jar`; путь можно задать и как `-Dwm.jar`.

| тест | что доказывает |
|---|---|
| `AdviceExecutionTest` | трансформированный класс загружается JVM, advice срабатывает, поведение метода сохранено |
| `RingBufferTest` | раскладка кольца WMLO-3: публикация, чтение, маркер переноса, переполнение, отброс |
| `ProfileResolveTest` | каждая точка профиля 26.3 находится в настоящем jar по (класс, имя, дескриптор) |
| `TransformSmokeTest` | 13 классов игры из индекса трансформируются, байткод проходит `BasicVerifier`, повторная трансформация не выполняется |
| `ClassLoaderTest` | режим B: классы игры грузятся нашим загрузчиком, библиотеки остаются у parent |

## Запуск (режим A, основной)

```bash
java --enable-native-access=ALL-UNNAMED \
     -javaagent:/path/wmloader-agent.jar \
     -Dwmloader.home=/path/с/wmloader.json \
     -cp client.jar:<библиотеки из version json> \
     net.minecraft.client.main.Main <аргументы игры>
```

`wmloader.json` (см. `wmloader.json.example`) задаёт профиль, каталог профилей, имя нативной
библиотеки и режим. Профиль версии — `profiles/minecraft-26.3.json`, данные, а не код.

Режим B: `-Dwmloader.clientJar=<client.jar>` и `mainClass = net.wmloader.bootstrap.WmBootstrap`;
`client.jar` в этом режиме **не должен** быть в `-cp`.

## Что в M1 и что дальше

Сделано: парсер и валидатор профиля, резолвер с отчётом, `PointIndex`, advice-enter-инъектор,
`WmTransformer` (идемпотентный, с проверкой байткода), `premain`, конфиг, режим B с
`TransformClassLoader`, `WmBridge` (загрузка ядра + проверка символов), `RingBuffer`.

На M2: advice-exit, wrap-return, redirect-call (остальные 3 точки профиля 26.3 — `advice-exit`),
`RegistryBridge` (регистрация предметов/блоков + досчёт `Block.BLOCK_STATE_REGISTRY`),
событийная шина поверх кольца, `wm_init`/`wm_unload` через вызовы ядра по `wml_api.h`,
релокация ASM в агентском jar.
