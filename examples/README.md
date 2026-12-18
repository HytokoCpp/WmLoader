<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# Примеры модов WmLoader

Здесь лежат моды, которые собираются текущим `wrkmine` (WrkMine 1.1.x, мета WMTA/3) и
**грузятся настоящим нативным ядром** — не макеты для документации. Каждый пример можно
проверить одной командой на этой машине.

| Пример | Что показывает | Проверка |
|---|---|---|
| [`flagship/`](flagship/README.md) | **витрина**: блок и предмет, событие использования с `@cancel`, тик с кулдауном, снимок мира, команда в игру — «поставь и поиграй» | `./examples/flagship/selftest.sh` |
| `mod/` + `java/` | сквозной пример загрузчика: тик, состояние, блок и предмет через мост контента | `ctest -R integration.example` |
| [`hello-block/`](hello-block/README.md) | блок и предмет через мост контента, лог объявления | `./examples/hello-block/selftest.sh` |
| [`tick-logic/`](tick-logic/README.md) | логика: состояние, два порога, реакция на тик | `./examples/tick-logic/selftest.sh` |
| [`event-guard/`](event-guard/README.md) | приоритет, `@cancel`, изменение поведения | `./examples/event-guard/selftest.sh` |
| [`world-cmd/`](world-cmd/README.md) | мод спрашивает игру командой и забирает ответ из обратного кольца | `./examples/world-cmd/selftest.sh` |
| [`self-subscribe/`](self-subscribe/README.md) | мод подписывается на событие сам, через мост ядра | `./examples/self-subscribe/selftest.sh` |
| [`read-world/`](read-world/README.md) | чтение снимка мира: позиция игрока, время суток | `./examples/read-world/selftest.sh` |
| [`graceful-exit/`](graceful-exit/README.md) | проверка на старте и тихий уход мода без падения | `./examples/graceful-exit/selftest.sh` |
| [`multi-field/`](multi-field/README.md) | три поля одного типа в событии не затирают друг друга | `./examples/multi-field/selftest.sh` |
| [`self-unload/`](self-unload/README.md) | мод сам просит ядро выгрузить его, соседи живы | `./examples/self-unload/selftest.sh` |

## Как устроена проверка

`selftest.sh` каждого примера самодостаточен и делает одно и то же:

1. находит компилятор WrkMine (`WRKMINE_BIN`, иначе снимок тега
   `~/Documents/wrk-tags/v1.1.4/build/wrkmine`, затем старый тег и рабочее дерево);
2. собирает нативное ядро в `$TMPDIR/wmlo-examples-core` (один раз, дальше — досборка);
3. собирает мод: `wrkmine build <пример>/mod --out …`;
4. кладёт `lib<Mod>.dylib` + `<Mod>.wmMeta` в тестовый `mods/<имя>/`;
5. грузит каталог ядром (`wml_load_all` с `WML_LOAD_BUILD|WML_LOAD_VERIFY`) через
   `examples/harness/wmlo_example_host.cpp`, при необходимости привязывая тип события к
   номеру (`wml_bind_event2`) и отдавая записи через кольцо;
6. сверяет вывод (`ok`/`FAIL`) и выгружает мод (`wml_unload_all`). Код 0 — всё сошлось.

Хост-харнесс — не игра и не профиль запуска: он нужен ровно для того, чтобы пример
доказал, что сборка, мета, привязка обработчика и вызов работают. Общая часть скриптов —
`harness/selftest-common.sh`; переопределяются `WRKMINE_BIN`, `WRKMINE_STDLIB`,
`WMLOADER_CORE_BUILD`, `WMLOADER_WORK`.

Все примеры собираются компилятором из снимка тега — WrkMine 1.1.4. **Пакет
`org.wmloader.api` из store обязан быть собран компилятором ≥ 1.1.2**: в мете старого пакета
нет native-обёрток `wm$…$Wm$…`, и вызов моста из мода обрывается. `selftest.sh` примера
`self-subscribe` пересобирает пакет сам.

```bash
./examples/hello-block/selftest.sh
./examples/tick-logic/selftest.sh
./examples/event-guard/selftest.sh
./examples/world-cmd/selftest.sh
./examples/self-subscribe/selftest.sh
./examples/read-world/selftest.sh
./examples/graceful-exit/selftest.sh
./examples/multi-field/selftest.sh
./examples/self-unload/selftest.sh
./examples/flagship/selftest.sh
```

## Чего в примерах нет

- Регистрации контента из мода: мод только объявляет, в реестры контент кладёт Java-провайдер
  из `contentProviders`. Команды в Java у мода есть (`wml_submit`, см. `world-cmd` и `flagship`),
  но дескриптора «зарегистрируй блок/предмет» в таблице команд нет.
- Живого клиента: вызов обработчика из тика игры и отмена настоящей атаки проверяются
  в M2/M3, когда появится профиль запуска. В README каждого примера это написано
  отдельной строкой таблицы «Статус».

## Свой тип события: сгенерированный мост

Штатный `Wm.subscribe` из `org.wmloader.api` принимает обработчик только с нагрузкой
`GameEvent`. Если у мода свой payload (например, `TickPayload` с `tick`/`dtMs`), мост
генерируется одной командой — в пакет мода попадает `WmLocal.wmLink` с нужным типом
обработчика и всеми остальными вызовами (`query`, `queryF64`, `submit`, `takeResult`,
`takeStatus`, `unload`, `registerEvent`, `setTickEvent`, `log`):

```bash
tools/wm-link.sh --event org.example.mymod/TickPayload                  --out examples/mymod/mod/org/example/mymod/                  [--loader /path/to/libwmloader.dylib]
```

Без `--loader` в файле остаётся плейсхолдер `@WMLOADER_LIB@` — его подставляет установщик
загрузчика (в примерах это делает `selftest.sh`). Имя файла обязано совпадать с типом
объявления (`WmLocal.wmLink`). Так сделано в `graceful-exit` и `flagship`.

## Три способа получить событие в моде

| Способ | Кто включает | Где номер события | Когда уместен |
|---|---|---|---|
| привязка из конфига | ядро: `wml_bind_event2(id, fqn, NULL)` по профилю событий | в профиле/хосте, одинаков для всех модов | событие игры (атака, взаимодействие) шлёт Java-сторона; мод только объявляет `event … on <Тип>` в `.wmMeta` |
| тик | ядро: `wml_set_tick_event(id)` + записи `WML_KIND_TICK` в кольце | номер задаёт хост один раз для всех | мод реагирует на кадр: `dtMs`/`tick` заполняет ядро (`tick-logic`) |
| самоподписка | сам мод: `Wm.registerEvent` + `Wm.subscribe` в `on load` | мод выбирает номер и тип | мод сам решает, на что реагировать, или хочет собственный номер без правки конфига (`self-subscribe`) |

Разница практическая: при конфигной привязке мод не знает, будет ли он подписан; при
самоподписке подписка — часть кода мода и снимается в `on unload`; тик — единственный путь,
где ядро само считает `dtMs` по `nanos`. Команда «мод спрашивает игру» (`wml_submit` →
ответ `wml_take_result`) — не событие, а обратное кольцо: она работает внутри обработчика
любого из трёх способов (`world-cmd`).

## Два способа держать состояние обработчика

Оба работают на текущем ядре, в примерах показаны оба:

- **ссылочное поле класса в событии** — `val state: TickWindow` в `.wmEvent`
  (`mod/`, `tick-logic/`): экземпляр события и его ссылочные поля создаёт ядро через
  `wm_new` пакета, поэтому `val`-инициализаторы настроены, а состояние живёт до `wm_unload`;
- **плоские счётчики в самом событии** — `atomic var blocked: u32` (`event-guard/`):
  компилятор требует `atomic` для изменяемых полей события (`var` — `WM2005`), атомарные
  операции определены только для скаляров u32/u64/i32/i64/f64;
- **состояние на весь мод** — класс `@fn` с методами `!mut` (`flagship/`): переменные пакета
  одни на мод, поэтому так живёт общее состояние двух разных обработчиков.
