# WmLoader — Java-часть (M1)

Скелет Java-стороны загрузчика: профиль версии как данные, резолв точек против настоящего jar,
трансформер на ASM, `premain`-агент, мост к нативному ядру и кольцевой буфер.

Ничего от Fabric/Forge/Mixin: только JDK 25 и ASM (вложен в агент).

## Сборка

Gradle на машине нет, поэтому сборка — `javac` + `jar`:

```bash
cd WmLoader/java
./build.sh
```

Переменные: `JAVA_HOME` (по умолчанию `/Users/bogdanhytokovich/Library/Java/JavaVirtualMachines/openjdk-25.0.2/Contents/Home`),
`ASM_DIR` (по умолчанию `lib/asm`). Когда WMLO-5 вендорит ASM в `third_party/asm/`, достаточно
`ASM_DIR=../third_party/asm ./build.sh` — код менять не нужно.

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
