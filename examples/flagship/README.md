<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# flagship — «Фонарь»: мод, который можно поставить и поиграть

Один целый мод-витрина WmLoader на WrkMine. В нём сразу всё, что умеет загрузчик:

| Что | Где в моде |
|---|---|
| блок и предмет | `java/…/LanternContent.java` — регистрация через `contentProviders` |
| событие использования с приоритетом и `@cancel` | `UseWatch.wmEvent` (`@prio(10) @cancel`) |
| логика на тике с настоящим кулдауном | `LanternTick.wmEvent` + `LanternState @fn` |
| чтение снимка мира | `Wm.query`/`Wm.queryF64`: время суток, позиция игрока |
| команда в игру | `Wm.submit(3, …)` — `wml.snapshot_tick` через обратное кольцо |

**Как играть.** Ночью возьмите в креативе пыль `wmflag:lantern_dust` и используйте её — фонарь
загорается на 20 секунд (400 тиков) и держится, пока игра публикует кадры. Пыль при этом
тратится. Днём мод отменяет использование (`cancelled = 1`) — фонарь не нужен, пыль целая.
Во время кулдауна (60 секунд) мод тоже отменяет использование и пишет, сколько ждать. Блок
`wmflag:lantern_block` — обычный блок из того же набора, его можно поставить в мире.

## Состав

```
mod/org/wmloader/examples/lantern/
  Lantern.wmMod        точка входа: регистрирует тип события тика, пишет итог при выгрузке
  LanternState.wmClass состояние фонаря: класс `@fn` (переменные пакета) — общий для двух обработчиков
  UseWatch.wmEvent     использование пыли: зажигание, отказ днём и в кулдауне, @cancel
  LanternTick.wmEvent  тик: кулдаун, горение, чтение снимка, запрос кадра командой
  UseEvent.wmClass     событие использования (класс — ядру нужно прочитать `cancelled`)
  TickPayload.wmData   нагрузка тика
  WmLocal.wmLink       мост, сгенерированный tools/wm-link.sh под свой payload тика
  Keys.wmClass         ключи снимка мира
java/net/wmloader/examples/lantern/
  LanternContent.java  провайдер контента: блок wmflag:lantern_block, предмет wmflag:lantern_dust
README.md              этот файл
preview.md             что смотреть глазами в игре
selftest.sh            прогон без окна: вся логика мода на настоящем ядре
```

Мост `WmLocal` сгенерирован — у мода свой payload тика (`TickPayload`), а штатный
`Wm.subscribe` принимает только `(GameEvent) -> void`:

```bash
tools/wm-link.sh --event org.wmloader.examples.lantern/TickPayload \
                 --out examples/flagship/mod/org/wmloader/examples/lantern/
```

Внутри — те же C-символы ядра (`wml_subscribe2`, `wml_query_v`, `wml_submit3`,
`wml_take_result_v`), но с типом обработчика под payload мода; значения возвращаются напрямую.

Общее состояние двух обработчиков живёт в классе `LanternState @fn`: у экземпляров событий своя
память, а переменные `@fn`-пакета — одна на мод (доступ к ним только из методов с `!mut`).

## Поставь и поиграй

### 1. Собрать ядро и загрузчик

```bash
cmake -G Ninja -S . -B build -DWMLOADER_BUILD_NATIVE=ON -DWMLOADER_BUILD_JAVA=ON
cmake --build build
# → build/native/libwmloader.dylib, build/wmprofile, java/wmloader.jar, java/wmloader-agent.jar
```

### 2. Собрать мод

```bash
# путь к ядру подставляется вместо @WMLOADER_LIB@ — так же ставит настоящий загрузчик
cp -R examples/flagship/mod /tmp/lantern-src
sed -i '' "s|@WMLOADER_LIB@|$PWD/build/native/libwmloader.dylib|g" \
    /tmp/lantern-src/org/wmloader/examples/lantern/WmLocal.wmLink
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build /tmp/lantern-src --out /tmp/lantern
# → /tmp/lantern/libLantern.dylib, /tmp/lantern/Lantern.wmMeta
```

### 3. Собрать Java-половину (контент)

```bash
javac --release 25 -cp java/out/main -d /tmp/lantern-classes \
      examples/flagship/java/net/wmloader/examples/lantern/LanternContent.java
jar --create --file /tmp/lantern-content.jar -C /tmp/lantern-classes .
```

### 4. Поставить загрузчик

```bash
tools/install.sh --home ~/wmloader-home --version 26.3 \
    --loader-jar java/wmloader.jar --agent-jar java/wmloader-agent.jar \
    --native-lib build/native/libwmloader.dylib
mkdir -p ~/wmloader-home/mods/flagship
cp /tmp/lantern/libLantern.dylib /tmp/lantern/Lantern.wmMeta ~/wmloader-home/mods/flagship/
```

### 5. Включить контент

В `~/wmloader-home/wmloader.json` допишите провайдера (и положите `lantern-content.jar` на
classpath запуска — пока это ручной шаг, установщик классы провайдеров не переносит):

```json
{
  "profile": "wmloader-26.3",
  "modsDir": "mods",
  "contentProviders": ["net.wmloader.examples.lantern.LanternContent"]
}
```

### 6. Запустить клиент

```bash
tools/run-client.sh                 # откроется окно игры
tools/run-client.sh --server        # dedicated-сервер без окна (для автопроверок)
```

Скрипт — тонкий делегат к `runClient`/`runServer` потока java: он собирает classpath, добавляет
`-javaagent:wmloader-agent.jar`, `--enable-native-access=ALL-UNNAMED`, `-XstartOnFirstThread` для
клиента и пишет `run/wmloader.json`.

### 7. Что искать в логе `run/logs/wmloader.log`

```
профиль minecraft-26.3: Minecraft 26.3, точек 46, Java 25
нативное ядро подключено: libwmloader.dylib abi 2 …
мод 0 flagship [loaded] meta v3 callAbi 1
lantern: готов, пыль жжёт по ночам, кулдаун 1200 тиков
RegistryBridge: зарегистрировано 2 записей [block wmflag:lantern_block, item wmflag:lantern_dust]
lantern: фонарь зажжён игроком … на 400 тиков (зажиганий 1)
lantern: игра ответила кадром 42 (проверок 1)
lantern: тик 100, горит 300, игрок в (128.5, 64, -300.25), время 13800, кулдаун 1100
```

## Что проверяется без окна

```bash
./examples/flagship/selftest.sh
```

Selftest собирает мод компилятором из тега, грузит его настоящим ядром и проигрывает сессию:
хост публикует кадры мира, играет роль Java для команды мода, отдаёт события использования и
тики. Проверяется зажигание, кулдаун, отказ днём, чтение снимка, ответ на команду, реакция на
замерший кадр и итог выгрузки. Отдельно компилируется Java-провайдер контента.

## Статус

| Шаг | Статус |
|---|---|
| сборка мода (WrkMine 1.1.4 из тега, WMTA/3) | проверено `selftest.sh` |
| загрузка ядром, два обработчика, `status=0` | проверено `selftest.sh` |
| использование → зажигание, кулдаун, отказ днём (`@cancel`) | проверено `selftest.sh` |
| чтение снимка мира и команда `wml.snapshot_tick` | проверено `selftest.sh` |
| Java-провайдер контента компилируется | проверено `selftest.sh` |
| регистрация блока и предмета в живом клиенте | **зависит от Java-стороны**: `contentProviders` реализован в `RegistryBridge`, но живая проверка — M2/M3 (нужен профиль и окно) |
| событие использования из игры | **пока не публикуется**: точку «использование предмета» Java-сторона ещё не шлёт; мод ждёт событие 1100, в selftest его отдаёт хост. Включается вместе с точкой инъекции, код мода не меняется |
| команда мода в живой JVM | **пока не исполняется**: обратное кольцо и `wml_complete` на стороне Java реализованы, но в клиенте команды мода ещё не обрабатываются |
| кадр снимка мира в клиенте | **пока не публикуется**: `WmlSnapshot` и запись кадра готовы на стороне Java, сборка снимка в тике — M2/M3 |
