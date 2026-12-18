<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# self-unload — мод сам просит ядро выгрузить его

**Закрывает дефект:** мод, решив, что дальше работать незачем, не мог уйти сам — прямой
`wml_unload_all` из обработчика это `dlclose` исполняемой библиотеки, то есть падение.
Теперь `wml_unload_mod(id)` из кода мода откладывается до границы `wml_pump` и исполняется
там, где стек мода уже не активен.

Мод подписан на тик и на третьем тике просит выгрузку: `Wm.unload("self-unload")`. Ядро
логирует «выгрузка мода … отложена до конца пампа», после пампа зовёт `wm_unload`, делает
`dlclose` — мод исчезает, процесс жив, сосед продолжает тикать.

## Что внутри

```
mod/org/wmloader/examples/selfunload/
  SelfUnload.wmMod    mod SelfUnload: on load start / on unload stop, подписка на тик
  Wm.wmLink           мост: registerEvent, subscribe, unload (wml_unload_mod), log
  TickPayload.wmData  нагрузка тика
  GuardedTick.wmEvent event GuardedTick on TickPayload @prio(0) — условие «пора уходить»
neighbour/org/wmloader/examples/watchman/
  Watchman.wmMod, WatchmanTick.wmEvent, WatchmanPayload.wmData   сосед, который продолжает тикать
```

Мост объявлен в пакете мода: `wml_unload_mod` в пакете `org.wmloader.api` пока нет.

`id` мода в `Wm.unload` — **имя его каталога в `mods/`** (в selftest это `self-unload`):
ядро ищет мод по `id`, а не по имени из `.wmMeta`.

## Собрать

```bash
sed "s|@WMLOADER_LIB@|$PWD/build/native/libwmloader.dylib|g" \
    examples/self-unload/mod/org/wmloader/examples/selfunload/Wm.wmLink > /tmp/Wm.wmLink
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build <копия mod> --out /tmp/self-unload
```

## Проверить

```bash
./examples/self-unload/selftest.sh
```

Selftest грузит два мода (`self-unload` и `watchman`), отдаёт пять тиков мода-самоубийцы и два
события соседу, а после всех записей пробует символ выгруженного мода
(`wml_call` по `wm$…$GuardedTick$handle`).

## Что видно в логе

```
self-unload: старт, подписываюсь на тик
self-unload: тик 1, всего 1
self-unload: тик 2, всего 2
self-unload: тик 3, всего 3
self-unload: условие выполнено, прошу выгрузку
[wmloader] inf: выгрузка мода self-unload отложена до конца пампа
self-unload: просьба принята, код 0
self-unload: выгружен ядром
[wmloader] inf: мод self-unload выгружен
watchman: тик 2, всего 2
проба символа wm$…$GuardedTick$handle: rc=-10 (dlsym не нашёл …)
```

`selftest.sh` проверяет: просьба была, ядро её отложило, `wm_unload` и `dlclose` прошли, до
выгрузки тики обработаны (`handled=1` ×3), после — мимо (`handled=0` ×2), символ мода не
резолвится (`rc=-10`), сосед тикает, хост дошёл до конца без падений.

## Статус

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` (WrkMine 1.1.4 из тега, WMTA/3) | проверено `selftest.sh` |
| `wml_unload_mod` из обработчика откладывается до конца `wml_pump` | проверено: строка ядра «выгрузка … отложена» |
| мод реально выгружен: `wm_unload` + `dlclose` | проверено: строка «мод self-unload выгружен», символ не резолвится |
| сосед продолжает работать | проверено: `watchman: тик 2, всего 2` |
| процесс не падает | проверено: хост дошёл до конца |
| то же в живом клиенте | не требует клиента: это поведение ядра, а не игры |
