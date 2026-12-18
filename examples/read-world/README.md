<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# read-world — мод читает снимок мира

Мод на каждом тике читает кадр мира (`wml_query` / `wml_query_f64` по ключам из
`WmlSnapshot`) и пишет в лог: «игрок в (x, y, z), время N». Если в кадре нет локального
игрока (`player_present == 0`), мод так и говорит и ничего не выдумывает.

Снимок мира — единственный способ для мода узнать состояние игры без обращения к объектам
Minecraft: Java-сторона раз в тик заполняет кадр и публикует его одной атомарной операцией
(`wml_snapshot_commit`). Мод всегда видит кадр целиком — либо старый, либо новый, «рваных»
значений не бывает.

## Что внутри

```
mod/org/wmloader/examples/readworld/
  ReadWorld.wmMod      mod ReadWorld: on load / on unload
  Wm.wmLink            мост: query (wml_query), queryF64 (wml_query_f64)
  I64Box.wmClass       приёмник целого поля: первый байт = int64_t*
  F64Box.wmClass       приёмник вещественного поля: первый байт = double*
  Keys.wmClass         ключи снимка (player_present=8, day_time=3, px=20, py=21, pz=22)
  TickPayload.wmData   нагрузка тика
  WorldRead.wmEvent    event WorldRead on TickPayload @prio(0)
```

Мост объявлен в пакете мода: `wml_query`/`wml_query_f64` в пакете `org.wmloader.api` пока нет.

Ключи и типы — из `api/snapshot.tsv` ядра (оттуда же генерируются `WmlSnapshot.java` и
`snapshot.gen.h`). Позиция игрока там `f64`, время суток — `i64`, поэтому нужны обе функции:
`wml_query` и `wml_query_f64`.

Приёмник один (`pos: F64Box`), а не три: ядро создаёт **свой объект на каждое поле** события
(это проверяет пример `multi-field`), так что три `F64Box` тоже работали бы — здесь просто не
плодим объекты. Значения забираем в локальные переменные сразу после чтения (`val x = pos.value`),
потому что следующий `queryF64` перепишет приёмник.

## Собрать

```bash
sed "s|@WMLOADER_LIB@|$PWD/build/native/libwmloader.dylib|g" \
    examples/read-world/mod/org/wmloader/examples/readworld/Wm.wmLink > /tmp/Wm.wmLink
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build <копия mod> --out /tmp/read-world
# → /tmp/read-world/libReadWorld.dylib, /tmp/read-world/ReadWorld.wmMeta
```

## Проверить

```bash
./examples/read-world/selftest.sh
```

Хост публикует кадры ровно так, как это будет делать Java-сторона (`wml_snapshot_begin` →
`wml_snapshot_set_i64/f64` → `wml_snapshot_commit`), привязывает тип `TickPayload` к событию
1600 и включает раздачу тика. Кадры: игрок в (128.5, 64, −300.25) в 6000 тиков суток, затем
(129.75, 64, −299.5) в 6020, затем кадр без игрока.

## Что видно в логе

```
read-world: готов, читаю снимок мира в тике
кадр 1 опубликован (tick снимка 1)
read-world: тик 1, игрок в (128.5, 64, -300.25), время 6000, чтение #1
кадр 2 опубликован (tick снимка 2)
read-world: тик 2, игрок в (129.75, 64, -299.5), время 6020, чтение #2
кадр 3 опубликован (tick снимка 3)
read-world: тик 3, локального игрока в кадре нет
read-world: выгружен
```

## Статус

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` (WrkMine 1.1.4 из тега, WMTA/3) | проверено `selftest.sh` |
| чтение `player_present`, `day_time`, `px/py/pz` из опубликованного кадра | проверено: значения совпадают с кадром |
| кадр без игрока | проверено: «локального игрока в кадре нет» |
| чтение живого кадра в клиенте | **не проверено**: кадр пока публикует только тест; заработает, когда Java-сторона начнёт собирать снимок в тике (M2/M3). Адреса чтения при этом не меняются |
