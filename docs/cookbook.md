<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# Кулинарная книга: готовые рецепты

Одиннадцать рецептов, с которых начинают писать моды. Каждый фрагмент собран и прогнан на этой
машине (WrkMine 1.1.4, macOS arm64); где что-то ещё не работает — так и написано.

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

**Что получится:** когда игрок использует предмет, мод решает, тратить его или нет: обработчик
с `@prio` и `@cancel` может отменить использование. Мод-сторона готова; в игре событие пока не
публикуется — **ждёт публикатора на стороне Java**.

```text
pkg org.example.use

use std.io -> note

event UseWatch on UseEvent @prio(10) @cancel {
    atomic var refusals: u32 = 0

    fun handle(e: UseEvent) -> void !io {
        if e.player == 0 {
            return
        }
        refusals = refusals + 1
        e.cancelled = 1
        note("use: использование отменено, отказов {refusals}")
    }
}
```

`UseEvent` — класс с полями `player`, `cancelled` (как в `examples/flagship`, файл
`UseWatch.wmEvent`). Приоритет `10` значит «решаю раньше остальных», `@cancel` — «могу
отменить», а отмена видна ядру в `EVENT_RESULT.cancelled` и Java-стороне.

Что проверено: мод собирается и через хост отрабатывает сценарий целиком
(`examples/flagship/selftest.sh` — `событие использования: фонарь зажжён на 400 тиков`,
`кулдаун и день отменяют использование (@cancel, cancelled=1 ×2)`).

**Пока нет:** в игре Java-сторона не публикует `EVENT` для `item.use*` — в серверном прогоне
мод получит только тик. Когда публикатор появится, рецепт заработает без правок в моде: профиль
уже знает точки `item.use`, `item.use-on`, `item.finish-use`.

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

**Что получится:** мод в тике читает кадр мира — позицию игрока, время суток — и пишет в лог
человеческие строки. Кадр публикует Java-сторона, мод всегда видит его целиком.

Свой `.wmLink` больше не нужен: чтение есть в штатном мосте `Wm` и возвращает значение напрямую.
В манифесте мода нужен `requires org.wmloader.api 1.0`.

```text
pkg org.example.world

use std.io -> note
use org.wmloader.api -> Wm

event WorldRead on TickPayload @prio(0) {
    fun handle(e: TickPayload) -> void !io {
        val tick = Wm.query(1i32)
        if tick == 0i64 {
            note("world: снимок ещё не публиковался")
            return
        }
        if Wm.query(8i32) == 0i64 {
            note("world: тик {tick}, локального игрока в кадре нет")
            return
        }
        note("world: тик {tick}, день {Wm.query(3i32)}, x={Wm.queryF64(20i32)}")
    }
}
```

Ключи — из таблицы `native/api/snapshot.tsv`:

| Ключ | Поле | Тип |
|---|---|---|
| 1 | `tick` (свежесть кадра) | i64 |
| 3 | `day_time` (0…23999) | i64 |
| 8 | `player_present` (1 — игрок есть) | i64 |
| 20–22 | `px`, `py`, `pz` | f64 |
| 23–24 | `yaw`, `pitch` | f64 |
| 25–26 | `health`, `max_health` | f64 |

Правило: `0` значит «данных нет», поэтому свежесть проверяют по `tick`, а не по нулю
координаты: игрок вполне может стоять в `x = 0`.

Проверено: `world: тик 4242, день 6000, x=128.5` — при кадре, опубликованном хостом.

**Пока нет:** в самой игре кадр пока никто не публикует (Java-сторона снимок не собирает), так
что `Wm.query` вернёт `0` и мод скажет «снимок ещё не публиковался». Ключ `publishSnapshot` в
конфиге загрузчика есть, кода за ним нет.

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

Два условия: `requires org.wmloader.api 1.0` в манифесте и импорт `use org.wmloader.api -> Wm`
(версию в `use` можно не писать — с WrkMine ≥ 1.1.4 диапазон берётся из `requires`).
Пакет `org.wmloader.api` должен быть собран компилятором ≥ 1.1.2, иначе члены моста не
находятся (см. [troubleshooting.md](troubleshooting.md)).

Проверено:

```
bridge: подписка на 2200, код 0
bridge: событие, value=41, всего 1
bridge: событие, value=41, всего 2
```

Если добавить `Wm.registerEvent(2200, "org.wmloader.api/GameEvent")`, тот же обработчик начнёт
получать и тики — при условии, что Java-сторона публикует тик.

## 8. Собственная команда из мода в игру (`wml_submit`)

**Что получится:** мод раз в N тиков спрашивает игру (например «какой сейчас тик?»), на
следующем тике забирает ответ и пишет его в лог. Это единственный канал «мод → игра».

Мост `Wm` умеет и это — свой `.wmLink` не нужен (в манифесте нужен
`requires org.wmloader.api 1.0`):

```text
pkg org.example.world

use std.io -> note
use org.wmloader.api -> Wm

event CmdTick on TickPayload @prio(0) {
    atomic var pending: i64 = 0i64

    fun handle(e: TickPayload) -> void !io {
        if pending > 0i64 {
            if Wm.takeStatus(pending) != -16i32 {
                note("cmd: ответ на запрос {pending}: {Wm.takeResult(pending)}")
                pending = 0i64
            }
        }
        if pending == 0i64 && e.tick % 10u32 == 0u32 {
            val seq = Wm.submit(1i32, 20i64, 22i64)
            if seq > 0i32 {
                pending = seq as i64
            }
        }
    }
}
```

Дескрипторы команд ядра: `1` echo (`a + b`), `2` `snapshot_get(key)`, `3` `snapshot_tick`,
`4` `mod_count`, `5` `subscriber_count`, `6` `generation`.

Как читать ответ:

* **`takeStatus(seq)` — peek**, слот не трогает: `0` — ответ есть, `-16` — ответа ещё нет.
  Звать можно сколько угодно раз;
* **`takeResult(seq)` забирает** значение и обнуляет слот: после него `takeStatus` даёт `-16`,
  а `takeResult` — `0`. Порядок в рецепте поэтому такой: сначала статус, потом значение;
* ответ, значение которого равно нулю (`wml.echo(0, 0)`), отличается от «ответа нет» именно
  статусом — на `0` от `takeResult` не завязывайтесь.

Проверено: `cmd: ответ на запрос 10: 42` (`wml.echo(20, 22)`), после `takeResult` статус того
же запроса — `-16`, значение — `0`. Семантика статуса проверена `wml_smoke commands` (18/18):
`takeStatus` дважды → `0, 0`, затем `takeResult` → значение, затем `-16`/`0`.

**Пока нет:** в игре ответа не будет — `CALL` мода в обратном кольце Java-сторона только
считает и выбрасывает, `wml_complete` не зовётся. Поэтому `takeResult` будет возвращать `0`
до тех пор, пока на стороне Java не появится обработчик команд мода. Набор дескрипторов
фиксирован — зарегистрировать свою команду нельзя.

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

Свой `.wmLink` не нужен: выгрузка есть в мосте (`Wm.unload`); в манифесте нужен
`requires org.wmloader.api 1.0`. `TickData` — структура нагрузки тика из рецепта 4 (тот же пакет).

```text
pkg org.example.selfu

use std.io -> note
use org.wmloader.api -> Wm

event Lifetime on TickData @prio(0) {
    atomic var ticks: u32 = 0

    fun handle(e: TickData) -> void !io {
        ticks = ticks + 1
        if ticks == 5u32 {
            val code = Wm.unload("mod")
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

## 11. Свой тип события (локальный мост)

**Что получится:** мод подписывается на событие со **своей** структурой нагрузки — не на
штатный `GameEvent` с полями `kind/value`, а на собственный тип с осмысленными полями.

`Wm.subscribe` принимает обработчик `(GameEvent) -> void`, поэтому для своего типа
генерируется локальный мост — тот же C-символ ядра, но с типом мода:

```bash
native/tools/wm-link.sh --event com.example.local/LocalPayload \
    --out my-mod/com/example/local/ \
    --loader /path/to/libwmloader.dylib
```

```
сгенерировано: my-mod/com/example/local/WmLocal.wmLink (событие com.example.local/LocalPayload, пакет com.example.local)
```

Дальше — обычная подписка из `on load`:

```text
pkg com.example.local

use std.io -> note

event LocalTick on LocalPayload @prio(0) {
    fun handle(e: LocalPayload) -> void !io {
        note("local: tick={e.tick}, value={e.value}")
    }
}
```

```text
mod LocalMod 1.0.0 @game(minecraft, 26.3) @side(both) {
    mount com.example.local/Watch as watch

    on load up
    on unload down

    fun up() -> void !io {
        WmLocal.registerEvent(1500, "com.example.local/LocalPayload")
        WmLocal.subscribe(1500, 2, watch.onLocal)
    }

    fun down() -> void {
        WmLocal.unsubscribe(1500, watch.onLocal)
    }
}
```

Проверено: `local: подписка через локальный мост`, затем
`local: событие tick=1 value=100, всего 1` и `… value=200, всего 2` на двух событиях.

Зачем так: штатный мост привязан к `GameEvent` (поля `kind`, `value`, `cancelled`), а
локальный даёт моду свои поля и свой размер нагрузки — плата в том, что путь к ядру в
сгенерированном файле надо держать актуальным (он подставляется из `--loader`).

---

## Что не сработало и почему

| Рецепт | Состояние |
|---|---|
| предмет с обработчиком использования | мод готов (`examples/flagship`), но Java не публикует `item.use*` — в игре событие не приходит |
| чтение снимка мира | мод читает (`examples/read-world`), но Java не публикует кадр — `Wm.query` вернёт `-16` |
| собственная команда с ответом | мод спрашивает и забирает ответ (`examples/world-cmd`), но в игре Java не отвечает на `CALL` мода |
| выпадающий при разрушении предмет | нужен loot table/свой класс блока — рецепта нет |
