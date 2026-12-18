<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# Руководство автора мода

Путь целиком: установить инструменты → написать мод на WrkMine → собрать → положить в каталог
модов → запустить игру с загрузчиком → убедиться по журналу, что мод жив.

Все команды ниже выполнены на этой машине (macOS arm64, JDK 25.0.2, WrkMine 1.1.0); выводы
приведены как есть.

## 1. Что нужно на машине

| Инструмент | Проверка | Ожидаемо |
|---|---|---|
| Компилятор WrkMine | `wrkmine --version` | `WrkMine 1.1.0 (LLVM backend)` |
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
`callabi=aggregates-by-pointer` (контракт WrkMine 1.1.0) и `abi` (по нему сверяются зависимости).

## 4. `on load` и `on unload`

* `wm_init` ядра вызывает метод из `on load` после `dlopen` и всех проверок меты.
* `wm_unload` вызывает метод из `on unload` **перед** `dlclose`; после него арена строк мода
  освобождается, указатели на строки мода становятся недействительными.
* Методы называются только в `on load`/`on unload` — других функций с телом `.wmMod` не держит.
* Мод без `on load`/`on unload` собирается, но его код никто не вызовет: `mount` и методы
  становятся мёртвым грузом. Минимальный полезный мод — это `on load`.
* Падение внутри мода `on load` игрой не изолируется: в моём прогоне переполнение стека в
  `on load` убило процесс (`Illegal instruction: 4`). Сторож падений в ядре есть, но на
  переполнение стека он не рассчитан. Ошибку мода ищите до запуска игры.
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

Геттер `wm_mount$<алиас>` есть у классов. У `event`-типа его пока нет — экземпляр слушателя
создаёт `wm_new` (см. следующий раздел и «Пока нет» в [api-reference.md](api-reference.md)).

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

**Пока нет:** автоматических источников событий. Игровой тик уходит в ядро записью `TICK`,
но обработчики по ней не вызываются — ядро её только считает. Поэтому мод на тике сейчас
реагирует лишь на события, которые публикует Java-сторона.

**Пока нет:** состояние в обработчике через поле-ссылку. Объявление вида

```text
event Ticker on Payload @prio(10) {
    val state: Counter           // ← так сейчас нельзя
    …
}
```

собирается, но при первом вызове процесс падает: экземпляр события создаёт `wm_new`, а
ссылочное поле в нём не инициализировано (в обработчике чтение по нулевому указателю). Держите
обработчики без полей-ссылок, а состояние — в `mount`-классе мода.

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

Из самого загрузчика моду пока доступна одна вещь — нагрузка события. Мир, игрок, инвентарь,
регистрация блоков из мода отсутствуют; блоки и предметы объявляет Java-поставщик контента
(`contentProviders` в конфиге загрузчика, см. `examples/java`). Мост `Wm` (`org.wmloader.api`)
описан в [api-reference.md](api-reference.md) и пока не работает.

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

## 12. Диагностики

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
| `WM2006` | `@native` без `native`-блока или без `!io` | объявить в `.wmLink` целиком |
| `WM3001` | семантика: тип, `return`, неисчерпывающий `match` | читать текст диагностики |
| `WM3010` | присваивание в `val`-поле | объявить поле через `var` |
| `WM3011` | обращение к `T?` без проверки на `null` | `if x != null { … }` |
| `WM9001` | архитектурно запрещённая конструкция | см. спецификацию §12 |

Проверено прогоном: `WM0002`, `WM1001`, `WM1003`, `WM2003`, `WM3001`, `WM3010`. Остальные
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

Разбор частых отказов — в [troubleshooting.md](troubleshooting.md).

## 13. Чек-лист «мод работает»

1. `wrkmine check my-mod` — без диагностик.
2. `wrkmine build my-mod --out …` — есть `lib<Mod>.dylib` и `<Mod>.wmMeta`.
3. `wrkmine meta --dump` — `callabi=aggregates-by-pointer`, нужные `funcs`/`events` на месте.
4. Файлы лежат в `<wmloader.home>/mods/<id>/`, `.dylib` назван как `library` в мете.
5. В `wmloader.log` есть `мод N <id> [loaded]`.
6. `note()` из `on load` видна в консоли игры.
7. На выходе из игры в журнале есть `wm_unload`-строка мода и итоговая сводка.
