<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# Документация WmLoader

WmLoader — автономный загрузчик модов Minecraft, который грузит моды, написанные на WrkMine,
как нативные библиотеки: без Fabric, Forge, NeoForge и Mixin. Мод компилируется в
`lib<Mod>.dylib` + `<Mod>.wmMeta` и подключается к игре нативным ядром.

| Документ | Кому |
|---|---|
| [quickstart.md](quickstart.md) | «есть репозиторий, хочу мод в игре»: клон → сборка → мод в журнале |
| [modding-guide.md](modding-guide.md) | автору мода: от установки до работающего мода в игре |
| [cookbook.md](cookbook.md) | десять готовых рецептов: блок, отмена атаки, тик-планировщик, снимок мира, мост, выгрузка |
| [api-reference.md](api-reference.md) | что мод видит на границе: события, тик, мост, C-API, формат меты |
| [troubleshooting.md](troubleshooting.md) | мод не загрузился / игра не стартует / блок пропал |
| [layout.md](layout.md) | карта репозитория: что где лежит и что можно менять |

Проверить готовый мод целиком — `bash tests/live/run.sh` (сервер без окна, `PASS`/`FAIL` по
каждому шагу): [modding-guide.md](modding-guide.md), раздел 12.

## Минимальный путь

С нуля, с настоящими командами и ожидаемым выводом — [quickstart.md](quickstart.md). Коротко:


```bash
# 1. проверить инструменты
wrkmine --version                      # WrkMine 1.1.4 (LLVM backend)
echo "$WRKMINE_STDLIB"                 # каталог stdlib этой установки

# 2. собрать мод из каталога с .wmMod
wrkmine build /path/my-mod --out /tmp/my-mod-out

# 3. положить артефакты в каталог модов загрузчика
mkdir -p <wmloader.home>/mods/my-mod
cp /tmp/my-mod-out/libMyMod.dylib /tmp/my-mod-out/MyMod.wmMeta <wmloader.home>/mods/my-mod/

# 4. запустить игру с агентом загрузчика (см. modding-guide.md, «Запуск игры»)
```

## Состояние на сегодня

Что уже работает и проверено:

* сборка мода `wrkmine build` и его загрузка ядром (`dlopen` → `wm_init` → `wm_unload`);
* `on load` / `on unload`, `mount` класса с состоянием;
* обработчик события `.wmEvent` с полем-нагрузкой из `.wmData`, приоритет `@prio`, `@cancel`;
* подписка из кода мода через мост `Wm.subscribe` (`org.wmloader.api`);
* состояние в экземпляре события: `atomic var` для счётчиков и ссылочные поля `val state: T`,
  которые создаёт ядро;
* тик игры целиком: `wml_set_tick_event` раздаёт записи `TICK` обработчику, загрузчик включает
  это ключом `tickEventId` (в живом прогоне — `событие тика привязано в ядре: 1`, мод получает
  `первое событие тика, tick=1`);
* изоляция падений: упавший мод выключается, игра и остальные моды живут, в кольцо уходит `FAULT`;
* `note()` из мода — в журнал, `[wmloader] …` — в `wmloader.log` рядом с конфигом;
* диагностика меты и хешей: `binary_hash`, `abi_hash`, усечение, старый контракт ABI.

Чего пока нет (подробности — в [api-reference.md](api-reference.md), раздел «Пока нет»):

* снимка мира из мода: `wml_query` есть в C-API, но в мосте `Wm` метода нет;
* доступа к миру и игроку из мода; блоки и предметы объявляются на стороне Java
  (`contentProviders`).

Правило поведения, которое задаёт всё остальное: мод живёт в игровом потоке, между
`wm_init` и `wm_unload`, и не должен блокировать этот поток.
