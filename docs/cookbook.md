<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# Кулинарная книга: готовые рецепты

Десять рецептов, с которых начинают писать моды. Каждый фрагмент собран и прогнан на этой
машине (WrkMine 1.1.1, macOS arm64); где что-то ещё не работает — так и написано.

Как проверить любой рецепт у себя:

```bash
wrkmine check my-mod && wrkmine build my-mod --out /tmp/my-out
# положить lib*.dylib + *.wmMeta в <wmloader.home>/mods/<id>/ и запустить игру,
# либо прогнать целиком: bash tests/live/run.sh
```

Пакет, импорт, структура файлов — в [modding-guide.md](modding-guide.md). Справочник по API —
[api-reference.md](api-reference.md).

---

## 1. Блок с предметом (blockItem)

**Что получится:** в игре появляются блок `wmexample:glow_cube`, предмет `wmexample:glow_dust`
и предмет-блок, которым куб ставится и забирается обратно.

Блоки и предметы объявляет Java-сторона — данными в `content.json` рядом с `wmloader.json`:

```json
{
  "blocks": [{ "id": "wmexample:glow_cube", "hardness": 1.5 }],
  "items":  [{ "id": "wmexample:glow_dust", "stack": 64 }],
  "blockItems": ["wmexample:glow_cube"]
}
```

`blockItems` по умолчанию включает все блоки: без предмета блок не поставить. Свой Java-класс
нужен, только если блок ведёт себя не как обычный — пример: `examples/hello-block`.

Проверка в живом сервере (`WM_LIVE_MODE=content bash tests/live/run.sh`):

```
PASS  блок и предмет зарегистрированы
      INFO: RegistryBridge: зарегистрировано 3 записей [block wmlive:probe_cube,
      item wmlive:probe_dust, item wmlive:probe_cube]
PASS  у состояний блока есть id
      INFO: аудит: все состояния зарегистрированных блоков имеют id
```

**Ограничение, которое стоит знать:** «выпадает при разрушении» ванильный блок без loot table
не делает — выпадает пустота. Предмет-блок даёт куб в инвентарь и позволяет его ставить; дроп
при разрушении требует датапака или своего Java-класса блока, и этого рецепта пока нет.

## 2. Предмет с обработчиком использования

**Что получится:** пока ничего — **ждёт Java-стороны**.

Предмет объявить можно (рецепт 1), но событие его использования до мода не доходит: в текущей
сборке Java-сторона публикует только тик, а записи `EVENT` для `item.use*` не отправляет.
Профиль знает точки `item.use`, `item.use-on`, `item.finish-use` — на них висит трансформер,
но канал «игра → мод» для них ещё не подключён.

Что будет, когда заработает: обработчик на нагрузке вида `ItemUseEvent` в `.wmEvent` с полем
`item`/`player`, привязка номера через `events` в конфиге. Пока полагаться не на что.

## 3. Отмена атаки или урона

**Что получится:** атака с уроном ≥ порога не проходит — обработчик с `@prio(100) @cancel`
ставит `cancelled = 1`, и цепочка обрывается: наблюдатель с меньшим приоритетом эту атаку уже
не увидит.

```text
pkg org.example.guard

class AttackEvent {
    pub var attacker: i64 = 0
    pub var damage: f32 = 0.0
    pub var cancelled: i32 = 0
}
```

```text
pkg org.example.guard

use std.io -> note

event AttackGuard on AttackEvent @prio(100) @cancel {
    atomic var blocked: u32 = 0

    fun handle(e: AttackEvent) -> void !io {
        if e.damage < 5.0 {
            return
        }
        blocked = blocked + 1
        e.cancelled = 1
        note("guard: атака на {e.damage} отменена, всего {blocked}")
    }
}
```

Главное: нагрузка — **класс**, а не `struct`. `@cancel` работает, только когда ядро создаёт
экземпляр по раскладке типа и после каждого обработчика читает из него `cancelled`; у структуры
`instanceSize` нет, отменять нечего.

Проверка (`./examples/event-guard/selftest.sh`), шесть проверок:

```
ok   привязка из .wmMeta: страж prio 100, наблюдатель prio 0
ok   порог стража работает: 9.5 и 7.0 отменены, 2.5 пропущена
ok   @cancel прерывает цепочку: наблюдатель вызван только на пропущенной атаке
ok   EVENT_RESULT: 1/1, 0/2, 1/1 — отмена видна ядру в кольце
```

## 4. Тик-планировщик с кулдауном

**Что получится:** действие срабатывает раз в N мс без накопления ошибки: опоздание кадра не
сдвигает следующий запуск и не «догоняет» пропущенные срабатывания пачкой.

```text
pkg org.example.sched

struct TickData {
    pub dtMs: u32 = 0
    pub tick: u32 = 0
}
```

```text
pkg org.example.sched

class Cooldown {
    var nowMs: u64 = 0
    var nextAt: u64 = 0
    var fired: u32 = 0

    fun due(dtMs: u32, everyMs: u64) -> bool {
        nowMs = nowMs + dtMs as u64
        if nowMs < nextAt {
            return false
        }
        nextAt = nowMs + everyMs
        fired = fired + 1
        return true
    }
}
```

```text
pkg org.example.sched

use std.io -> note

event TickWatch on TickData @prio(0) {
    val clock: Cooldown

    fun handle(e: TickData) -> void !io {
        if clock.due(e.dtMs, 1000u64) {
            note("sched: сработал #{clock.fired} на {clock.nowMs} мс")
        }
    }
}
```

Манифест — обычный мод с `on load`/`on unload`; в конфиге загрузчика номер тика:
`"events": [{"id": 1300, "fqn": "org.example.sched/TickData"}], "tickEventId": 1300`.

Почему так, а не `acc = acc + dt; if acc > 1000 { acc = 0 }`: второй вариант теряет остаток
(на тике 33 мс точка сдвигается вперёд) и при лаге «догоняет» пачкой. Дедлайн от текущего
времени ошибку не накапливает.

Прогон на 100 тиках по 30 мс:

```
sched: сработал #1 на 0 мс
sched: сработал #2 на 1020 мс
sched: сработал #3 на 2040 мс
```

Интервал 1020 мс, а не 1000, потому что проверка идёт по границам кадров — зато он остаётся
1020 и на десятом срабатывании.

## 5. Чтение снимка мира (позиция игрока, время суток)

**Что получится:** пока ничего — **ждёт публикации снимка**.

Ядро умеет держать снимок мира (`wml_snapshot_begin/set_i64/set_f64/commit`, чтение —
`wml_query(key)` и команда `wml.snapshot_get`), но:

* Java-сторона снимок не публикует (в текущей сборке нет кода, который зовёт `wml_snapshot_*`
  по тику), поэтому любой ключ вернёт `WML_ERR_STATE`;
* из мода снимка не достать и потом: в мосте `Wm` метода чтения нет.

Когда заработает, в моде это будет вызов моста вида `Wm.query(key)`; ключи 0…1023, соответствие
«ключ → что за значение» задаёт сторона, которая снимок пишет. Проверить себя заранее можно
так: если `Wm.query` не компилируется — снимок ещё не подключён, и полагаться на него нельзя.

## 6. Логирование в журнал загрузчика

**Что получится:** строки мода попадают в `logs/wmloader.log` рядом с конфигом и в консоль игры
с префиксом ядра — удобно, когда мод грузится ночью на сервере и смотреть нечего.

```text
pkg org.example.log

use org.wmloader.api 1.0 -> Wm

mod LogMod 1.0.0 @game(minecraft, 26.3) @side(both) {
    requires org.wmloader.api 1.0

    on load hello
    on unload bye

    fun hello() -> void !io {
        Wm.log(1, "logmod: поднялся, версия 1.0.0")
    }

    fun bye() -> void !io {
        Wm.log(1, "logmod: выгружен")
    }
}
```

В журнале:

```
[wmloader] inf: мод: logmod: поднялся, версия 1.0.0
```

`note()` из `std.io` тоже работает, но идёт в `stdout` игры без метки и префикса — для «здесь и
сейчас» в консоли; `Wm.log` — когда нужен след в файле.

## 7. Подписка на событие через мост

**Что получится:** мод подписывается сам, в своём коде, без `.wmEvent` и без привязки `on` из
меты — удобно, когда обработчик и его состояние живут в одном классе.

```text
pkg org.example.bridge

use std.io -> note
use org.wmloader.api 1.0 -> GameEvent

class Sink {
    var hits: u32 = 0

    fun onAttack(e: GameEvent) -> void !io {
        hits = hits + 1
        note("bridge: событие, value={e.value}, всего {hits}")
    }
}
```

```text
pkg org.example.bridge

use std.io -> note
use org.wmloader.api 1.0 -> Wm

mod BridgeMod 1.0.0 @game(minecraft, 26.3) @side(both) {
    requires org.wmloader.api 1.0
    mount org.example.bridge/Sink as sink

    on load arm
    on unload disarm

    fun arm() -> void !io {
        val code = Wm.subscribe(2200, 10, sink.onAttack)
        note("bridge: подписка на 2200, код {code}")
    }

    fun disarm() -> void !io {
        Wm.unsubscribe(2200, sink.onAttack)
    }
}
```

Два условия: импорт **с версией** (`use org.wmloader.api 1.0 -> …`) и `requires` в манифесте.
Импорт без версии ломается в рантайме (см. [troubleshooting.md](troubleshooting.md)).

Проверено:

```
bridge: подписка на 2200, код 0
bridge: событие, value=41, всего 1
bridge: событие, value=41, всего 2
```

Если добавить `Wm.registerEvent(2200, "org.wmloader.api/GameEvent")`, тот же обработчик начнёт
получать и тики — при условии, что Java-сторона публикует тик.

## 8. Собственная команда из мода в игру (`wml_submit`)

**Что получится:** мод ставит команду в обратное кольцо, её забирает Java-сторона; сегодня —
команда уходит, ответа мод не видит.

```text
pkg org.example.submit

use std.io -> note
use org.wmloader.api 1.0 -> Wm

mod SubmitMod 1.0.0 @game(minecraft, 26.3) @side(both) {
    requires org.wmloader.api 1.0

    on load ask
    on unload bye

    fun ask() -> void !io {
        val seq = Wm.submit(1, 20, 22)
        note("submit: команда поставлена, seq={seq}")
    }

    fun bye() -> void { }
}
```

Что происходит на самом деле (проверено хостом, который играет роль Java-стороны):

```
submit: команда поставлена, seq=1
N2J kind=0x0002 seq=1 len=24
  CALL desc=1 argc=2 a=20 b=22
  Java ответил wml_complete(seq=1) rc=0 value=42
```

То есть протокол такой: мод пишет `CALL {descId, argc, args…}` в обратное кольцо, Java читает,
исполняет и отвечает `wml_complete(seq, status, value)`.

**Пока нет:** в собранном загрузчике Java-сторона эти `CALL` только считает и не отвечает, а
прочитать ответ из мода нечем — `take_result` в мосте нет. Плюс набор команд фиксирован
(`1` echo, `2` snapshot_get, `3` snapshot_tick, `4` mod_count, `5` subscriber_count,
`6` generation): зарегистрировать свою команду с обработчиком на стороне игры нельзя.

## 9. Состояние и счётчик в обработчике

**Что получится:** мод считает, сколько раз его вызвали, и пишет в лог не каждый раз, а по
порогу — без глобальных переменных и без единого байта кучи.

Файл кладётся рядом с `TickData` из рецепта 4 (тот же пакет):

```text
pkg org.example.sched

use std.io -> note

event TickCounter on TickData @prio(0) {
    atomic var ticks: u32 = 0

    fun handle(e: TickData) -> void !io {
        ticks = ticks + 1
        if ticks % 100u32 == 0u32 {
            note("count: {ticks} тиков, dt={e.dtMs} мс")
        }
    }
}
```

Поля экземпляра события:

* скаляры — только `atomic var` (без `atomic` компилятор отказывает кодом `WM2005`);
* ссылка на класс — `val state: Helper`, экземпляр создаёт ядро (в журнале
  `поле state (Helper) экземпляра … создано ядром`), состояние живёт до `wm_unload`;
* у каждого обработчика свой экземпляр: счётчик стража и счётчик наблюдателя не смешиваются;
* **на каждое ссылочное поле — свой экземпляр.** Два поля одного типа дают два разных объекта:

  ```text
  event TwoBoxes on TickData @prio(0) {
      val first: Box
      val second: Box

      fun handle(e: TickData) -> void !io {
          first.set(1u32)
          second.set(2u32)
          note("boxes: first={first.get()} second={second.get()}")
      }
  }
  ```

  В журнале — две строки «поле `first`/`second` (Box) … создано ядром», в выводе —
  `boxes: first=1 second=2`. Общего объекта «на тип» нет: полагаться на то, что два поля
  одного типа смотрят в один объект, нельзя.

Проверено: три тика — три вызова, `ticks=1,2,3`, состояние не сбрасывается между вызовами.

## 10. Мод выгружает сам себя

**Что получится:** мод работает, пока выполняется условие (кончился пробный период, отработал
сценарий, выключен флаг в конфиге), и сам просит ядро себя выгрузить — без перезапуска игры
и без падения процесса.

Нужен свой `.wmLink`, потому что метода выгрузки в мосте `Wm` нет. `TickData` — структура
нагрузки тика из рецепта 4 (тот же пакет):

```text
pkg org.example.selfu

native WmCore from "/path/to/libwmloader.dylib" 1.0 @abi(c) {
    pub fun unloadMod(id: str) -> i32 @native("wml_unload_mod") !io
}
```

Файл называется `WmCore.wmLink` (имя файла = имя типа), путь — `/path/to/libwmloader.dylib`,
тот же файл, что `nativeLib` в конфиге загрузчика.

```text
pkg org.example.selfu

use std.io -> note

event Lifetime on TickData @prio(0) {
    atomic var ticks: u32 = 0

    fun handle(e: TickData) -> void !io {
        ticks = ticks + 1
        if ticks == 5u32 {
            val code = WmCore.unloadMod("mod")
            note("selfu: попросил выгрузку на 5-м тике, код {code}")
        }
        if ticks <= 6u32 {
            note("selfu: тик {ticks}")
        }
    }
}
```

`"mod"` — это `id` мода, то есть имя его каталога в `mods/`. Проверено:

```
selfu: загружен, выгружусь сам на 5-м тике
selfu: тик 1 … selfu: тик 4
[wmloader] inf: выгрузка мода mod отложена до конца пампа
selfu: попросил выгрузку на 5-м тике, код 0
selfu: on unload выполнен
[wmloader] inf: мод mod выгружен
```

Правила, которые здесь работают:

* вызов из кода мода **не выгружает библиотеку под ногами**: ядро ставит выгрузку в очередь и
  выполняет её после `wml_pump` — поэтому «само-выгрузка» больше не роняет процесс;
* `on unload` мода исполняется как обычно, подписки снимаются, в реестре мод становится
  `status=3`;
* если от мода зависят другие загруженные моды, выгрузка отклоняется с `WML_ERR_DEPENDENCY`
  («от base зависит мод user», в журнале `WRN`) — тогда выгружать нужно набор целиком.

---

## Что не сработало и почему

| Рецепт | Состояние |
|---|---|
| предмет с обработчиком использования | Java не публикует `item.use*` — событие до мода не доходит |
| чтение снимка мира | Java не публикует снимок; из моста `wml_query` не вызвать |
| выпадающий при разрушении предмет | нужен loot table/свой класс блока — рецепта нет |
| собственная команда с ответом в мод | Java не отвечает на `CALL` мода, `take_result` в мосте нет |
