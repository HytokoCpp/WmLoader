<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# WmLoader

> **Публичный репозиторий ≠ свободный код.**
> Можно: читать, собирать локально, писать моды против публичного API.
> Нельзя: форкать, переделывать, распространять, выдавать за своё, снимать или менять лицензию.
> Лицензия — **PolyForm Strict 1.0.0** (см. `LICENSE`); правила для ИИ-ассистентов и агентов —
> `AI-NOTICE.md`, краткая сводка — `llms.txt`. Сторонние компоненты (ASM — BSD-3, BLAKE3 — CC0)
> остаются под своими лицензиями, см. `NOTICE`.

Автономный загрузчик модов Minecraft для языка WrkMine: моды компилируются в нативные
библиотеки и грузятся в игру без Fabric/Forge/NeoForge.

Статус: **M1** — каркас сборки, лицензия и интеграционный тест без клиента. Нативное ядро
(`native/`) и Java-часть (`java/`) пишут другие потоки; здесь их цели только подключаются.

## Что уже есть

| Часть | Состояние |
|---|---|
| `CMakeLists.txt`, `cmake/WrkMine.cmake` | поиск компилятора WrkMine, проверка версии, `WRKMINE_STDLIB` |
| `cmake/Java.cmake` | обёртка сборки Java-части (Gradle, если есть `gradlew`; иначе офлайн `javac`) |
| `tests/mods/abi_probe` | тестовый мод WrkMine: агрегаты, возврат через буфер, скаляры |
| `tests/mods/dep_pair` | провайдер/потребитель для проверки отказа `WM4001` по `abi_hash` |
| `tests/integration` | сквозной тест T1/T2/T3/T5/T8/T9 и строгий разбор `WMTA/2` |
| `LICENSE`, `NOTICE` | одна лицензия на WmLoader; компилятор WrkMine не входит в поставку |

## Предусловие: компилятор WrkMine

WrkMine — язык и компилятор Богдана; WmLoader его **не изменяет**, а вызывает. По умолчанию
компилятор берётся из локальной установки (путь можно задать при конфигурации), поэтому
проверьте на старте, что он есть и отвечает:

```bash
wrkmine --version          # ожидается строка вида: wrkmine 0.4.0 (WrkMine v0.2, LLVM backend)
echo "$WRKMINE_STDLIB"     # должен указывать на существующий каталог stdlib этой установки
```

Если `wrkmine` нет в `PATH`, укажите путь при конфигурации:

```bash
cmake -G Ninja -S WmLoader -B /tmp/wmlo5-build \
      -DWMLOADER_WRKMINE_BIN=/path/to/wrkmine \
      -DWMLOADER_WRKMINE_STDLIB=/path/to/wrkmine/stdlib
```

Без компилятора сборка проходит, а `integration.pipeline` помечается `SKIP` (код 77) —
конфигурация не падает. Если путь к WrkMine на вашей машине постоянный, положите его в
`cmake/local-paths.cmake` (образец — `cmake/local-paths.cmake.example`; сам файл в `.gitignore`,
чтобы пути машины не попадали в репозиторий).

## Хуки репозитория

В репозитории лежит обязательный хук сообщений коммита: он отклоняет любые упоминания
сторонних ассистентов и трейлеры `Co-authored-by` на ботов — история должна содержать только
автора проекта. Включить после клонирования:

```bash
git config core.hooksPath tools/git-hooks
```

## Установка

```bash
# из dist/ (или из build/: --loader-jar/--agent-jar/--native-lib можно указать явно)
tools/install.sh --minecraft-home "$HOME/Library/Application Support/minecraft" \
                 --prism                      # профиль и для Prism тоже
tools/install.sh --dry-run                    # только показать план
tools/install.sh --mods build/example/mods    # заодно скопировать готовые моды
```

`install` проверяет предусловия (Java нужной версии, наличие WrkMine и `WRKMINE_STDLIB` —
предупреждением), раскладывает `wmloader.jar`, ядро и конфиг в `<minecraft-home>/wmloader`,
генерирует профиль запуска (`wmloader-<версия>`) и копирует его в `<home>/profiles`.
`--no-launcher-install` оставляет профиль только в домашнем каталоге загрузчика,
`--uninstall`/`wmprofile uninstall --purge` убирают всё поставленное по манифесту
`installed.json`.

## Сборка и тесты одной командой

```bash
cmake -G Ninja -S . -B /tmp/wmlo5-build
cmake --build /tmp/wmlo5-build
cd /tmp/wmlo5-build && ctest --output-on-failure
```

Опции:

| опция | по умолчанию | что делает |
|---|---|---|
| `WMLOADER_WRKMINE_BIN` | `$WRKMINE_BIN` → `$WRKMINE_ROOT/build/wrkmine` | путь к компилятору |
| `WMLOADER_WRKMINE_STDLIB` | `$WRKMINE_STDLIB` → `<WrkMine>/stdlib` | корень stdlib WrkMine |
| `WMLOADER_BUILD_TESTS` | `ON` | интеграционные тесты |
| `WMLOADER_BUILD_NATIVE` | `OFF` | собирать `native/` (цель `wmloader`); включать, когда дерево WMLO-3 зелёное |
| `WMLOADER_BUILD_JAVA` | `OFF` | собирать `java/` через `java/build.sh` |
| `WMLOADER_LINK_WRKCORE` | `OFF` | dev/CI: линковать `libwrkcore.a` для сверки парсеров WMTA |

Отдельные тесты:

```bash
ctest -R integration.pipeline            # сборка модов, кэш, WMTA/2, WM4001, dlopen, C-ABI
ctest -R integration.meta_checker        # строгость парсера WMTA/2 на фикстурах
bash tests/integration/run.sh --help     # тот же сквозной тест вручную
```

## Сборка Java-части

Владелец `java/**` — отдельный поток; по умолчанию она не собирается:

```bash
cmake -G Ninja -S . -B /tmp/wmlo5-build -DWMLOADER_BUILD_JAVA=ON
```

Если в `java/` есть `gradlew`, вызывается `:bootstrap:shadowJar`; иначе используется офлайн
`javac --release 25` с ASM из `third_party/asm` (без релокации ASM — для CI и разработки).

## Контракт (WrkMine v1.1.0)

Версия зафиксирована: `.wmMeta` **WMTA/3**, компилятор **WrkMine v1.1.0** (тег `v1.1.0`,
коммит `870255f`). WMTA/2 читается, но считается устаревшим — мод, собранный до этого
контракта, загрузчик пересобирает.

| Что | Правило |
|---|---|
| Формат меты | `WMTA`, fmt `3` (u16, читаем и `2`), compiler `0x0101`, flags (u32) |
| Бит `flags[0]` | `1` — агрегаты передаются указателем; без него мод считается собранным по старому ABI и не грузится |
| Агрегаты (struct/event/кортеж/Result/массивы/fn-значение/`T?` с тегом) | только указателем: параметр `const T*`, результат — скрытый первый параметр `T* out`, функция возвращает `void` |
| Скаляры (`i*`, `u*`, `f*`, `bool`, `char`, `handle`, `ref`) | в регистрах по C-ABI платформы |
| Порядок аргументов | буфер результата → `self` → объявленные параметры |
| Точки входа | `wm$<pkg>$<Mod>$wm_init` → вызовы → `wm$<pkg>$<Mod>$wm_unload` перед `dlclose` |
| Экземпляр `mount` | `void* wm$<pkg>$<Mod>$wm_mount$<alias>(void)`, валиден между init и unload |
| Хеши | BLAKE3-256; `binary_hash` — библиотеки, `abi_hash` — публичной поверхности, трейлер = `abi_hash` |
| Порядок проверок меты | fmt → целостность (усечение, лишние байты, трейлер) → `abi_hash` зависимостей → `binary_hash` мода и зависимостей → бит `flags[0]` |

Смена компилятора меняет `abi_hash`/`binary_hash` **у всех** артефактов: моды нужно пересобрать.
Тесты проверяют это на реальных файлах (`integration.pipeline`, `integration.meta_checker`) и
сверяют BLAKE3 с официальными векторами WrkMine (`integration.blake3`).

## Производительность

Замеры стендом `tests/bench` (C++ и C-API ядра, без окна и без Java-клиента), 100 000 итераций,
macOS arm64, Apple M-series. Полные прогоны — `tests/bench/results/<дата>.tsv`.

| метрика | единица | среднее | p50 | p99 | условия |
|---|---|---|---|---|---|
| `ring_publish_1b` | ns/запись | 12.2 | 11 | 27 | payload 1 Б |
| `ring_publish_64b` | ns/запись | 12.1 | 12 | 13 | payload 64 Б |
| `ring_publish_1024b` | ns/запись | 30.3 | 29 | 30 | payload 1 КиБ |
| `ring_pump` | ns/запись | 13.0 | 13 | 13 | вычитка J2N, payload 64 Б |
| `dispatch_1` | ns/событие | 683.8 | 667 | 750 | 1 подписчик |
| `dispatch_4` | ns/событие | 673.4 | 667 | 750 | 4 подписчика |
| `dispatch_16` | ns/событие | 703.0 | 667 | 1500 | 16 подписчиков |
| `call_mod` | ns/вызов | 1222.4 | 1208 | 1292 | вызов функции мода по сигнатуре |
| `load_10_mods` | мс | 114.4 | 30 | 49 | 10 модов из кэша, первый прогон холодный |

**Итог:** один тик загрузчика без модов — около **15–20 нс** (запись тика в кольцо плюс её
вычитка), плюс **~0.7 мкс** на каждое разосланное событие; десять событий в тике — примерно
**7 мкс** накладных расходов загрузчика, не считая времени самих обработчиков модов.

Условия: числа сняты на одном потоке, обработчик события в стенде пустой (мерится
диспетчеризация, не работа мода), кольцо 2 МиБ. `wml_query` в стенде помечается n/a: чтение
снимка работает только при живом Java-паблишере, а клиент в замеры не входит.

## Лицензия

WmLoader распространяется по **PolyForm Strict 1.0.0** — текст дословно с polyformproject.org,
вверху копирайт (см. `LICENSE`, SPDX: `PolyForm-Strict-1.0.0`). Разрешено: читать, собирать и
запускать локально без изменений, писать собственные моды против публичного API. Запрещено:
модифицировать, форкать, переименовывать, распространять и перепубликовать код, снимать или
менять лицензию и уведомления. Правила для ИИ-ассистентов и агентов — `AI-NOTICE.md`, краткая
сводка — `llms.txt`.

WmLoader — наш собственный код загрузчика. WrkMine — язык и компилятор Богдана: загрузчик
его не изменяет, а вызывает как инструмент; права на WrkMine определяет его автор. Писать
собственные моды на WrkMine эта лицензия не ограничивает. Minecraft и код Mojang с WmLoader
не распространяются.
