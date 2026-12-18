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
  TickWindow.wmClass      состояние: ticks/spentMs/windows/lates + пороги budgetMs/slowMs
  TickObserver.wmEvent    event TickObserver on TickPayload @prio(0), поле val state: TickWindow
```

Логика в методах `TickWindow`: `record(dtMs)` считает тик и копит время, `late(dtMs)`
ловит тик дольше `slowMs` (50 мс), `closeWindow()` проверяет бюджет окна `budgetMs`
(1000 мс) и на переходе снимает его с накопителя. Обработчик только вызывает методы и
пишет в лог: номер тика, сколько долгих, номер окна и остаток.

Состояние — ссылочное поле события (`val state: TickWindow`). Экземпляр события и его
`state` создаёт **ядро** (через `wm_new` пакета), поэтому `val`-пороги уже инициализированы,
а счётчики живут от первого вызова до `wm_unload` — в журнале ядра это видно строкой
«поле `state` (TickWindow) экземпляра `…/TickObserver` создано ядром». Поэтому и привязка
идёт **без алиаса** `mount`: с алиасом экземпляр приходит из `wm_mount$<alias>`, а
ссылочные поля в нём нулевые (`docs/api-reference.md`, §5).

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
обработчик и `prio` из `.wmMeta`), включает раздачу тика (`wml_set_tick_event(1004)`) и
отдаёт тики **тем же путём, что и клиент**: записями `WML_KIND_TICK` {tick, nanos}, которые
разбирает `wml_pump` (ядро само считает `dtMs` по разнице `nanos`). Последовательность:
разминочный тик, 12 тиков по 20 мс и провал в 1200 мс. Код 0 — все проверки ниже сошлись.

## Что видно в логе

```
tick-logic: подписан на тик, окно 1000 мс, порог долгого тика 50 мс
[wmloader] inf: поле `state` (TickWindow) экземпляра `org.wmloader.examples.ticklogic/TickObserver` создано ядром
[wmloader] inf: событие org.wmloader.examples.ticklogic/TickObserver (on org.wmloader.examples.ticklogic/TickPayload) → номер 1004, prio 0
тик раздаётся событию 1004
tick-logic: долгий тик #14: 1200 мс, всего долгих 1
tick-logic: окно 1 закрыто: 14 тиков, остаток 440 мс
tick-logic: остановлен
EVENT_RESULT eventId=1004 cancelled=0 handled=1     (14 строк — по одной на тик)
```

`selftest.sh` дополнительно проверяет по этим строкам арифметику: `12 × 20 + 1200 = 1440`,
окно закрылось ровно один раз с остатком 440 мс, долгий тик поймался один раз.

## Два способа держать состояние в событии

**Ссылочное поле класса — канонический (этот пример).** `val state: TickWindow` внутри
`.wmEvent`: экземпляр события и его ссылочные поля создаёт ядро (`wm_new` пакета), так
что `val`-инициализаторы работают, а состояние переживает вызовы. Так же устроен
сквозной пример `examples/mod` (`val state: ExampleState`).

**Плоское состояние в самом событии — второй вариант (см. `examples/event-guard`).**
Поля-счётчики объявляются прямо в событии: `atomic var blocked: u32 = 0`. Компилятор
требует именно `atomic` для изменяемых полей события (`var` — `WM2005`, «слушатель один
на мод»), атомарные операции определены только для скаляров u32/u64/i32/i64/f64. Годится,
когда состояние — пара счётчиков, а не объект с логикой.

## Статус

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` (WrkMine 1.1.0, WMTA/3) | проверено `selftest.sh` |
| загрузка ядром, привязка обработчика из `.wmMeta` | проверено: 13 вызовов, `handled=1` |
| реакция на порог и запись в лог | проверено: окно и долгий тик в логе |
| раздача тика (`WML_KIND_TICK` → обработчик, `dtMs` из `nanos`) | проверено `selftest.sh`: 14 тиков, `handled=1` на каждом |
| тик из живого клиента (Java-пайп публикует `WML_KIND_TICK`) | **не проверено**: нужен живой клиент (M2/M3) — путь записи тот же, что в selftest, но публикует его Java-сторона |
