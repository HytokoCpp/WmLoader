# WmLoader

Автономный загрузчик модов Minecraft для языка **WrkMine**: моды компилируются в нативные
библиотеки и загружаются в игру без Fabric/Forge/NeoForge.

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
конфигурация не падает.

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

## Лицензия

WmLoader распространяется по собственной лицензии с запретом форков — см. `LICENSE`
(SPDX: `LicenseRef-WmLoader-1.0`). Коротко: читать, собирать и править под себя — можно;
публиковать форки и производные загрузчики — нельзя; выдавать производное за официальный
WmLoader — нельзя.

WmLoader — наш собственный код загрузчика. WrkMine — язык и компилятор Богдана: загрузчик
его не изменяет, а вызывает как инструмент; права на WrkMine определяет его автор. Писать
собственные моды на WrkMine эта лицензия не ограничивает. Minecraft и код Mojang с WmLoader
не распространяются.
