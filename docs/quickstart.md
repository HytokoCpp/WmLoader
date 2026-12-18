<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# Быстрый старт: от клона до мода в игре

Путь целиком, с командами и ожидаемым выводом. Всё выполнено на этой машине: чистый клон
репозитория, сборка, установка, мод из `examples/` и запуск сервера Minecraft 26.3, в логе
которого видны строки мода.

Время: ~10 минут, из них большая часть — первый `cmake` и `gradle`.

## 0. Что нужно заранее

| Что | Проверка | Ожидаемо |
|---|---|---|
| macOS arm64 (Linux тоже работает) | `uname -m` | `arm64` |
| JDK 25 | `java -version` | `openjdk version "25…"` |
| Компилятор WrkMine и его stdlib | `$WRKMINE --version` | `WrkMine 1.1.1 (LLVM backend)` |
| Установленная игра 26.3 | `ls ~/Library/Application\ Support/minecraft/versions` | каталог версии с `.jar` и `.json` |
| Ассеты | каталог `assets/indexes/34.json` | есть (иначе лаунчер докачает) |

WrkMine в поставку не входит: это отдельная установка. Если его нет в `PATH`, дальше он
передаётся путём — команды ниже это учитывают.

## 1. Клонировать

```bash
git clone https://github.com/HytokoCpp/WmLoader
cd WmLoader
```

```
Cloning into 'WmLoader'...
```

Это публичный репозиторий, но не свободный код: читать и писать свои моды можно, форкать и
распространять — нельзя (PolyForm Strict 1.0.0, см. `LICENSE`).

## 2. Собрать

```bash
cp cmake/local-paths.cmake.example cmake/local-paths.cmake   # пути WrkMine на вашей машине
cmake -G Ninja -S . -B build \
      -DWMLOADER_BUILD_NATIVE=ON \
      -DWMLOADER_WRKMINE_BIN="$WRKMINE"
cmake --build build
```

```
-- wmloader: wrkmine 1.1.1 — …/build/wrkmine
-- wmloader: stdlib WrkMine — …/WrkMine/stdlib
-- wmloader: ASM — 5 jar(ов) в …/third_party/asm
[43/43] Linking CXX executable tests/wmlo_bench
```

Что появилось: `build/native/libwmloader.dylib` (нативное ядро), `build/wmprofile` (профиль
запуска), `build/tests/*` (проверки).

Java-часть:

```bash
cd java
ASM_DIR=$PWD/../third_party/asm ./build.sh
```

```
build: javac (openjdk version "25.0.2" 2026-01-20)
shade: классов 206, перенесено в net/wmloader/shaded/asm/: 149
build: готово
  ядро:  …/java/wmloader.jar
  агент: …/java/wmloader-agent.jar
```

**Типичная ошибка шага.** `cmake` не находит компилятор:

```
-- wmloader: компилятор WrkMine не найден — задайте -DWMLOADER_WRKMINE_BIN=/path/to/wrkmine
```

Это не ошибка конфигурации: без компилятора собирается всё, кроме тестов сборки модов. Задайте
путь и переконфигурируйте.

## 3. Собрать мод из примеров

```bash
cd ..                                        # обратно в корень репозитория
"$WRKMINE" build examples/tick-logic/mod --out /tmp/tick-logic
ls /tmp/tick-logic
```

```
wrkmine: объект "/tmp/tick-logic/TickLogic.o" (target arm64-apple-darwin27.2.0, -O2)
wrkmine: библиотека "/tmp/tick-logic/libTickLogic.dylib"
wrkmine: метаданные "/tmp/tick-logic/TickLogic.wmMeta" (abi blake3:3366ce5f7ab5…)

TickLogic.wmMeta        libTickLogic.dylib
```

Это настоящий мод: он подписан на тик, копит окно 1000 мс и пишет в журнал, когда кадр оказался
дольше 50 мс.

## 4. Запустить игру с модом

Два пути. Первый — самый короткий, через Gradle-задачу репозитория; второй — через профиль
лаунчера, как играют.

### Путь A: `gradlew runServer` (без окна, ~1 минута)

```bash
mkdir -p java/build-native java/run/mods/tick-logic
cp build/native/libwmloader.dylib java/build-native/
cp /tmp/tick-logic/libTickLogic.dylib /tmp/tick-logic/TickLogic.wmMeta java/run/mods/tick-logic/
```

Включить тик в `java/run/wmloader.json` (файл создаётся при первом запуске; правится руками):

```json
{
  "profile": "minecraft-26.3",
  "modsDir": "mods",
  "nativeLib": "../build-native/libwmloader.dylib",
  "mode": "agent",
  "side": "server",
  "events": [ { "id": 1, "fqn": "org.wmloader.examples.ticklogic/TickPayload" } ],
  "tickEventId": 1
}
```

Запуск:

```bash
cd java
./gradlew runServer --console=plain
```

```
WmLoader: сервер стартует, моды из …/java/run/mods, логи в …/java/run/logs
INFO: нативное ядро подключено: libwmloader.dylib abi 2 …
tick-logic: подписан на тик, окно 1000 мс, порог долгого тика 50 мс
[wmloader] inf: мод org.wmloader.examples.ticklogic 1.0.0 загружен (libTickLogic.dylib, типов 3, функций 2, событий 1)
INFO: мод 0 tick-logic [loaded] meta v3 callAbi 1
[Server thread/INFO]: Done (0.144s)! For help, type "help"
tick-logic: долгий тик #2: 52 мс, всего долгих 1
tick-logic: долгий тик #8: 54 мс, всего долгих 2
tick-logic: окно 1 закрыто: 22 тиков, остаток 41 мс
```

Мод в игре, тики идут, обработчик пишет в журнал. Останавливать — `Ctrl+C`.

`tools/run-client.sh --server` делает то же (тонкая обёртка над задачей), а
`tools/run-client.sh` без аргументов поднимает клиент — **откроется окно игры**.

### Путь B: профиль лаунчера

```bash
./build/wmprofile install --home /tmp/wmloader-home --version 26.3-mcp \
    --loader-jar java/wmloader.jar --agent-jar java/wmloader-agent.jar \
    --native-lib build/native/libwmloader.dylib --no-launcher-install
```

```
установка WmLoader
  check    java  ← …/openjdk-25.0.2/…/java (25.0.2)
  copy     /tmp/wmloader-home/wmloader.jar  ← java/wmloader-agent.jar
  copy     /tmp/wmloader-home/lib/libwmloader.dylib  ← build/native/libwmloader.dylib
  generate /tmp/wmloader-home/versions/wmloader-26.3-mcp/wmloader-26.3-mcp.json
  write    /tmp/wmloader-home/wmloader.json  ← profile=wmloader-26.3-mcp
  write    /tmp/wmloader-home/installed.json  ← манифест установки
готово: профиль wmloader-26.3-mcp, конфиг /tmp/wmloader-home/wmloader.json
```

**Известная ошибка шага:** `wmprofile install` копирует в `profiles/` профиль лаунчера, а агенту
нужен профиль загрузчика. Симптом при запуске:

```
java.lang.IllegalArgumentException: …/profiles/wmloader-26.3-mcp.json: неподдерживаемая схема
профиля -1, ожидается 1
```

Обход — положить профиль загрузчика и указать его в конфиге:

```bash
cp java/profiles/minecraft-26.3.json /tmp/wmloader-home/profiles/
# в /tmp/wmloader-home/wmloader.json: "profile": "minecraft-26.3"
```

Дальше мод кладётся в поставленный home, а игра запускается с профилем:

```bash
mkdir -p /tmp/wmloader-home/mods/tick-logic
cp /tmp/tick-logic/libTickLogic.dylib /tmp/tick-logic/TickLogic.wmMeta /tmp/wmloader-home/mods/tick-logic/
```

Запуск сервера с этим home (тот же приём, что в `tests/live/run.sh`):

```bash
java --enable-native-access=ALL-UNNAMED \
     -javaagent:java/wmloader-agent.jar \
     -Dwmloader.home=/tmp/wmloader-home \
     -cp "<client.jar 26.3>:<библиотеки из version json>" \
     net.minecraft.server.Main --nogui
```

```
tick-logic: подписан на тик, окно 1000 мс, порог долгого тика 50 мс
INFO: мод 0 tick-logic [loaded] meta v3 callAbi 1
INFO: событие тика привязано в ядре: 1
[Server thread/INFO]: Done (0.313s)! For help, type "help"
tick-logic: долгий тик #2: 53 мс, всего долгих 1
tick-logic: окно 1 закрыто: 22 тиков, остаток 41 мс
```

Клиент с окном (лаунчер или Prism) запускается так же — из профиля `wmloader-26.3`, где
`-javaagent` уже прописан.

## 5. Проверить себя штатным тестом

```bash
bash tests/live/run.sh
```

```
PASS  сервер поднялся и тикает
PASS  агент установил трансформер
PASS  нативное ядро подключено
PASS  рабочий мод загружен
PASS  wm_init выполнен в живом клиенте
PASS  событие тика дошло до мода
PASS  тики идут потоком
PASS  публикации в кольцо ядра: 73 при 73 тиках
PASS  отказов по backpressure: 0
PASS  FAULT отсутствует
PASS  процесс жив до конца прогона
ИТОГ server: PASS 11, FAIL 0
```

## 6. Писать свой мод

Дальше:

* [cookbook.md](cookbook.md) — готовые рецепты (блок, отмена атаки, тик-планировщик, мост);
* [modding-guide.md](modding-guide.md) — структура проекта мода, `on load`/`on unload`, события;
* [api-reference.md](api-reference.md) — что доступно на границе и чего нет;
* [troubleshooting.md](troubleshooting.md) — если мод не появился в логе.

## Частые ошибки по шагам

| Шаг | Симптом | Что делать |
|---|---|---|
| 2 | `компилятор WrkMine не найден` в выводе cmake | задать `-DWMLOADER_WRKMINE_BIN=$WRKMINE` |
| 2 | `java/build.sh`: `JAVA_HOME` не найден | `export JAVA_HOME=$(/usr/libexec/java_home -v 25)` |
| 3 | `wrkmine: command not found` | `"$WRKMINE"` вместо `wrkmine` или добавить в `PATH` |
| 4A | `нативное ядро не найдено: …/build-native/libwmloader.dylib` | скопировать `build/native/libwmloader.dylib` в `java/build-native/` |
| 4A | в логе `мод 0 … [loaded]`, но строк мода нет | не задан `tickEventId`/`events` в `java/run/wmloader.json` |
| 4A | `Overworld settings missing` | стереть `java/run/world` и запустить снова |
| 4B | `неподдерживаемая схема профиля -1, ожидается 1` | положить `java/profiles/minecraft-26.3.json` в `profiles/` (см. выше) |
| 4B | `UnsupportedClassVersionError … class file version 69.0` | игра запускается не на JDK 25 |
| 4B | `WARNING: A restricted method in java.lang.System` | добавить `--enable-native-access=ALL-UNNAMED` |
| все | `в … нет ни одного каталога мода` | `.dylib` переименован или нет `.wmMeta` рядом |
