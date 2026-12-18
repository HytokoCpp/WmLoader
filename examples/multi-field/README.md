<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# multi-field — три поля одного типа не затирают друг друга

**Закрывает дефект:** ядро создавало один экземпляр класса события **на тип**, а не на поле,
поэтому `val a: F64Box; val b: F64Box; val c: F64Box` были одним объектом и затирали друг друга
(чтение всегда давало последнее записанное значение). Теперь экземпляр создаётся каждому полю.

Мод держит в событии три поля одного типа, пишет в них 1.5 / 2.5 / 3.5 и на каждом следующем
тике проверяет, что значения на месте. Если адресация снова сломается, в логе появится
`multi-field: ЗАТЁРТО: a=3.5 вместо 1.5`.

## Что внутри

```
mod/org/wmloader/examples/multifield/
  MultiField.wmMod    mod MultiField: on load / on unload
  F64Box.wmClass      одно поле f64 — минимальный объект состояния
  TickPayload.wmData  нагрузка тика
  FieldProbe.wmEvent  event FieldProbe on TickPayload @prio(0): a, b, c одного типа
```

## Собрать

```bash
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build examples/multi-field/mod --out /tmp/multi-field
# → /tmp/multi-field/libMultiField.dylib, /tmp/multi-field/MultiField.wmMeta
```

Мост ядру здесь не нужен: тип события привязывается снаружи, состояние — ссылочные поля.

## Проверить

```bash
./examples/multi-field/selftest.sh
```

Хост привязывает `TickPayload` к событию 1900, включает раздачу тика и отдаёт пять тиков.

## Что видно в логе

```
[wmloader] inf: поле `a` (F64Box) экземпляра `…/FieldProbe` создано ядром
[wmloader] inf: поле `b` (F64Box) экземпляра `…/FieldProbe` создано ядром
[wmloader] inf: поле `c` (F64Box) экземпляра `…/FieldProbe` создано ядром
multi-field: тик 1: a=1.5, b=2.5, c=3.5, тиков 1
multi-field: тик 5: a=1.5, b=2.5, c=3.5, тиков 5
multi-field: выгружен
```

`selftest.sh` проверяет три вещи: строк «поле … создано ядром» ровно три (три разных
экземпляра), на первом и последнем тике значения 1.5 / 2.5 / 3.5, и в логе нет ни одного
«ЗАТЁРТО».

## Статус

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` (WrkMine 1.1.4 из тега, WMTA/3) | проверено `selftest.sh` |
| три отдельных экземпляра F64Box в одном событии | проверено: три строки ядра + значения в полях |
| значения переживают тики и не смешиваются | проверено: тики 1…5, ни одного «ЗАТЁРТО» |
| поведение в живом клиенте | не требует клиента: это адресация состояния внутри ядра |
