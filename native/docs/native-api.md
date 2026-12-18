# Нативное ядро WmLoader — C-API и внутреннее устройство (M1)

Заголовок: `native/include/wmloader/wml_api.h`. Сборка:

```bash
cmake -G Ninja -S WmLoader/native -B /tmp/wmloader-build
cmake --build /tmp/wmloader-build
# → libwmloader.dylib + wml_smoke
```

Внешних зависимостей нет. Компилятор WrkMine — внешний инструмент:

```bash
WRKMINE=/path/to/wrk mine            # путь к бинарю (или $WRKMINE)
WRKMINE_STDLIB=/path/to/WrkMine/stdlib
WRKMINE_STORE=/path/to/store         # если у мода есть зависимости
```

## Поток вызовов

```
Java (JDK 25, FFM)            нативное ядро                        мод (.dylib)
  wml_ring_create ──────────► блок 4096-выровненный, CTRL 256 B
  wml_publish(kind, payload) ► J2N ring ──► wml_pump ──► dlopen/wm_init, wml_call,
                                            wml_subscribe/dispatch
  wml_take_result / REPLY   ◄── N2J ring ──┘            wm_unload, dlclose
```

Ядро потоков не создаёт: `wml_pump` вызывается с игрового потока. `wml_publish`
и `wml_ring_stats` — единственные функции, которые можно звать с
`Linker.Option.critical`; `wml_pump` — нельзя (внутри код мода: аллокации,
мьютекс арены строк).

## Коды возврата

`0` — `WML_OK`; отрицательные: `WML_ERR_INVALID (-1)`, `WML_ERR_BACKPRESSURE (-2)`,
`WML_ERR_UNKNOWN_DESC (-3)`, `WML_ERR_MOD_NOT_LOADED (-4)`, `WML_ERR_TIMEOUT (-5)`,
`WML_ERR_UNSUPPORTED (-6)`, `WML_ERR_TOO_LARGE (-7)`, `WML_ERR_NO_RING (-8)`,
`WML_ERR_EXISTS (-9)`, `WML_ERR_SYMBOL (-10)`, `WML_ERR_IO (-11)`,
`WML_ERR_META (-12)`, `WML_ERR_ABI (-13)`, `WML_ERR_BUILD (-14)`,
`WML_ERR_DEPENDENCY (-15)`, `WML_ERR_STATE (-16)`, `WML_ERR_INTERNAL (-17)`.
Текст — `wml_last_error()` (на поток).

## Раскладка блока (`wml_ring_layout`, 14 значений int64)

| индекс | значение |
|---|---|
| 0 | `head_off` (J2N head, атомарный u64, absolute offset в блоке) |
| 1 | `tail_off` (J2N tail) |
| 2 | `capacity_j2n` (степень двойки) |
| 3 | `mask_j2n` = capacity-1 |
| 4 | `data_off_j2n` |
| 5 | `capacity_n2j` |
| 6 | `mask_n2j` |
| 7 | `data_off_n2j` |
| 8 | `reply_off` |
| 9 | `reply_slots` |
| 10 | `max_record` |
| 11 | `layout_version` (сейчас 1) |
| 12 | `desc_hash` (хеш таблицы дескрипторов команд) |
| 13 | `total_bytes` |

Жёсткие константы раскладки: база кратна 4096; `CTRL` — 256 B по смещению 0;
заголовок кольца — 192 B (`head` @+0x40, `tail` @+0x80 — разные cache line);
запись — заголовок 16 B `{u32 bytes; u32 kind_flags; u64 seq}` + payload,
`bytes` кратно 8; маркер переноса — запись с `kind == 0xFFFF`, поле `bytes`
содержит остаток до конца кольца, читатель перепрыгивает его.

## `wml_ring_stats` (8 значений)

`[refused_j2n, refused_bytes_j2n, refused_n2j, refused_bytes_n2j, depth_j2n,
depth_n2j, records_in_j2n, records_in_n2j]`.
`refused_*` — сколько раз producer получил `WML_ERR_BACKPRESSURE` (запись при
этом не потеряна, если вызывающий повторил; в счётчике «потерь» его читать нельзя).

## Виды записей

J2N: `0x0001 HELLO {u32 layoutVersion; u32 descHash; u64 generation}`,
`0x0002 CALL {u32 descId; u32 argc; i64 args[argc]}`,
`0x0003 EVENT {u32 eventId; u32 payloadBytes; payload}`,
`0x0004 TICK {u64 tick; u64 nanos}`,
`0x0005 LOG {i32 level; str text}`, `0x0006 SHUTDOWN`.
N2J: `0x0100 REPLY {u64 seq; i32 status; i32 aux; i64 value}`,
`0x0101 EVENT_RESULT {u32 eventId; u32 cancelled; i32 handled; i32 status}`,
`0x0102 LOG`, `0x0103 METRIC`, `0x0104 FAULT`.

Дескрипторы команд (`descId`, общий источник — `src/host/api.cpp`):
`1 wml.echo(a,b)`, `2 wml.mod_count()`, `3 wml.event_count()`, `4 wml.ring_depth_j2n()`.

Таблица ответов: слот 32 B `{u64 seq; i32 status; u32 aux; i64 value; u64 reserved}`
по смещению `reply_off`, индекс `seq & (reply_slots-1)`. Слот пишет натив,
читает и обнуляет Java. Копия ответа всегда идёт и в N2J как `REPLY` — Java
может пользоваться только кольцом.

## Хеши

- `wml_hash_file(path, "blake3")` — стандартный BLAKE3 (upstream, CC0).
- `wml_hash_file(path, "wrkmine")` — семантика хеша компилятора WrkMine
  (копия `third_party/wrkmine_blake3`, разрешена Богданом). Только она
  совпадает с `binary_hash`/`abi_hash` в `.wmMeta`: для входов > 2048 байт это
  **не** стандартный BLAKE3 (дефект WRKM-17, каждый узел дерева хешируется как
  один чанк).
- `wml_load_all` сверяет: `trailer == abi_hash`, `target` (архитектура+ОС),
  `binary_hash` (сначала стандартный BLAKE3, затем семантика компилятора — во
  втором случае пишет предупреждение).

## Формат `.wmMeta`

Принимаются WMTA/2 и WMTA/3 (ветвление по полю версии). Отличия WMTA/3:
`modName` в шапке (закрывает вывод имени мода из `lib<Mod>.dylib`), бит 0
`flags` = «агрегаты только указателем», у `event` появились `size/align/
instanceSize/fields`, `event.on` — с пакетом, `abi_hash` покрывает члены,
события и константы, трейлер проверяется.

## Контракт вызова

См. `src/abi/values.h`: агрегаты — только указателем (параметр `const T*`,
возврат — скрытый первый `T* out`, функция возвращает `void`), скаляры — в
регистрах по системному ABI, `str` — два слова (ptr, len), `self` идёт после
буфера результата. План вызова строится по тексту `signature` из `.wmMeta`.

Поддержано в M1 (всё остальное — `WML_ERR_UNSUPPORTED` с внятным текстом):
примитивы/enum, указатели (class/event/interface/List/Map/channel/ref/handle),
`str` как параметр, struct любого размера как параметр и как результат,
`f32/f64`. Не поддержано: возврат `str` (два регистра), `Result<T,E>` и `T?`
(тегированные), массивы/кортежи как параметры, значения-функции в регистрах.

## Моды: скан, кеш, сборка, загрузка

- Каталог мода — тот, внутри которого есть `.wmMod` (глубина любая);
  каталог без `.wmMod` считается контейнером набора (заходим на уровень).
- Готовый мод (артефакты в каталоге) грузится без сборки; исходники собираются
  `wrkmine build <dir> --out <cache>`.
- Кеш решения: `<cacheRoot>/<modId>/cache-<hash флагов>.wml`, ключи — отпечатки
  исходников (комментарии и хвостовые пробелы не значимы), версия компилятора
  (путь+размер+mtime+stdlib), флаги, наличие артефактов. Попадание — сборка не
  запускается.
- Порядок загрузки — топологический по `requires` внутри набора;
  `dlopen(RTLD_NOW|RTLD_LOCAL)` → `wm_init` (имя мода из WMTA/3, для WMTA/2 —
  из имени библиотеки) → выгрузка в обратном порядке: `wm_unload` → `dlclose`.
- Отказ одного мода не мешает остальным; причина — в `wml_mod_info.reason`.

## `wml_smoke`

```
wml_smoke hash <file>       # стандартный BLAKE3 и хеш семантики компилятора
wml_smoke meta <file>       # сводка .wmMeta через wml_meta_probe
wml_smoke layout            # раскладка кольца
wml_smoke ring <n>          # n записей через кольцо, проверка отказов/глубины
wml_smoke demo <mods_dir>   # сквозной сценарий M1
```
