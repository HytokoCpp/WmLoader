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
  Wm.wmLink            мост: registerEvent, subscribe, unsubscribe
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

Именно поэтому флаг «я работаю» не живёт в `mount`-классе мода: обработчик получил бы
**свой** экземпляр того же класса (ядро создаёт экземпляр события по типу поля), а не тот,
что настраивал `on load`. Подписка/отсутствие подписки — надёжнее и виднее в логе.

## Собрать

```bash
sed "s|@WMLOADER_LIB@|$PWD/build/native/libwmloader.dylib|g" \
    examples/graceful-exit/mod/org/wmloader/examples/grace/Wm.wmLink > /tmp/Wm.wmLink
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build <копия mod> --out /tmp/graceful-exit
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
| сборка `wrkmine build` (WrkMine 1.1.2 из тега, WMTA/3) | проверено `selftest.sh` |
| отказ по проверке: причина в логе, подписки нет, `status=0` | проверено: по событию 1700 только `handled=0` |
| сосед работает после отказа | проверено: «neighbour: тик 2, всего 2» |
| штатная выгрузка `wm_unload` в обеих ветках | проверено: разные строки в `stop()` |
| нет аварийного пути (`wm_init упал`) | проверено: строки «wm_init упал» в логе нет |

## Чего ядро пока не даёт

Настоящего «выгрузи меня сейчас» изнутри мода нет: `wml_unload_all` из `on load` — это
`dlclose` исполняемой библиотеки, то есть гарантированное падение. Поэтому отказ выглядит как
«погасил себя и дождался штатной выгрузки». Если понадобится именно само-выгрузка одного мода,
ядру нужна отдельная функция (`wml_unload_mod(id)` с отложенным исполнением на границе
`wml_pump`) — в примере обходной путь не строится.
