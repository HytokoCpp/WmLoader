<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# Документация WmLoader

WmLoader — автономный загрузчик модов Minecraft, который грузит моды, написанные на WrkMine,
как нативные библиотеки: без Fabric, Forge, NeoForge и Mixin. Мод компилируется в
`lib<Mod>.dylib` + `<Mod>.wmMeta` и подключается к игре нативным ядром.

| Документ | Кому |
|---|---|
| [modding-guide.md](modding-guide.md) | автору мода: от установки до работающего мода в игре |
| [api-reference.md](api-reference.md) | что мод видит на границе: события, поля, приоритеты, ограничения |
| [troubleshooting.md](troubleshooting.md) | мод не загрузился / игра не стартует / блок пропал |

## Минимальный путь

```bash
# 1. проверить инструменты
wrkmine --version                      # WrkMine 1.1.1 (LLVM backend)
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
* обработчик события `.wmEvent` с полем-нагрузкой из `.wmData`, приоритет `@prio`;
* состояние в экземпляре события: `atomic var` для счётчиков и ссылочные поля `val state: T`,
  которые создаёт ядро;
* тик игры в нативном ядре: `wml_set_tick_event` раздаёт записи `TICK` обработчику
  (`wml_smoke tick` — 6/6);
* изоляция падений: упавший мод выключается, игра и остальные моды живут, в кольцо уходит `FAULT`;
* `note()` из мода — в журнал, `[wmloader] …` — в `wmloader.log` рядом с конфигом;
* диагностика меты и хешей: `binary_hash`, `abi_hash`, усечение, старый контракт ABI.

Чего пока нет (подробности — в [api-reference.md](api-reference.md), раздел «Пока нет»):

* включения тика на стороне Java: ядро раздаёт `TICK`, но загрузчик не передаёт ему номер
  тик-события — в журнале `WARNING: в ядре нет wml_set_tick_event — тик до модов не дойдёт`;
* вызова моста `Wm` (`org.wmloader.api`) из мода, а значит и снимка мира (`wml_query`);
* доступа к миру и игроку из мода; блоки и предметы объявляются на стороне Java
  (`contentProviders`).

Правило поведения, которое задаёт всё остальное: мод живёт в игровом потоке, между
`wm_init` и `wm_unload`, и не должен блокировать этот поток.
