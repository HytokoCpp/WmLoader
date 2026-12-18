<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# WmExample — сквозной пример загрузчика

Мод-пример на WrkMine: обработчик тика, состояние с порогом и запись в лог, плюс блок и предмет,
которые объявляет Java-провайдер контента. Всё, что здесь лежит, — настоящий код, который
собирается текущим `wrkmine` и линкуется в `libWmExample.dylib`.

> Этот пример — тот, что проверяет `ctest -R integration.example`: он лежит в `examples/mod`
> и `examples/java`. Все пути ниже — от корня репозитория.

**Статус.** Мод собирается и **грузится настоящим ядром**: `wml_load_all` находит каталог мода,
сверяет `abi_hash`/`binary_hash`, делает `dlopen`, вызывает `wm_init` — в логе видно сообщение
самого мода «wmexample: загружен…», затем `wm_unload`. Это проверяется тестом
`integration.example` (собирает пример, кладёт в `mods/wmexample/`, грузит и выгружает ядром).
Что пока не проверено на живой игре: вызов обработчика из тика и появление блока/предмета
в мире — это M2/M3 (профиль запуска и мост контента).

## Что внутри

```
examples/mod/org/wmloader/examples/
  WmExample.wmMod        mod WmExample: on load activate / on unload deactivate
  TickEvent.wmData       полезная нагрузка тика (dt, tick) — структура, которую ядро копирует в мод
  ExampleTick.wmEvent    обработчик события on TickEvent @prio(0): счётчик тиков в atomic var,
                         порог 100, пишет в лог первый тик и каждый сотый
examples/java/net/wmloader/examples/
  ExampleContent.java    регистрация блока wmexample:glow_cube и предмета wmexample:glow_dust
examples/wmloader.json.example
```

Состояние обработчика живёт **внутри события** (`atomic var` в `.wmEvent`): экземпляр события
ядро создаёт один раз и держит до `wm_unload`, поэтому счётчик переживает вызовы. Ссылочное
поле события (`val state: ExampleState`) здесь сознательно не используется — см. врезку ниже.

Почему контент на стороне Java: объекты `Block`/`Item` создаются отражением, потому что
`java/**` не зависит от jar игры на этапе компиляции (иначе «новая версия = новый JSON-профиль»
превращается в «новая версия = пересборка загрузчика»). Логика мода — события и состояние —
живёт в WrkMine-моде.

## Собрать

Нужен установленный компилятор WrkMine (в репозиторий он не входит — см. `README.md` корня).

```bash
# из корня репозитория
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build examples/mod --out build/example
# → build/example/libWmExample.dylib, build/example/WmExample.wmMeta
```

Проверить, что получилось (ничего не запуская):

```bash
wrkmine meta --dump build/example/WmExample.wmMeta     # событие, обработчик, типы
nm -gU build/example/libWmExample.dylib | grep 'wm\$'  # экспорты мода
```

Проверено на машине: сборка проходит (`WrkMine 1.1.0`, WMTA/3), в мете — мод `WmExample`,
событие `ExampleTick` с `handler=wm$org.wmloader.examples$ExampleTick$handle`, структура
`TickEvent` (8 байт) и класс `ExampleState`. Обработчик проверен вызовом: 101 тик через
кольцо → в логе «wmexample: первый тик, dt=0.05» и «wmexample: 100 тиков, dt=0.05»,
поле `state` создано ядром однажды и прожило все вызовы.

> **Кто создаёт экземпляр события.** Ядро — через `wm_new` пакета, по раскладке из
> `.wmMeta`; тем же путём оно создаёт и ссылочное поле `state`, поэтому `val heartbeat`
> уже настроен, а счётчик живёт до `wm_unload`. В журнале ядра это видно строкой
> «поле `state` (ExampleState) экземпляра `…/ExampleTick` создано ядром»
> (`docs/api-reference.md`, §1 и §5).
>
> **Привязка — без алиаса.** `wml_bind_event2(id, fqn, NULL)`: экземпляр события и его
> ссылочные поля создаёт ядро через `wm_new`. (Ядро умеет и путь с алиасом `mount` — тогда
> экземпляр приходит из мода, — но примеру это не нужно: событие не монтируется.)
>
> `mount ... as state` — **другой** экземпляр `ExampleState`, состояние самого мода: его
> создаёт `wm_init`, и `activate()` вызывает на нём `state.reset()`. Второй способ держать
> состояние обработчика — плоские счётчики `atomic var` прямо в событии
> (`examples/event-guard`); `var` в событии компилятор не разрешает (`WM2005`).

## Положить в загрузчик

```bash
mkdir -p <игра>/wmloader/mods
cp build/example/libWmExample.dylib build/example/WmExample.wmMeta <игра>/wmloader/mods/
```

Мод подхватывается сканом `modsDir` (по умолчанию `mods` рядом с `wmloader.home`): для
исходников — сборка через `wrkmine build`, для готовых `.dylib` + `.wmMeta` — только проверка
`abi_hash`/`binary_hash` и `dlopen`.

Контент включается в конфиге загрузчика (`wmloader.json` рядом с `wmloader.home`):

```json
{
  "profile": "minecraft-26.3",
  "modsDir": "mods",
  "contentProviders": ["net.wmloader.examples.ExampleContent"]
}
```

Файл `ExampleContent.java` компилируется против нашего jar:

```bash
ASM_DIR=$PWD/third_party/asm bash java/build.sh
javac --release 25 -cp java/out/main -d build/example-classes examples/java/net/wmloader/examples/ExampleContent.java
```

## Поставить профиль запуска

Профиль (стандартный лаунчер и Prism) — задача `tools/wmprofile` (M2). Когда он готов:

```bash
wmprofile generate --version 26.3 --loader-jar java/wmloader.jar --out build/profile --target both
wmprofile check build/profile/versions/wmloader-26.3/wmloader-26.3.json --strict
```

## Что проверено, а что нет

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` | проверено на этой машине |
| `.wmMeta` с событием и обработчиком | проверено (`wrkmine meta --dump`) |
| `dlopen` + `wm_init`/`wm_unload` | проверено: `ctest -R integration.example` → «пример загружен и выгружен: 1 мод(ов)» |
| вызов `ExampleTick$handle` из тика игры | после M2 (нужен профиль и живой клиент) |
| появление `wmexample:glow_cube` / `glow_dust` в мире | после M2 (мост контента) |
