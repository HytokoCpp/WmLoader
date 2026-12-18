<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# event-guard — приоритет, `@cancel` и изменение поведения

Мод подписан на событие атаки двумя обработчиками и меняет поведение игры: страж
с `@prio(100) @cancel` отменяет атаку выше порога, наблюдатель с `@prio(0)` только
пишет в лог — и вызывается лишь тогда, когда страж атаку пропустил.

## Что внутри

```
mod/org/wmloader/examples/eventguard/
  EventGuard.wmMod        mod EventGuard: on load arm / on unload disarm
  AttackEvent.wmClass     class AttackEvent { attacker: i64, damage: f32, cancelled: i32 }
  AttackGuard.wmEvent     event AttackGuard on AttackEvent @prio(100) @cancel
  AttackAudit.wmEvent     event AttackAudit on AttackEvent @prio(0)
```

Почему `AttackEvent` — класс, а не struct: поле `cancelled` работает только тогда, когда
ядро создаёт экземпляр по раскладке типа (`instanceSize` в `.wmMeta`) и после каждого
обработчика читает из него `cancelled`. У struct в мете `instanceSize` нет, ядро отдаёт
обработчикам сырой payload, и `@cancel` ни на что не влияет.

Порог стража — литерал `5.0` в `handle`; счётчики (`blocked`, `passed` у стража, `seen`
у наблюдателя) — `atomic var` в самих событиях.

## Собрать

```bash
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build examples/event-guard/mod --out /tmp/event-guard
# → /tmp/event-guard/libEventGuard.dylib, /tmp/event-guard/EventGuard.wmMeta

wrkmine meta --dump /tmp/event-guard/EventGuard.wmMeta    # два event с prio/cancel
```

## Проверить

```bash
./examples/event-guard/selftest.sh
```

Скрипт собирает мод и ядро, кладёт артефакты в тестовый `mods/event-guard/`, грузит
ядром, привязывает тип `AttackEvent` к номеру 1100 и отдаёт три атаки через кольцо:
урон 9.5 (выше порога), 2.5 (ниже) и 7.0 (выше). Код 0 — цепочка и отмена сошлись.

## Что видно в логе

```
event-guard: страж включён, атаки с уроном от 5.0 отменяются (@prio 100, @cancel)
[wmloader] inf: событие .../AttackAudit (on .../AttackEvent) → номер 1100, prio 0
[wmloader] inf: событие .../AttackGuard (on .../AttackEvent) → номер 1100, prio 100
event-guard: атака 11 на 9.5 отменена порогом 5.0, всего отменено 1
event-guard: атака 12 на 2.5 пропущена, всего пропущено 1
event-guard: наблюдатель видит атаку 12 на 2.5, всего 1
event-guard: атака 13 на 7 отменена порогом 5.0, всего отменено 2
EVENT_RESULT eventId=1100 cancelled=1 handled=1
EVENT_RESULT eventId=1100 cancelled=0 handled=2
EVENT_RESULT eventId=1100 cancelled=1 handled=1
```

Строка наблюдателя одна на три атаки — это и есть доказательство, что после
`cancelled = 1` ядро прервало цепочку (`handled=1`), а на пропущенной атаке прошло
дальше (`handled=2`). Отмену видит и Java-сторона: `EVENT_RESULT.cancelled` в кольце.

## Статус

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` (WrkMine 1.1.0, WMTA/3) | проверено `selftest.sh` |
| загрузка ядром, привязка двух обработчиков с prio из `.wmMeta` | проверено: `prio 100` и `prio 0` |
| `@cancel` прерывает цепочку, отмена видна в `EVENT_RESULT` | проверено: `1/1, 0/2, 1/1` |
| отмена настоящей атаки в клиенте | **не проверено**: нужен профиль запуска (M2) и живой клиент — событие атаки шлёт Java-сторона |

## Состояние: счётчики прямо в событиях

У каждого обработчика **свой** экземпляр события (ядро создаёт его по `event.fqn` из
`.wmMeta`, а ссылочные поля — по одному объекту на поле), поэтому счётчик стража и счётчик
наблюдателя не мешают друг другу — в логе видно «всего отменено 2» у стража и «всего 2» у
наблюдателя после одной пропущенной атаки.

Изменяемые поля события — только `atomic var` (скаляры u32/u64/i32/i64/f64): компилятор
отвергает `var` в `.wmEvent` (`WM2005`, «слушатель один на мод»). Второй способ —
ссылочное поле класса в событии (`val state: TickWindow`), он показан в
`examples/tick-logic` и `examples/mod`: экземпляр класса ядро тоже создаёт само.
