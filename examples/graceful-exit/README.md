<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# graceful-exit — мод гасит себя сам и не роняет загрузчик

Мод проверяет условие на старте (`grace.conf` в рабочем каталоге игры) и, если условия нет,
**гасит себя**: пишет понятную причину, не подписывается ни на что и не трогает игру. Ядро
при этом остаётся живым, соседние моды работают, а выгрузка идёт обычным путём — `wm_unload`.

Это урок «как не падать»: падение в `on load` ядро тоже переживает (мод выключается аварийно,
`wm_init упал: SIGSEGV`), но это аварийный путь с записью `FAULT` в кольцо и мусором в
состоянии. Отказ по проверке должен быть тихим и управляемым.

## Что внутри

```
mod/org/wmloader/examples/grace/
  GracefulExit.wmMod   mod GracefulExit: on load start / on unload stop
  WmLocal.wmLink       мост, сгенерированный tools/wm-link.sh под свой payload
  GraceTick.wmEvent    event GraceTick on TickPayload @prio(0) — обычная работа
  TickPayload.wmData   нагрузка тика
neighbour/org/wmloader/examples/neighbour/
  Neighbour.wmMod      сосед: мод, который просто тикает (нужен для selftest)
  NeighbourTick.wmEvent, NeighbourTickPayload.wmData
```

Как это устроено: подписку ставит **сам мод** в `on load` — и только если проверка прошла.
`Wm.registerEvent(1700, "…/TickPayload")` говорит ядру раскладку payload, `Wm.subscribe`
ставит обработчик. У погашенного мода подписки нет, поэтому тики в него не приходят: по
событию 1700 в логе только `EVENT_RESULT … handled=0`, а у работающего — `handled=1`.

Мост — сгенерированный: у мода своё событие `TickPayload`, а штатный `Wm.subscribe` из
`org.wmloader.api` принимает только `(GameEvent) -> void`. Одна команда пишет `WmLocal.wmLink`
в пакет мода:

```bash
tools/wm-link.sh --event org.wmloader.examples.grace/TickPayload \
                 --out examples/graceful-exit/mod/org/wmloader/examples/grace/
```

Файл в репозитории лежит с плейсхолдером `@WMLOADER_LIB@` (его подставляет установщик или
selftest); с `--loader /путь/libwmloader.dylib` генератор запишет путь сразу.

Именно поэтому флаг «я работаю» не живёт в `mount`-классе мода: обработчик получает **свой**
экземпляр класса (ядро создаёт объект на каждое ссылочное поле события), а не тот, который
настраивал `on load`. Подписка/отсутствие подписки — надёжнее и виднее в логе.

## Собрать

```bash
cp -R examples/graceful-exit/mod /tmp/grace-src
sed -i '' "s|@WMLOADER_LIB@|$PWD/build/native/libwmloader.dylib|g" \
    /tmp/grace-src/org/wmloader/examples/grace/WmLocal.wmLink
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build /tmp/grace-src --out /tmp/graceful-exit
```

## Проверить

```bash
./examples/graceful-exit/selftest.sh
```

Selftest гоняет два случая на одном и том же наборе модов (`graceful-exit` + сосед):

1. **без `grace.conf`** — мод обязан назвать причину, не подписаться и выгрузиться штатно, а
   сосед продолжает тикать;
2. **с `grace.conf`** — мод подписывается и обрабатывает тики.

## Что видно в логе

```
== случай 1: grace.conf нет — мод гасит себя
graceful-exit: нет grace.conf в рабочем каталоге — гашу себя: работать не буду
graceful-exit: подписки нет, игру не трогаю, выгружусь штатно
neighbour: тик 2, всего 2
graceful-exit: выгружен ядром, как и должно быть у погашенного мода

== случай 2: grace.conf есть — мод работает
graceful-exit: grace.conf на месте, подписываюсь на тик
graceful-exit: работаю
graceful-exit: работаю, тик 2, всего 2
graceful-exit: выгружен ядром после работы, подписка снята
```

## Статус

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` (WrkMine 1.1.4 из тега, WMTA/3) | проверено `selftest.sh` |
| отказ по проверке: причина в логе, подписки нет, `status=0` | проверено: по событию 1700 только `handled=0` |
| сосед работает после отказа | проверено: «neighbour: тик 2, всего 2» |
| штатная выгрузка `wm_unload` в обеих ветках | проверено: разные строки в `stop()` |
| нет аварийного пути (`wm_init упал`) | проверено: строки «wm_init упал» в логе нет |

## Отличие от `self-unload`

Этот пример — про **отказ по проверке**: мод остаётся загруженным, но ничего не делает, и его
выгружает ядро обычным путём. Настоящую само-выгрузку изнутри показывает отдельный пример
`examples/self-unload` (`wml_unload_mod(id)`: ядро исполняет её на границе `wml_pump`, потому
что `dlclose` из обработчика уронил бы процесс).
