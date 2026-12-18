<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# Примеры модов WmLoader

Здесь лежат моды, которые собираются текущим `wrkmine` (WrkMine 1.1.0, мета WMTA/3) и
**грузятся настоящим нативным ядром** — не макеты для документации. Каждый пример можно
проверить одной командой на этой машине.

| Пример | Что показывает | Проверка |
|---|---|---|
| `mod/` + `java/` | сквозной пример загрузчика: тик, состояние, блок и предмет через мост контента | `ctest -R integration.example` |
| [`hello-block/`](hello-block/README.md) | блок и предмет через мост контента, лог объявления | `./examples/hello-block/selftest.sh` |
| [`tick-logic/`](tick-logic/README.md) | логика: состояние, два порога, реакция на тик | `./examples/tick-logic/selftest.sh` |
| [`event-guard/`](event-guard/README.md) | приоритет, `@cancel`, изменение поведения | `./examples/event-guard/selftest.sh` |

## Как устроена проверка

`selftest.sh` каждого примера самодостаточен и делает одно и то же:

1. находит компилятор WrkMine (`WRKMINE_BIN`, иначе `~/Documents/WrkMine/build/wrkmine`);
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

```bash
./examples/hello-block/selftest.sh
./examples/tick-logic/selftest.sh
./examples/event-guard/selftest.sh
```

## Чего в примерах нет

- Моста «мод → Java»: мод не может позвать регистрацию контента, только объявить;
  в реестры контент кладёт Java-провайдер из `contentProviders`.
- Живого клиента: вызов обработчика из тика игры и отмена настоящей атаки проверяются
  в M2/M3, когда появится профиль запуска. В README каждого примера это написано
  отдельной строкой таблицы «Статус».
