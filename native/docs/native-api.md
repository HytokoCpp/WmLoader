<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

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

Хеши в самом блоке: `CTRL+0x08` — `descHash`, `CTRL+0x48` — хеш схемы снимка
(`wml_snapshot_schema()`). Они пишутся в блок при создании кольца и повторно при
`wml_ring_create` (сеттеры пишут и в память блока); Java сверяет оба слова строго.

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
- Начиная с WrkMine **v1.1.0 (коммит 870255f)** компилятор считает BLAKE3 по
  официальным векторам, поэтому `binary_hash`/`abi_hash` сверяются **стандартной**
  реализацией (`third_party/blake3`, upstream CC0). Обе вендоренные реализации
  проверяются тестом `wml_smoke vectors <vectors.txt>`: 10 длин (0 … 1 МиБ),
  результат совпадает с эталоном у обеих.
- `wml_hash_file(path, "wrkmine")` остаётся для диагностики: это вторая
  реализация (копия `src/blake3.*` коммита 870255f, разрешена Богданом). Для
  артефактов, собранных **до** v1.1.0, ни один из двух вариантов не сойдётся —
  такие моды надо пересобирать (сообщение об этом выдаёт `wml_load_all`).
- `wml_load_all` сверяет: `trailer == abi_hash`, `target` (архитектура+ОС),
  бит 0 `flags` (агрегаты указателем), `binary_hash`.

## Формат `.wmMeta`

Принимаются WMTA/2 и WMTA/3 (ветвление по полю версии). Отличия WMTA/3:
`modName` в шапке (закрывает вывод имени мода из `lib<Mod>.dylib`), бит 0
`flags` = «агрегаты только указателем», у `event` появились `size/align/
instanceSize/fields`, `event.on` — с пакетом, `abi_hash` покрывает члены,
события и константы, трейлер проверяется.

## Возвраты значений (`wml_call` / `wml_call2`)

| тип результата | как приходит | как читать |
|---|---|---|
| `i*/u*/bool/char`, `enum`, `f32` | регистр | `wml_call(…, out_value)` (для `f32` — младшие 32 бита) |
| `f64` | FP-регистр | `out_value` = биты double |
| указатель (`class/event/interface/List/Map/channel/ref/handle`, `T?` указательного) | регистр | `wml_call` |
| `str` | **два регистра** `{ptr, len}` | `wml_call2(…, words, 2, …)` |
| любой агрегат (`struct`, `Result`, тегированный `T?`, кортеж, массив) | скрытый первый буфер | `wml_call(…, out_buffer, out_capacity)` |

Раскладку агрегата даёт `wml_layout_of(mod_index, "Result<i32, Fault>", &layout)`:
`size/align/tag_offset/ok_offset/fail_offset` + признаки `is_pointer/is_tagged/is_aggregate`.
`Fault` (встроенный) — 24 байта: `code` u32@0, `text` str@8.

## Команды мод ↔ JVM

Единственный источник правды — `api/commands.tsv` (`id, имя, argc, аргументы, ответ`).
Из него генерируются `generated/include/wmloader/commands.gen.h` (C++) и
`generated/java/WmlCommands.java`:

```bash
python3 tools/gen_commands.py            # перегенерировать
python3 tools/gen_commands.py --check    # код 1, если generated/ устарел (для CI)
```

Хеш текста таблицы (`commands::kSourceDigest`) кладётся в `CTRL+0x0C` как
`descHash`; Java сверяет его на старте (`wml_ring_layout`, индекс 12) и
отказывается работать при расхождении. Текущие команды: `wml.echo(a,b)`,
`wml.snapshot_get(key)`, `wml.snapshot_tick()`, `wml.mod_count()`,
`wml.event_count()`, `wml.generation()`.

Ответ приходит двумя путями сразу: слот таблицы ответов (`wml_take_result`) и
запись `REPLY` в обратном кольце (`wml_poll`) — Java может пользоваться любым.

## Снимок мира

Мир модам отдаётся снимком: синхронных вызовов «нативно → Java» нет.

```c
wml_snapshot_begin();                 // начать кадр (пишем в неактивный слот)
wml_snapshot_set_i64(key, value);     // ключи 0..1023
wml_snapshot_set_f64(key, value);
wml_snapshot_commit(tick);            // атомарная публикация, epoch++
int64_t value; wml_query(key, &value); // чтение активного кадра
```

Запись — асинхронная (`wml_submit` + команда), чтение — из кеша снимка. Мод не
может увидеть «половину» кадра: `commit` публикует слот одной операцией с
release-семантикой, `wml_query`/`wml_query_f64` читают с acquire.

### Поля первого кадра (`api/snapshot.tsv`)

Единственный источник правды; из него генерируются
`generated/include/wmloader/snapshot.gen.h` (`wml::snapshot::kTick` и т. д.) и
`generated/java/WmlSnapshot.java`. Хеш таблицы — `wml_snapshot_schema()`, он же
лежит в `CTRL+0x48`; Java сверяет его со своей константой `SOURCE_DIGEST`.

| тип | ключи |
|---|---|
| i64 | 1 `tick`, 2 `game_time`, 3 `day_time`, 4 `day_count`, 5 `dimension`, 6 `dedicated`, 7 `paused`, 8 `player_present`, 27 `food`, 28 `xp_level`, 29 `on_ground`, 30 `selected_slot`, 40 `player_count`, 41 `entity_count`, 43 `moon_phase` |
| f64 | 20 `px`, 21 `py`, 22 `pz`, 23 `yaw`, 24 `pitch`, 25 `health`, 26 `max_health`, 42 `rain_level` |

Правила: `player_present = 0` (dedicated-сервер, нет локального игрока) — поля
игрока нули, мод обязан это учитывать; кадр публикуется раз в тик, `tick`
кадра — из записи `WML_KIND_TICK`.

## События

Контракт 1.0 — регистрация из ядра по `.wmMeta`:

```
wml_bind_event2(event_id, "org.wmloader.api/GameEvent", "guard")
```

* `event_fqn` — тип значения события (поле `on` в `.wmMeta`); ядро находит все
  `event`-объявления модов с таким `on`, берёт `handler`, `prio` и `@cancel`;
* экземпляр обработчика: если передан `self_alias` и мод экспортирует
  `wm$<pkg>$<Mod>$wm_mount$<alias>` — берётся он (сохраняется состояние из
  `on load`), иначе создаётся `wm_new` по `instanceSize`;
* запись `EVENT` в кольце: `u32 eventId, u32 payloadBytes, payload`; ядро создаёт
  экземпляр типа события, копирует payload, обходит обработчики по убыванию
  `prio`, после каждого читает поле `cancelled` (если `@cancel`) и при ненулевом
  значении прерывает цепочку;
* результат — запись `EVENT_RESULT {u32 eventId, u32 cancelled, i32 handled, i32 status}`
  в N2J, читается через `wml_poll`.

**Правило ответов на команды (однозначно):** `takeStatus(seq)` — *проверка без
забора*: `0` — ответ есть, `-16` (`WML_ERR_STATE`) — ответа ещё нет; можно звать
сколько угодно раз. `takeResult(seq)` — *единственный* вызов, который забирает
значение и обнуляет слот; после него `takeStatus` даёт `-16`, а `takeResult` — `0`.
Поэтому «ответ есть, значение 0» отличается от «ответа нет» по статусу, и порядок
«проверить статус → забрать значение» работает.

Мост для мода — пакет `api/org.wmloader.api` (`Wm.wmLink`), работает с WrkMine
1.1.2+: `subscribe`, `unsubscribe`, `registerEvent`, `setTickEvent`, `submit`,
`takeResult`, `takeStatus`, `query`, `queryF64`, `unload`, `log`. Подписаться
можно только обработчиком с сигнатурой `(GameEvent) -> void`.

**Свой тип события.** Для мода с собственным payload-типом штатный `Wm.subscribe`
не подходит (тип обработчика другой). Решение без языковых доработок — тот же
C-символ моста, но объявленный в `.wmLink` самого мода:

```bash
tools/wm-link.sh --event com.wml.local/LocalPayload \
                 --out <каталог мода>/com/wml/local/ --loader /path/to/libwmloader.dylib
```

Генерируется `<Тип>.wmLink` (имя файла обязано совпадать с типом объявления) с
`native WmLocal from "<ядро>"` и нужной сигнатурой обработчика; дальше мод зовёт
`WmLocal.registerEvent`, `WmLocal.subscribe`, `WmLocal.query`, `WmLocal.submit` и
т. д. Проверено фикстурой `tests/fixtures/localbridge` (`wml_smoke localbridge`):
мод со своим типом `LocalPayload` подписался, прочитал снимок (`tick=555`) и
отправил команду из обработчика. Когда в `Wm` появится обобщённый `subscribe`,
сгенерированный блок меняется на `use org.wmloader.api -> Wm`.

## Зависимости

`wml_load_all` до загрузки модов:

1. собирает `resolvedRequires` всех модов;
2. ищет пакет в `<store>/<pkg>/<version>/` — сначала `pinned` версию из меты,
   затем максимальную, удовлетворяющую диапазону (семантика WrkMine: `any`,
   `pinned X`, `A..B`, иначе caret);
3. сверяет `abi_hash` (мемкmp), `trailer`, платформу, `binary_hash`, набор
   символов из `resolvedRequires` (имя + подпись);
4. грузит библиотеку зависимости через `dlopen` **до** потребителя и вызывает её
   `wm_init`, если пакет не входит в набор модов.

Результат — `wml_dep_count()` / `wml_dep_get(i, &info)` (поля: `ok`, `pinned`,
`library_loaded`, `abi_hash`, `actual_abi_hash`, `reason`). Конфликт версий
(один пакет, разные `abi_hash`) пишется в журнал как ошибка.

## Производительность `wml_call`

Разбор вызова кешируется: моно-кеш на один символ (thread_local) → общий кеш по
`symbol|signature` → разбор. Замер на реальном моде (`wm$…$wide`, 200 000
вызовов): **0.40 мкс/вызов** (было 1.2 мкс до кеша). Слоты вызова — на стеке,
план не копируется, ссылочные поля экземпляра дозаполняются только при создании.

## Тик

`wml_set_tick_event(event_id)` назначает событие, которому раздаются записи
`WML_KIND_TICK {u64 tick; u64 nanos}`: ядро создаёт экземпляр payload-типа,
заполняет поля **по именам** (`tick`, `dtMs` — из разницы `nanos`,
`nanos`), обходит обработчики по `prio` и отправляет `EVENT_RESULT` на каждый
тик. `event_id = 0` отключает раздачу. Если тик назначен, а тип его значения не
зарегистрирован (`wml_bind_event`), ядро пишет предупреждение в журнал и на
каждый тик отправляет `EVENT_RESULT` со `status = WML_ERR_UNKNOWN_DESC` — молчания
нет. Из примера `examples/tick-logic`: 13
тиков → 13 вызовов обработчика, окно 1000 мс закрылось один раз.

## Изоляция падений

`src/fault/guard.{h,cpp}`: `SIGSEGV/SIGBUS/SIGFPE/SIGILL/SIGTRAP/SIGABRT`
перехватываются и превращаются в `siglongjmp` назад в точку вызова. Оборачиваются
`wm_init`, `wm_unload`, конструкторы экземпляров (`wm_new`), обработчики событий
и `wml_call`. При падении:

1. мод помечается выключенным (`status = failed`, `disabled = true`),
2. снимаются его подписки,
3. в обратное кольцо уходит `FAULT {i32 code; str modId; str message}`
   (коды: 1 signal, 3 init, 4 unload, 5 handler, 6 call),
4. остальные моды продолжают работать, вызовы в упавший мод не повторяются.

**Переполнение стека из мода (WrkMine 1.1.3+):** рекурсия без хвостовой позиции
(`return Deep().dive(n + 1) + 1`) больше не сворачивается в цикл — в дизассемблере
`bl`, а не `b`, — поэтому мод действительно переполняет стек и получает SIGSEGV.
Сторож ловит его на сигнальном стеке: мод выключается, в кольцо уходит `FAULT`
(код 3), игра живёт. Проверено фикстурой `tests/fixtures/stackmod` (глубина
1 000 000 в `on load`): `wm_init упал: SIGSEGV`, `status=failed`, процесс жив.
До 1.1.3 та же рекурсия сворачивалась в цикл (мод «висел»), механизм проверялся
нативной рекурсией `wml_smoke stackguard`.

Важно: `sigsetjmp` раскрывается **в кадре вызывающего** (макрос
`WML_GUARD_ENTER`), иначе сохранённый контекст оказывается в мёртвом кадре и
восстановление разрушает стек; для переполнения стека ставится отдельный
сигнальный стек (`sigaltstack`). Проверка: `wml_smoke guard` — мод падает в
`on load` и в обработчике, второй мод отвечает, процесс жив, оба FAULT в кольце.

## Перезагрузка и generation

`wml_unload_mod("id")` — выгрузка одного мода: `wm_unload` → снятие его
подписок → `dlclose`. Если вызов пришёл **из кода мода** (внутри обработчика или
`wm_init`), выгрузка откладывается до конца текущего `wml_pump` — `dlclose`
исполняемой библиотеки иначе уронил бы процесс. Из обычного кода выполняется
сразу. Отказ `WML_ERR_DEPENDENCY`, если от мода зависят загруженные.

`wml_reload_mod("id")` — `wm_unload` → снятие подписок этого мода → `dlclose` →
(пересборка, если мод из исходников) → `dlopen` → `wm_init`, затем
`generation++` (значение в `CTRL+0x30`, читается `wml_generation()`).
Отказ `WML_ERR_DEPENDENCY`, если от мода зависят другие загруженные моды —
перезагружать нужно набор целиком. `wml_unload_all` выгружает всё в обратном
порядке и снимает подписки.

## Предупреждения компилятора

`WM4002` («`requires` не разрешён») — **предупреждение**, а не отказ: сборка
проходит, мод загружается. Ядро пишет в журнал, что пакет не найден в store и что
обращение к его членам приведёт к `SIGABRT` в `wm_init` (компилятор ставит
заглушку). Если пакет есть, но собран старым компилятором (в `.wmMeta` нет
native-маркеров), ядро при неудачном dlsym говорит прямо: «пакет собран старым
компилятором — пересоберите WrkMine 1.1.2 или новее».

## Порядок проверок при загрузке (контракт WrkMine 1.1.0)

`fmt` (2, 3 или 4) → **неизвестные биты `flags`** (допустимы 0 — агрегаты
указателем, 1 — native-хвост в `funcs`, 8..15 — id алгоритма хеша; любой другой
бит → отказ «неизвестный бит N в flags…, схема загрузчика: биты 0, 1 и 8..15») →
целостность (усечение, лишние байты, `trailer == abi_hash`) →
платформа → бит 0 `flags` = «агрегаты указателем» (для WMTA/3 обязателен, иначе
отказ «мод собран со старым контрактом вызова») → зависимости (`abi_hash`,
символы, `binary_hash`) → `binary_hash` самого мода → `dlopen`.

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
- Пустой каталог `mods/` — штатная ситуация: `wml_load_all` возвращает `WML_OK`,
  `wml_mod_count() == 0`, в журнал идёт «модов не найдено, продолжаю без них».
  Несуществующий путь — тоже `WML_OK` с предупреждением («каталог модов … не
  существует»), чтобы игра запускалась без модов.

## `wml_smoke`

```
wml_smoke hash <file>                       # стандартный BLAKE3 + хеш компилятора
wml_smoke meta <file.wmMeta>                # сводка .wmMeta
wml_smoke meta-neg <file.wmMeta>            # усечение/лишние байты/трейлер/fmt
wml_smoke abi-neg <meta> <lib>              # мод без бита «агрегаты указателем»
wml_smoke layout                            # раскладка кольца
wml_smoke ring <n>                          # n записей через кольцо
wml_smoke demo <mods_dir>                   # M1: probe-мод, sumSmall, кольцо
wml_smoke m2 <fixtures_dir>                 # str / Result / T? / f64 на retmod
wml_smoke deps <mods_dir>                   # резолв зависимости из store
wml_smoke deps-neg <mods_dir>               # битая зависимость → отказ
wml_smoke events <mods_dir>                 # подписка → событие → EVENT_RESULT
wml_smoke reload <mods_dir>                 # частичная перезагрузка + generation
wml_smoke tick <mods_dir>                   # TICK из кольца → обработчик мода
wml_smoke guard <mods_dir>                  # изоляция падений (2 падающих мода)
wml_smoke commands [<mods_dir>]             # descHash, снимок, ответы по слоту и кольцу
wml_smoke snapshot                          # полный кадр снимка: 23 поля и чтение
wml_smoke localbridge <mods_dir>             # мод со своим типом события через сгенерированный .wmLink
```

Тестовые моды и наполнение store: `tests/fixtures/rebuild.sh` (нужен путь к
`libwmloader.dylib`, чтобы подставить его в `.wmLink` пакета API).
