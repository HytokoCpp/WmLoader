<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# hello-block — блок и предмет через мост контента

Мод объявляет блок `wmhello:glow_cube` и предмет `wmhello:glow_dust` и пишет в лог
ядра, что именно объявлено и кто это регистрирует. Объекты `Block`/`Item` создаются
на стороне Java (отражение по классам игры) — мост контента живёт в
`net.wmloader.registry.RegistryBridge`, мод называет его в логе.

## Что внутри

```
mod/org/wmloader/examples/helloblock/
  HelloBlock.wmMod        mod HelloBlock: on load declare / on unload withdraw
  HelloContent.wmClass    объявленный контент как данные: blockId, itemId, провайдер
java/net/wmloader/examples/helloblock/
  HelloBlockContent.java  Java-провайдер: регистрирует блок и предмет в реестрах
selftest.sh               собирает мод, грузит ядром, компилирует Java-провайдер
```

Идентификаторы продублированы в двух местах намеренно: строки мода живут в его арене, а
дескриптора «зарегистрируй контент» в таблице команд нет — Java-половина включается конфигом
`contentProviders`, а не вызовом из мода (команды `wml_submit` есть, но это не регистрация).

## Собрать

```bash
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build examples/hello-block/mod --out /tmp/hello-block
# → /tmp/hello-block/libHelloBlock.dylib, /tmp/hello-block/HelloBlock.wmMeta
```

Java-провайдер компилируется против нашего jar (не против jar игры):

```bash
ASM_DIR=$PWD/third_party/asm bash java/build.sh
javac --release 25 -cp java/out/main -d /tmp/hello-block-classes \
      examples/hello-block/java/net/wmloader/examples/helloblock/HelloBlockContent.java
```

## Проверить

```bash
./examples/hello-block/selftest.sh
```

Скрипт собирает мод текущим `wrkmine`, собирает нативное ядро (если его ещё нет в
`$TMPDIR/wmlo-examples-core`), кладёт `.dylib`/`.wmMeta` в тестовый `mods/`, грузит
настоящим `wml_load_all`, проверяет лог и выгружает через `wml_unload_all`. Код 0 —
всё сошлось.

## Что видно в логе

```
hello-block: объявляю блок wmhello:glow_cube и предмет wmhello:glow_dust
hello-block: в реестры их кладёт net.wmloader.examples.helloblock.HelloBlockContent из contentProviders
[wmloader] inf: мод org.wmloader.examples.helloblock 1.0.0 загружен (libHelloBlock.dylib, типов 1, функций 2, событий 0)
hello-block: выгружен, объявление wmhello:glow_cube снято
```

`hello-block:` — строки самого мода (`note` из `std.io`), `[wmloader]` — ядро.

## Статус

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` (WrkMine 1.1.0, WMTA/3) | проверено `selftest.sh` |
| `dlopen` + `wm_init`/`wm_unload` ядром | проверено `selftest.sh`: `status=0` |
| Java-провайдер компилируется против `java/out/main` | проверено `selftest.sh` |
| регистрация блока и предмета в живом клиенте | **не проверено**: нужен профиль запуска (M2) и живой клиент; мост контента включается `contentProviders` в `wmloader.json` |
| вызов моста контента из самого мода | **не поддерживается**: мод умеет только слать команды в Java (`wml_submit`, см. `world-cmd` и `flagship`), а дескриптора «зарегистрируй контент» нет — регистрацию делает Java по `contentProviders` |

Конфиг загрузчика для живой проверки (когда появится профиль M2):

```json
{
  "profile": "minecraft-26.3",
  "modsDir": "mods",
  "contentProviders": ["net.wmloader.examples.helloblock.HelloBlockContent"]
}
```

Мод при этом кладётся в `mods/hello-block/{libHelloBlock.dylib, HelloBlock.wmMeta}`.
