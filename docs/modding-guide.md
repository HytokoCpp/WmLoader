<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# Руководство автора мода

Путь целиком: установить инструменты → написать мод на WrkMine → собрать → положить в каталог
модов → запустить игру с загрузчиком → убедиться по журналу, что мод жив.

Все команды ниже выполнены на этой машине (macOS arm64, JDK 25.0.2, WrkMine 1.1.4); выводы
приведены как есть.

## 1. Что нужно на машине

| Инструмент | Проверка | Ожидаемо |
|---|---|---|
| Компилятор WrkMine | `wrkmine --version` | `WrkMine 1.1.4 (LLVM backend)` |
| Его stdlib | `echo "$WRKMINE_STDLIB"` | существующий каталог `…/WrkMine/stdlib` |
| Java 25 | `java -version` | `openjdk version "25…"` |
| Собранный загрузчик | `ls java/wmloader.jar` и `ls <build>/libwmloader.dylib` | оба файла (сборка — §10) |

Компилятор не входит в поставку WmLoader — его даёт установка WrkMine. Если `wrkmine` не в
`PATH`, задайте переменную `WRKMINE=/путь/к/wrkmine`: ядро берёт путь именно из неё.

## 2. Структура проекта мода

```
my-mod/
  org/example/hello/            ← путь = пакет модели (pkg org.example.hello)
    HelloMod.wmMod              точка входа: версия, @game/@side, mount, on load/on unload
    HelloState.wmClass          состояние и логика: поля, методы, !io
    TickPayload.wmData          плоская структура без логики (нагрузка события)
    TickHandler.wmEvent         слушатель события: `event X on Payload`
```

Правила, которые проверяет компилятор (`WM1001`, `WM1002`, `WM1003`):

* путь внутри проекта заканчивается на каталог пакета: `org/example/hello`;
* имя файла = имя объявленного типа: `HelloMod.wmMod` ↔ `mod HelloMod`;
* расширение = роль объявления: `struct` только в `.wmData`, `class` только в `.wmClass`,
  `event … on` только в `.wmEvent`, `mod` только в `.wmMod`.

| Расширение | Роль | Что внутри |
|---|---|---|
| `.wmMod` | точка входа | `pkg`, `mod <Имя> <версия> @game(...) @side(...)`, `requires`, `mount`, `on load`/`on unload` |
| `.wmClass` | объектная логика | `class`, `var`-поля, методы с эффектами (`!io`, `!thread`) |
| `.wmSClass` | чистые вычисления | `class` без эффектов, только `val`-поля |
| `.wmData` | данные | `struct`: поля, `@offset`/`@packed`, никаких методов |
| `.wmEvent` | слушатель события | `event <Имя> on <Тип> @prio(n)`, метод `handle` |
| `.wmRule` | контракт | `interface` |
| `.wmLink` | мост к нативу | `native … from "…"`, методы `@native("…")` |

## 3. Первый мод: только точка входа

`my-mod/org/example/hello/HelloMod.wmMod`:

```text
pkg org.example.hello

use std.io -> note

mod HelloMod 1.0.0 @game(minecraft, 26.3) @side(both) {
    on load activate
    on unload deactivate

    fun activate() -> void !io {
        note("hello: мод загружен")
    }

    fun deactivate() -> void !io {
        note("hello: мод выгружен")
    }
}
```

Проверка и сборка:

```bash
wrkmine check my-mod
wrkmine build my-mod --out /tmp/hello-out
```

```
wrkmine: 1 файл(ов), диагностик нет
wrkmine: пересборка (кеша нет)
wrkmine: объект "/tmp/hello-out/HelloMod.o" (target arm64-apple-darwin27.2.0, -O2)
wrkmine: библиотека "/tmp/hello-out/libHelloMod.dylib"
wrkmine: метаданные "/tmp/hello-out/HelloMod.wmMeta" (abi blake3:3d44ff4d2048…)
```

Что получилось — читаем мету и экспорты:

```bash
wrkmine meta --dump /tmp/hello-out/HelloMod.wmMeta
nm -gU /tmp/hello-out/libHelloMod.dylib | grep 'wm\$'
```

```
WMTA/3  target=aarch64-apple-darwin27.2.0  compiler=1.1  callabi=aggregates-by-pointer
binary blake3:7e22f31446b4…  abi blake3:3d44ff4d2048…
library libHelloMod.dylib
mod HelloMod

package  org.example.hello 1.0.0

funcs[2]
  wm$org.example.hello$HelloMod$activate                  () -> void  effects=io
  wm$org.example.hello$HelloMod$deactivate                () -> void  effects=io
```

```
_wm$org.example.hello$HelloMod$activate
_wm$org.example.hello$HelloMod$deactivate
_wm$org.example.hello$HelloMod$wm_init
_wm$org.example.hello$HelloMod$wm_unload
_wm$rt$…            (рантайм WrkMine: арена строк, last_error)
```

Три вещи, на которые смотреть в мете: `library` (как должен называться `.dylib` рядом),
`callabi=aggregates-by-pointer` (контракт WrkMine 1.1) и `abi` (по нему сверяются зависимости).

## 4. `on load` и `on unload`

* `wm_init` ядра вызывает метод из `on load` после `dlopen` и всех проверок меты.
* `wm_unload` вызывает метод из `on unload` **перед** `dlclose`; после него арена строк мода
  освобождается, указатели на строки мода становятся недействительными.
* Методы называются только в `on load`/`on unload` — других функций с телом `.wmMod` не держит.
* Мод без `on load`/`on unload` собирается, но его код никто не вызовет: `mount` и методы
  становятся мёртвым грузом. Минимальный полезный мод — это `on load`.
* Падение в `on load` (некорректный доступ к памяти) игру не роняет: ядро помечает мод
  выключенным (`[wmloader] ERR: мод <id> выключен: wm_init упал: SIGSEGV`), остальные моды
  продолжают работать, в кольцо уходит `FAULT {code=3}`. Исключение — переполнение стека
  (бесконечная рекурсия): оно процесс всё ещё убивает.
* Порядок выгрузки обратный порядку загрузки; у зависимостей — топологический порядок.

## 5. Состояние: `.wmClass` + `mount`

`my-mod/org/example/hello/Counter.wmClass`:

```text
pkg org.example.hello

class Counter {
    var seen: u32 = 0

    fun bump() -> u32 {
        seen = seen + 1
        return seen
    }
}
```

В манифесте — `mount` с алиасом:

```text
mod HelloMod 1.0.0 @game(minecraft, 26.3) @side(both) {
    mount org.example.hello/Counter as counter

    on load activate
    on unload deactivate

    fun activate() -> void !io {
        note("mount: загружен, счётчик {counter.bump()}")
    }

    fun deactivate() -> void !io { }
}
```

`mount` — единственный способ включить тип в мод (автосканирования нет). Экземпляр живёт между
`wm_init` и `wm_unload`, и мод получает к нему геттер:

```bash
nm -gU /tmp/mount-out/libHelloMod.dylib | grep wm_mount
```

```
_wm$org.example.hello$HelloMod$wm_mount$counter
```

В журнале загрузки видно, что состояние работает:

```
mount: загружен, счётчик 1
[wmloader] inf: мод org.example.hello 1.0.0 загружен (libHelloMod.dylib, типов 1, функций 2, событий 0)
```

Геттер `wm_mount$<алиас>` есть и у классов, и у `event`-типов (WrkMine 1.1.4). Экземпляр
слушателя ядро берёт из геттера при привязке с алиасом, иначе создаёт через `wm_new` (подробности
и ограничение — в [api-reference.md](api-reference.md), §1 и §3).

## 6. События

Нагрузка события — обычная структура в `.wmData`:

```text
pkg org.example.evt

struct Payload {
    pub dt: f32 = 0.0
    pub tick: u32 = 0
}
```

Слушатель — `.wmEvent`:

```text
pkg org.example.evt

use std.io -> note

event Ticker on Payload @prio(10) {
    fun handle(e: Payload) -> void !io {
        note("evt: тик {e.tick}, dt={e.dt}")
    }
}
```

Что здесь важно:

* `on Payload` — имя типа нагрузки; в мете оно попадает как `on org.example.evt/Payload`, по нему
  ядро и привязывает обработчик;
* `@prio(10)` — приоритет: большее значение вызывается раньше; при равенстве — порядок регистрации;
* `handle` получает нагрузку **копией** (`e.dt`, `e.tick` читаются как поля);
* `event X on T` без метода `handle` компилируется, но зарегистрировать его нельзя: в мете
  поле `handler` пустое, и ядро такой обработчик пропускает — событие есть, вызовов нет;
* `@cancel` (в мете `cancel=yes`) позволяет обработчику прервать цепочку, выставив поле
  `cancelled`; для этого тип нагрузки должен иметь поле `cancelled: i32`.

Мета собранного события:

```
event  org.example.evt/Ticker  size=8 align=8  inst=1
  on org.example.evt/Payload  prio=10  cancel=no
  handler wm$org.example.evt$Ticker$handle  effects=io

struct org.example.evt/Payload  size=8 align=4  flags=flat
  f32  dt   +0
  u32  tick +4
```

### Как событие доходит до обработчика

Ядро вызывает обработчик, когда в кольцо приходит запись `EVENT` с номером, привязанным к типу
нагрузки. Номер задаётся в конфиге загрузчика, а не в моде:

```json
{
  "events": [
    { "id": 2001, "fqn": "org.example.evt/Payload" }
  ]
}
```

Проверено на ядре: после привязки и записи `EVENT` обработчик вызван, нагрузка дошла
(`evt: тик 1, dt=0.05`), результат — `EVENT_RESULT id=2001 handled=1`.

### Тик игры

Тик — такой же обработчик события, только источник у него один: игровой поток. Цепочка такая:
Java публикует по тику запись `WML_KIND_TICK` (`tick`, `nanos`) → ядро раздаёт её обработчику,
привязанному к номеру тик-события. Мод ничего не публикует и `wml_dispatch` не вызывает: иначе
обработчик получил бы каждый тик дважды.

Нагрузка тика — структура, поля которой ядро заполняет **по именам**:

```text
pkg org.example.evt

struct TickPayload {
    pub dtMs: u32 = 0
    pub tick: u32 = 0
}
```

| Поле в структуре | Что кладёт ядро |
|---|---|
| `tick` | номер тика (u32 — младшие 32 бита, u64 — целиком) |
| `nanos` | время тика, нс (u64) |
| `dt` | мс с прошлого тика (f32/f64) |
| `dtMs` | мс с прошлого тика (u32/u64) |

Остальные поля остаются нулями. Слушатель — обычный `event … on TickPayload`, состояние — в
экземпляре события (`atomic var` для счётчиков; ядро держит экземпляр до `wm_unload`):

```text
use std.io -> note

event Ticker on TickPayload @prio(0) {
    atomic var ticks: u32 = 0

    fun handle(e: TickPayload) -> void {
        ticks = ticks + 1
        if ticks % 100u32 == 0u32 {
            note("evt: {ticks} тиков, dt={e.dtMs}")
        }
    }
}
```

Счётчики в экземпляре — `atomic var` (обработчик тика может прийти из потока игры, `var` без
`atomic` компилятор в `.wmEvent` не пропустит).

Включается двумя ключами конфига: обработчик привязывается к номеру (`events`), а ядру
говорится, что этот номер — тик:

```json
{
  "events": [ { "id": 1004, "fqn": "org.example.evt/TickPayload" } ],
  "tickEventId": 1004
}
```

На каждый тик в обратное кольцо уходит `EVENT_RESULT` с числом отработавших обработчиков —
Java видит, что тик дошёл. Проверено на ядре: пять записей `TICK` подряд дали пять
`EVENT_RESULT` и три строки из обработчика:

```
evt: тик 1, dt=0 мс, ticks=1, state=1
evt: тик 2, dt=50 мс, ticks=2, state=2
evt: тик 3, dt=50 мс, ticks=3, state=3
EVENT_RESULT=5, последний handled=1
мод status=0
```

Тот же сценарий есть в сборке ядра: `wml_smoke tick <mods_dir>` — 7/7.

В игре это работает: при старте в журнале видно `INFO: событие тика привязано в ядре: 1`, а мод
получает `livetest: первое событие тика, tick=1` и дальше тики потоком (проверено живым прогоном —
раздел 12). Ключевое условие: `tickEventId` в `wmloader.json` должен совпадать с номером в
`events`, иначе ядру нечего раздавать.

### Состояние в обработчике

Экземпляр события создаёт ядро по `instanceSize` из `.wmMeta` и держит его до `wm_unload`,
поэтому состояние живёт между вызовами:

```text
event Ticker on TickPayload @prio(10) {
    atomic var ticks: u32 = 0
    val state: Counter
    …
}
```

* скалярные поля — с инициализаторами из объявления (`atomic var`, если обработчик может
  вызываться из другого потока);
* ссылочное поле (`val state: Counter`) ядро создаёт само и подставляет в экземпляр — в журнале
  видно строку вида «поле state (Counter) экземпляра …/Ticker создано ядром» (проверено: обработчик
  отработал, счётчик в `state` вырос до 1 и до 2 на втором вызове, `wml_smoke state` — 11/11).

Привязка с алиасом `mount` (`wml_bind_event2(…, "tick")`) тоже работает: экземпляр берётся из
геттера `wm_mount$tick`, и ссылочные поля в нём ядро инициализирует так же, как на пути через
`wm_new` (проверено: обработчик отработал, счётчик в `state` вырос, мод не выключен).

### Подписка из мода (мост `Wm`)

Вместо объявления `.wmEvent` мод может подписаться сам — через мост `org.wmloader.api`:

`Sink.wmClass` — обработчик и его состояние:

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

`BridgeMod.wmMod` — подписка в `on load` и отписка в `on unload`:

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

Что важно: `requires org.wmloader.api 1.0` в манифесте — ядро само поднимает библиотеку пакета из
`$WRKMINE_STORE`; импорт можно писать без версии (`use org.wmloader.api -> Wm`) — с WrkMine ≥ 1.1.4
диапазон берётся из `requires`; обработчик — метод класса в `mount`, тогда состояние живёт в
экземпляре.

Сам пакет `org.wmloader.api` должен быть собран компилятором **≥ 1.1.2**: в старой мете нет
native-маркеров (`kind`, `cSymbol`, `library`), и члены моста не находятся. Признак старой
меты — предупреждение `wrkmine meta --dump`:
`мета собрана без native-маркеров (бит 1 flags) … пересоберите мод`. Пересборка — обычная:

```bash
"$WRKMINE" build native/api/org.wmloader.api --out /tmp/api-out
cp /tmp/api-out/*.dylib /tmp/api-out/*.wmMeta "$WRKMINE_STORE/org.wmloader.api/1.0.0/"
```

Проверено: мод с `Wm.subscribe(2200, 10, sink.onAttack)` и
`Wm.registerEvent(2200, "org.wmloader.api/GameEvent")` получает и `EVENT`, и тики
(`bmod: событие из моста, value=41, всего 1` … ), `Wm.log` печатает в журнал ядра
(`[wmloader] inf: мод: bmod: привет из моста`). Полный справочник моста — в
[api-reference.md](api-reference.md), §4.

## 7. Что доступно из мода

Из стандартной библиотеки WrkMine (подключается `use std.io -> note`):

| Пакет | Что даёт |
|---|---|
| `std.io` | `note(str)`, `out(str)` — строки в журнал; `readText`, `writeText`, `exists` |
| `std.str` | `split`, `join`, `contains`, `startsWith`, `toInt`, `toFloat`, срезы `s[a..b]` |
| `std.list`, `std.map` | коллекции в арене: `push/pop/len`, `set/get/has/remove`, `for … in` |
| `std.math` | `clamp`, `lerp`, `abs`, `min`, `max`, `sqrt`, `pow`, синусы |
| `std.time` | `nowMillis`, `nowNanos`, `sleep` (эффекты `!time`/`!io`) |
| `std.rand` | `seed`, `next`, `nextInt`, `nextFloat01` (`!rand`) |
| `std.arena` | обёртки `arena.new/free/size/used` |

Из самого загрузчика моду доступна нагрузка события (в том числе тика, если загрузчик его включает).
Снимок мира (`wml_query`) есть в C-API, но из мода недоступен — см. [api-reference.md](api-reference.md).
Мир, игрок, инвентарь,
регистрация блоков из мода отсутствуют; блоки и предметы объявляет Java-поставщик контента
(`contentProviders` в конфиге загрузчика, см. `examples/java`). Мост `Wm` (`org.wmloader.api`)
описан в [api-reference.md](api-reference.md), §4, и работает.

Строки и коллекции живут в арене мода и освобождаются при `wm_unload`; потолок арены строк —
256 МиБ на мод. Не собирайте строки в бесконечном тике.

## 8. Сборка

```bash
wrkmine check my-mod                    # лексер, парсер, роли, семантика — коды WMxxxx
wrkmine build my-mod --out /tmp/my-out  # .o, .dylib, .wmMeta
```

Полезные флаги `build`:

| Флаг | Зачем |
|---|---|
| `-O0 … -O3`, `-Os` | уровень оптимизации (по умолчанию `-O2`) |
| `-g` | DWARF: отладчик показывает функции и строки |
| `--emit-llvm` | рядом с объектом кладётся `<Mod>.ll` |
| `--out <dir>` | каталог артефактов (по умолчанию `build/wrkmine-out/<Mod>`) |
| `--no-cross-lto` | не подтягивать тела зависимостей |

Ядро само вызывает `wrkmine build`, если в каталоге мода лежат только исходники, — но только
при включённой сборке (`loadBuild` в конфиге). Кеш решения лежит в `<modsDir>/.wmloader-cache/`
и не пересобирает мод, пока исходники и компилятор не изменились.

## 9. Куда положить артефакты

```bash
mkdir -p <wmloader.home>/mods/my-mod
cp /tmp/my-out/libHelloMod.dylib /tmp/my-out/HelloMod.wmMeta <wmloader.home>/mods/my-mod/
```

* один каталог мода = один мод; вложенность допускается, `id` мода — путь каталога
  относительно `mods/` (`my-mod`, `pack/hello`);
* `.dylib` должен называться ровно так, как записано в поле `library` меты
  (`libHelloMod.dylib`); переименование ломает поиск — каталог считается не-модом;
* каталоги, начинающиеся с точки, пропускаются (там же лежит кеш);
* готовые артефакты грузятся без компилятора: сборка нужна только для исходников.

Проверить набор без игры можно любым хостом, который зовёт `wml_load_all` и печатает реестр
модов: так проверялся этот документ (C-хост на `wml_api.h`, 30 строк). Готового CLI-загрузчика
«загрузи каталог и покажи отчёт» в поставке пока нет.

## 10. Запуск игры

Загрузчик — `javaagent`: он ставит трансформер на классы игры, поднимает нативное ядро и грузит
моды из `mods/` рядом с конфигом.

### a. Собрать Java-часть

```bash
cd java
ASM_DIR=../third_party/asm ./build.sh
# → java/wmloader.jar, java/wmloader-agent.jar
```

### b. Сгенерировать профиль версии

```bash
cmake -G Ninja -S . -B /tmp/wmloader-app
cmake --build /tmp/wmloader-app
/tmp/wmloader-app/wmprofile versions
/tmp/wmloader-app/wmprofile generate --version <id> \
    --loader-jar java/wmloader.jar --agent-jar java/wmloader-agent.jar \
    --out /tmp/wmloader-profile
/tmp/wmloader-app/wmprofile check /tmp/wmloader-profile/versions/wmloader-<id>/wmloader-<id>.json --strict --jvm-check
```

`<id>` — установленная версия игры из колонки `версия`. На этой машине официальной 26.3 нет,
поэтому проверялось на установленной `26.3-mcp`: `generate --version 26.3-mcp` создал
`wmloader-26.3-mcp.json`, `launch-wmloader-26.3-mcp.sh` и положил jar загрузчика в `libraries/`.

`wmprofile versions` показывает, что установлено:

```
minecraft-home: …/Application Support/minecraft
версия         Java     библиотек состояние
26.3-mcp             25       56         полная (0 нет)
HytoCraft-26.4       25       57         не хватает библиотек (39 нет)
```

`check` прогоняет P1–P11 без запуска игры и печатает `check: 0 провал(ов), N предупреждени(й)`.
Предупреждение `WP1009 asset index` означает, что каталог `assets` ещё не скачан — лаунчер
докачает его при первом запуске.

### c. Конфиг загрузчика

`<wmloader.home>/wmloader.json` (пример — `examples/wmloader.json.example`):

| Ключ | По умолчанию | Смысл |
|---|---|---|
| `profile` | `minecraft-26.3` | id профиля версии из `profiles/` |
| `profilesDir` | `profiles` | каталог профилей рядом с конфигом |
| `modsDir` | `mods` | каталог модов рядом с конфигом |
| `nativeLib` | `libwmloader.dylib` | имя или абсолютный путь нативного ядра |
| `mode` | `agent` | `agent` (режим A) или `classloader` (режим B) |
| `side` | `auto` | `client`, `server` или `auto` |
| `strict` | `false` | падать, если не загрузился ни один мод |
| `verify` | `false` | проверять байткод после трансформации |
| `contentProviders` | `[]` | Java-классы, объявляющие блоки и предметы |
| `events` | `[]` | привязки `{ "id": N, "fqn": "pkg/Тип" }` |
| `loadBuild` | `false` | собирать моды из исходников на старте |
| `pumpBudgetMicros` | `2000` | бюджет обработки кольца за тик, мкс |

### d. Запуск

Через лаунчер: положите сгенерированный профиль в `versions/` стандартного лаунчера (`--install`)
или в инстанс Prism (`--target prism`) и запускайте версию `wmloader-26.3`.

Скрипт `launch-wmloader-<id>.sh`, который `wmprofile generate` кладёт рядом с профилем, для игры
пока не годится: он ссылается на `<out>/game/wmloader/wmloader.jar` (этого пути нет — jar лежит
в `<out>/wmloader/wmloader.jar`) и строит classpath как `$HOME_DIR/libraries/*`, что не даёт
классов игры. Запускайте через лаунчер или командой ниже — до тех пор, пока скрипт не починят в
`tools/wmprofile`.

Напрямую (как проверялось здесь):

```bash
java -XstartOnFirstThread --enable-native-access=ALL-UNNAMED \
     -javaagent:/path/wmloader.jar \
     -Dwmloader.home=/path/к/wmloader \
     -cp "<client.jar>:<библиотеки из version json>" \
     net.minecraft.client.main.Main --username Dev --version 26.3 --gameDir /tmp/game …
```

Флаг `--enable-native-access=ALL-UNNAMED` обязателен по смыслу: без него JDK 25 печатает
`WARNING: A restricted method in java.lang.System has been called` и в будущих выпусках
заблокирует загрузку нативной библиотеки.

Прямой запуск хорош для проверки загрузчика, но не для игры: в моём прогоне клиент дошёл до
`startup main-entry at 896 ms` и загрузил оба мода, а затем упал на инициализации графики —
нативы LWJGL извлекает лаунчер, а запуск «руками» этого не делает. Для игры используйте
лаунчер с профилем из шага b.

Признак успешного старта в журнале:

```
INFO: трансформер установлен: классов в индексе 10, точек 30
INFO: нативное ядро подключено: libwmloader.dylib abi 2 …
INFO: мод 0 hello [loaded] meta v3 callAbi 1
INFO: профиль minecraft-26.3 (Minecraft 26.3, worldVersion 5023), точек: 46, готово к инъекции: 30
INFO: маршрутов событий: 3
```

## 11. Как читать журнал

Загрузчик пишет три вида строк:

| Вид | Куда | Пример |
|---|---|---|
| сообщения ядра | `stderr` игры и `<wmloader.home>/logs/wmloader.log` | `[wmloader] inf: мод org.example.hello 1.0.0 загружен (…)` |
| сообщения Java-стороны | `wmloader.log` с меткой времени | `[21:54:18.960] [INFO] мод 0 hello [loaded] meta v3 callAbi 1` |
| `note()` из мода | `stdout` игры без префикса | `hello: мод загружен` |

Уровни ядра: `dbg:`, `inf:`, `WRN:`, `ERR:`. Строка `[wmloader] WRN: ни один мод не загрузился`
и код возврата `-15` означают, что набор модов пуст или все отказы; причина по каждому моду —
в его поле `reason` (в журнале — `мод N <id> [failed] … причина: …`).

Итоговая строка при выходе:

```
[INFO] итог: трансформировано классов 0 [], срабатываний advice 0; шина: тиков 0, записей в натив 0,
событий 0, ответов вычитано 0/0; ядро: libwmloader.dylib abi 2 …
```

По ней видно, дошло ли дело до тиков (`шина: тиков N`) и публикует ли мод/шина записи.

## 12. Живая проверка: установка и серверный прогон

Прежде чем искать причину по журналу, стоит прогнать штатную проверку: она поднимает настоящую
игру и говорит `PASS`/`FAIL` по каждому шагу.

### Поставить загрузчик

```bash
wmprofile install --home <wmloader.home> --version <id> \
    --loader-jar java/wmloader.jar --agent-jar java/wmloader-agent.jar \
    --native-lib <build>/libwmloader.dylib
```

Вывод:

```
установка WmLoader
  check    java  ← …/openjdk-25.0.2/…/bin/java (25.0.2)
  copy     <home>/wmloader.jar  ← java/wmloader-agent.jar
  copy     <home>/wmloader-core.jar  ← java/wmloader.jar
  copy     <home>/lib/libwmloader.dylib  ← <build>/libwmloader.dylib
  generate <home>/versions/wmloader-<id>/wmloader-<id>.json  ← профиль wmloader-<id>
  write    <home>/wmloader.json  ← profile=wmloader-<id>
  write    <home>/installed.json  ← манифест установки

готово: профиль wmloader-<id>, конфиг <home>/wmloader.json
```

Поставленный `wmloader.json` ссылается на `nativeLib: lib/libwmloader.dylib` и `modsDir: mods`;
каталог `mods/` установка не создаёт — сделайте его сами:

```bash
mkdir -p <wmloader.home>/mods/<id>
cp /tmp/my-out/libHelloMod.dylib /tmp/my-out/HelloMod.wmMeta <wmloader.home>/mods/<id>/
```

`wmprofile install --dry-run` показывает те же шаги, ничего не меняя; `wmprofile uninstall
--home <home>` убирает поставленное по манифесту.

### Прогнать игру без окна

```bash
bash tests/live/run.sh
```

Скрипт собирает агент и ядро, поднимает **выделенный сервер** (`net.minecraft.server.Main
--nogui`) с агентом, ждёт готовности, держит мод до нужного числа тиков, гасит игру по SIGTERM
(чтобы сработал shutdown-hook) и проверяет оба лога. Окно не открывается; сети не нужно.

Настоящий вывод на этой машине (режим `server`):

```
старт   готовность через 6 с
── проверки (server) ──────────────────────────────────────────────
PASS  сервер поднялся и тикает
      [22:17:53] [Server thread/INFO]: Done (0.322s)! For help, type "help"
PASS  агент установил трансформер
      INFO: трансформер установлен: классов в индексе 12, точек 32
PASS  нативное ядро подключено
      INFO: нативное ядро подключено: libwmloader.dylib abi 2 …
PASS  рабочий мод загружен
      INFO: мод 0 livetick [loaded] meta v3 callAbi 1
PASS  wm_init выполнен в живом клиенте
      livetest: wm_init ok
PASS  событие тика дошло до мода
      livetest: первое событие тика, tick=1
PASS  тики идут потоком
      мод насчитал 3 порций по 20 тиков, последняя: livetest: тиков 60, tick=60
PASS  публикации в кольцо ядра: 74 при 74 тиках
      каждый тик дошёл до кольца (допуск 5)
PASS  отказов по backpressure: 0
PASS  FAULT отсутствует
PASS  процесс жив до конца прогона
      погашен тестом по SIGTERM, код 143
ИТОГ server: PASS 11, FAIL 0
```

Что означает каждый `PASS`:

| Строка | Что доказано |
|---|---|
| `сервер поднялся и тикает` | игра стартовала и дошла до `Done (…)` |
| `агент установил трансформер` | `-javaagent` подключился и нашёл точки профиля |
| `нативное ядро подключено` | `dlopen` ядра удался, `abi 2` совпал |
| `рабочий мод загружен` | ваш мод прошёл проверки меты и попал в реестр как `[loaded]` |
| `wm_init выполнен` | код `on load` реально исполнился внутри игры |
| `событие тика дошло до мода` | обработчик вызван из игрового тика |
| `тики идут потоком` | обработчик вызывается не один раз, а десятки |
| `публикации в кольцо ядра` | каждый тик дошёл до кольца (допуск 5) |
| `отказов по backpressure: 0` | кольцо не переполнялось |
| `FAULT отсутствует` | ни один мод не падал |
| `процесс жив до конца прогона` | игра не упала сама |

Код возврата: `0` — все `PASS`, `1` — есть `FAIL`, `2` — предусловия (нет Java 25, `wrkmine`,
`client.jar`, библиотек или ассетов; скрипт говорит, чего именно не хватает).

### Отрицательные режимы: проверка диагностики

Их лучше прогонять, когда мод уже работает — они показывают, что вы увидите при поломке:

```bash
WM_LIVE_MODE=broken-hash bash tests/live/run.sh   # испорченный .dylib рядом с рабочим модом
WM_LIVE_MODE=crash-init  bash tests/live/run.sh   # SIGSEGV в wm_init
WM_LIVE_MODE=crash-abort bash tests/live/run.sh   # abort() в wm_init
```

```
PASS  мод с битым binary_hash отбит до dlopen
      [wmloader] ERR: мод 01-broken: binary_hash не сошёлся: в .wmMeta a27798737e485759…,
      файл даёт blake3:195609bda3df0482… (артефакт собран другой версией компилятора — пересоберите мод)
PASS  рабочий мод загружен
ИТОГ broken-hash: PASS 12, FAIL 0

PASS  мод, падающий в wm_init (SIGSEGV), отбит
      [wmloader] ERR: мод 01-crash выключен: wm_init упал: SIGSEGV (некорректный доступ к памяти)
PASS  сосед тикает после отказа
PASS  FAULT зафиксирован для упавшего мода
ИТОГ crash-init: PASS 13, FAIL 0
```

В отрицательных режимах `FAIL` значит «отказ не случился» или «отказ без причины», а не «мод
плохой»: ожидаемое поведение — отказ с внятной диагностикой и живой сосед.

### Что делать при `FAIL`

| Что упало | Куда смотреть |
|---|---|
| `сервер поднялся и тикает` | лог игры `build/live/logs/client-<режим>.out`: JVM, порт, версия |
| `нативное ядро подключено` | путь `nativeLib` в `<home>/wmloader.json`, `abi` ядра против `WML_ABI_VERSION` |
| `рабочий мод загружен` | `[wmloader] ERR: мод … …` — причина в поле `reason` (хеш, мета, ABI) |
| `wm_init выполнен` | падение в `on load`: `wm_init упал: SIGSEGV`, в журнале есть `FAULT` |
| `событие тика дошло до мода` / `тики идут потоком` | `tickEventId` в конфиге и номер в `events`; обработчик в моде |
| `публикации в кольцо ядра` | бюджет `pumpBudgetMicros`, перегрузка обработчика |
| `отказов по backpressure` | обработчик не успевает: `[wmloader] WRN: кольцо полно` |
| `FAULT отсутствует` | в журнале `мод … выключен: …` — мод упал, ищите строку `FAULT` |

Полное описание режимов и переменных — `tests/live/README.md`.

## 13. Диагностики

Коды `WMxxxx` печатает компилятор (на этапе `check`/`build`) и ядро при загрузке. Формат
строки компилятора:

```
my-mod/org/example/hello/HelloMod.wmMod:12:5: error: ожидается `)`, встречено `}` [WM0002]
      }
      ^
  hint: закрывающая `)` после аргументов
```

### Компилятор WrkMine

| Код | Человеческое объяснение | Что делать |
|---|---|---|
| `WM0002` | синтаксис: не закрыта скобка, кавычка, лишний символ | смотреть на `hint` под строкой |
| `WM0001` | лексика: недопустимый символ, незакрытый литерал | править литерал |
| `WM1001` | `pkg` не совпадает с каталогом файла | путь файла должен заканчиваться на путь пакета |
| `WM1002` | имя файла ≠ имя объявленного типа | `HelloMod.wmMod` объявляет `mod HelloMod` |
| `WM1003` | ключевое слово не для этого расширения | `class` → `.wmClass`, `struct` → `.wmData` |
| `WM1004` | в файле два объявления верхнего уровня | один тип — один файл |
| `WM1010` | конфликт имён от `use` | разные псевдонимы при импорте |
| `WM1020` | дубль члена в типе | переименовать поле или метод |
| `WM2001` | конструкция запрещена ролью файла | см. таблицу ролей в спецификации языка WrkMine (§2.1) |
| `WM2002` | вызов с эффектом из `.wmSClass` | перенести в `.wmClass` |
| `WM2003` | метод в `.wmData` (или `var` в `.wmSClass`) | логику — в `.wmClass`, данные — в `struct` |
| `WM2005` | изменяемое состояние в `.wmEvent` без `atomic` | объявить `atomic var` |
| `WM2006` | `@native` без `native`-блока или без `!io` | объявить в `.wmLink` целиком |
| `WM3001` | семантика: тип, `return`, неисчерпывающий `match` | читать текст диагностики |
| `WM4002` | зависимость из `requires` не разрешена — это **предупреждение**, сборка проходит | положить пакет в store; иначе вызов его члена соберётся в заглушку и упадёт в `wm_init` |
| `WM3010` | присваивание в `val`-поле | объявить поле через `var` |
| `WM3011` | обращение к `T?` без проверки на `null` | `if x != null { … }` |
| `WM9001` | архитектурно запрещённая конструкция | см. спецификацию §12 |

Проверено прогоном: `WM0002`, `WM1001`, `WM1003`, `WM2003`, `WM2005`, `WM3001`, `WM3010`. Остальные
строки — из каталога диагностик компилятора WrkMine (его `README.md`, раздел «Коды диагностик»).

### Загрузчик

| Код / текст | Что случилось | Что делать |
|---|---|---|
| `WM4001` | `abi_hash` зависимости не совпал с тем, что записан у потребителя | пересобрать зависимость и потребитель одним компилятором; сверить `abi` в `meta --dump` |
| `WM4002` | символ не найден при загрузке | мод и зависимость собраны от разных версий — пересобрать |
| `binary_hash не сошёлся: … (артефакт собран другой версией компилятора — пересоберите мод)` | `.dylib` не соответствует мете | `wrkmine build` заново |
| `файл усечён на смещении N` | `.wmMeta` побит или скопирован частично | скопировать файл целиком |
| `trailer .wmMeta не совпадает с abi_hash` | мета собрана до контракта 1.1.0 | пересобрать мод |
| `мод не собран (WML_LOAD_BUILD выключен)` | в каталоге только исходники | собрать вручную или включить `loadBuild` |
| `в <dir> нет ни одного каталога мода` | ни одного каталога с мета+библиотекой или исходниками | проверить имена файлов (`library` в мете) |
| `wrkmine build: код 127` | компилятор не найден | задать `WRKMINE` или `PATH` |
| `wrkmine build: код 1` | компилятор отверг исходник | исправить по коду `WMxxxx` выше |
| `мод <id> выключен: wm_init упал: SIGSEGV` | падение в `on load`, изолированное ядром | мод помечен выключенным (`FAULT {code=3}`), игра жива: править код |
| `мод <id> выключен: обработчик события N упал: SIGSEGV` | падение в обработчике, изолированное ядром | подписки мода сняты (`FAULT {code=5}`), до перезапуска набора мод не работает |

Разбор частых отказов — в [troubleshooting.md](troubleshooting.md).

## 14. Чек-лист «мод работает»

1. `wrkmine check my-mod` — без диагностик.
2. `wrkmine build my-mod --out …` — есть `lib<Mod>.dylib` и `<Mod>.wmMeta`.
3. `wrkmine meta --dump` — `callabi=aggregates-by-pointer`, нужные `funcs`/`events` на месте.
4. Файлы лежат в `<wmloader.home>/mods/<id>/`, `.dylib` назван как `library` в мете.
5. В `wmloader.log` есть `мод N <id> [loaded]`.
6. `note()` из `on load` видна в консоли игры.
7. На выходе из игры в журнале есть `wm_unload`-строка мода и итоговая сводка.

## 15. Производительность

Замеры стендом `tests/bench` (C-API ядра, без окна и без Java-клиента), 100 000 итераций,
Apple M1 Max, arm64. Повторить у себя: `tests/bench/run.sh` (нужен собранный `wmlo_bench` —
конфигурация с `-DWMLOADER_BUILD_NATIVE=ON`). Таблица ниже — мой прогон на этой машине:

| метрика | единица | среднее | p50 | p99 | что меряется |
|---|---|---|---|---|---|
| `ring_publish_1b` | нс/запись | 11.0 | 11 | 11 | запись в кольцо, payload 1 байт |
| `ring_publish_64b` | нс/запись | 12.3 | 12 | 13 | payload 64 байта |
| `ring_publish_1024b` | нс/запись | 30.5 | 30 | 73 | payload 1 КиБ |
| `ring_pump` | нс/запись | 13.0 | 13 | 13 | вычитка очереди, payload 64 байта |
| `dispatch_1` | нс/событие | 681.5 | 667 | 792 | рассылка события, 1 подписчик |
| `dispatch_4` | нс/событие | 672.1 | 667 | 791 | 4 подписчика |
| `dispatch_16` | нс/событие | 701.1 | 667 | 833 | 16 подписчиков |
| `call_mod` | нс/вызов | 367.1 | 375 | 458 | вызов функции мода по сигнатуре |
| `load_10_mods` | мс | 131.4 | 39 | 185 | сборка набора из 10 модов из кэша |

Что это значит для автора мода:

* **Тик.** Запись тика в кольцо плюс её вычитка — около 15–25 нс. При 20 тиках в секунду это
  доли микросекунды в секунду: накладные расходы загрузчика не видны, пока вы ничего не делаете.
* **Событие.** Рассылка одного события — около 0.7 мкс, и она **не растёт** с числом
  подписчиков: у 1, 4 и 16 подписчиков p50 одинаковые (667 нс), потому что стенд мерит пустые
  обработчики. Десять событий за тик — примерно 7 мкс накладных расходов. Дорого не событие,
  а ваш обработчик.
* **Вызов функции мода из Java** (`wml_call` по разобранной сигнатуре) — около 0.37 мкс. Это
  путь для редких запросов, а не для горячего цикла: десятки тысяч вызовов в тик упрутся в него
  раньше, чем в игру.
* **Загрузка набора.** Десять модов из кэша — медиана 39 мс, хвост до 185 мс (первый прогон
  холодный: проверка меты, `dlopen`, `wm_init`). На старте игры это заметно только при десятках
  модов; повторный запуск с кешем быстрее.
* **Бюджет тика — 50 мс** (20 TPS). Обработчик исполняется **в потоке игры**: 1 мс в нём — это
  1 мс тика, 50 мс — пропущенные тики и «игра зависла». Накладные расходы загрузчика при этом
  составляют тысячные доли процента бюджета — узкое место всегда ваш код.
* **Строки в тике.** Каждая интерполяция и конкатенация уходит в арену строк мода и живёт до
  `wm_unload` (потолок 256 МиБ). Строка на каждый тик = рост памяти на весь срок жизни мода:
  собирайте строку по событию, а не по кадру.
* `wml_query` в стенде пропускается (`rc=-16`): снимок мира имеет смысл только при живой
  Java-стороне, а она в замеры не входит.

Итог одной фразой: загрузчик стоит ~0.7 мкс на событие и почти ничего на тик — всё, что вы
почувствуете в игре, это время вашего обработчика, умноженное на частоту его вызова.
