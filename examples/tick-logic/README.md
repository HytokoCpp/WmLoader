<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# tick-logic — состояние, порог и реакция на тик

Мод с настоящей логикой: копит состояние по тикам, держит два порога (бюджет окна
1000 мс и «долгий тик» 50 мс) и пишет в лог ядра, когда порог перейдён. Состояние
живёт в обработчике события, логика — в его `handle`.

## Что внутри

```
mod/org/wmloader/examples/ticklogic/
  TickLogic.wmMod         mod TickLogic: on load start / on unload stop
  TickPayload.wmData      struct TickPayload { dtMs: u32, tick: u32 } — нагрузка тика
  TickObserver.wmEvent    event TickObserver on TickPayload @prio(0)
```

Логика обработчика: `ticks += 1`, `spentMs += e.dtMs`; если `e.dtMs > 50` — строка о
долгом тике; если накоплено ≥ 1000 мс — окно закрывается (`spentMs -= 1000`), в лог
уходят номер окна, число тиков и остаток.

## Собрать

```bash
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build examples/tick-logic/mod --out /tmp/tick-logic
# → /tmp/tick-logic/libTickLogic.dylib, /tmp/tick-logic/TickLogic.wmMeta

wrkmine meta --dump /tmp/tick-logic/TickLogic.wmMeta    # событие, prio, раскладка payload
```

## Проверить

```bash
./examples/tick-logic/selftest.sh
```

Скрипт собирает мод и ядро, кладёт артефакты в тестовый `mods/tick-logic/`, грузит
ядром, привязывает тип `TickPayload` к номеру 1004 (`wml_bind_event2` — так ядро берёт
обработчик, `prio` и `@cancel` из `.wmMeta`) и отдаёт 13 тиков через кольцо: 12 по 20 мс
и один провал в 1200 мс. Код 0 — все проверки ниже сошлись.

## Что видно в логе

```
tick-logic: подписан на тик, окно 1000 мс, порог долгого тика 50 мс
[wmloader] inf: событие org.wmloader.examples.ticklogic/TickObserver (on org.wmloader.examples.ticklogic/TickPayload) → номер 1004, prio 0
tick-logic: долгий тик #13: 1200 мс, всего долгих 1
tick-logic: окно 1 закрыто: 13 тиков, остаток 440 мс
tick-logic: остановлен
EVENT_RESULT eventId=1004 cancelled=0 handled=1     (13 строк — по одной на тик)
```

`selftest.sh` дополнительно проверяет по этим строкам арифметику: `12 × 20 + 1200 = 1440`,
окно закрылось ровно один раз с остатком 440 мс, долгий тик поймался один раз.

## Две особенности контракта, на которые наткнёшься в своём моде

**Состояние — `atomic var` в `.wmEvent`, не `var`.** Компилятор этого требует: `var`
в событии отвергается (`WM2005`, «слушатель один на мод»). Экземпляр обработчика ядро
создаёт один раз на мод и держит до `wm_unload`, поэтому счётчики переживают вызовы.

**Пороги — литералы в коде, не `val`-поля события.** Экземпляр обработчика выделяет
само ядро по раскладке события из `.wmMeta`, конструктор события при этом не
вызывается — инициализаторы полей остались бы нулями (`val windowMs: u32 = 1000` дал бы
0, и окно закрывалось бы на каждом тике). Для нулей это не важно, поэтому `atomic var`
без инициализаторов работает, а пороги пишутся литералами: `if spentMs < 1000u32`.

## Статус

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` (WrkMine 1.1.0, WMTA/3) | проверено `selftest.sh` |
| загрузка ядром, привязка обработчика из `.wmMeta` | проверено: 13 вызовов, `handled=1` |
| реакция на порог и запись в лог | проверено: окно и долгий тик в логе |
| реакция на настоящий тик игры (`WML_KIND_TICK` из Java-пайпа) | **не проверено**: нужен живой клиент (M2/M3). Ядро сегодня только считает запись `WML_KIND_TICK`, а обработчикам её не раздаёт; selftest отдаёт ту же нагрузку как `WML_KIND_EVENT` с типом `TickPayload`, поэтому обработчик и логика те же, что будут в игре |
