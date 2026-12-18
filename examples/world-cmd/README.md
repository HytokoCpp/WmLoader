<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# world-cmd — мод спрашивает игру и читает ответ

Мод на каждом тике ставит команду в игру (`wml_submit` → запись `CALL` в обратном
кольце), на следующем тике забирает ответ (`wml_take_result` → слот таблицы ответов) и
пишет результат в лог. Команда в примере — `wml.echo(40, 2)`, дескриптор 1 таблицы
команд ядра: она складывает два аргумента, ответ `42`.

Это единственный канал «мод → игра»: мод не трогает объекты Minecraft напрямую, он
отправляет номер дескриптора, а исполняет и отвечает Java-сторона (в selftest её играет хост).

## Что внутри

```
mod/org/wmloader/examples/worldcmd/
  WorldCmd.wmMod        mod WorldCmd: on load ready / on unload bye
  Cmd.wmLink            мост: submit (wml_submit3) и takeResult (wml_take_result)
  StatusBox.wmClass     приёмник статуса: первый байт = i32* out_status
  ValueBox.wmClass      приёмник значения: первый байт = i64* out_value
  CmdTick.wmEvent       event CmdTick on TickPayload @prio(0) — цикл «забрал ответ → послал запрос»
  TickPayload.wmData    struct TickPayload { dtMs: u32, tick: u32 }
```

Два класса-приёмника нужны потому, что C-функция ядра отдаёт **два** указателя
(`int32* status`, `int64* value`), а WrkMine передаёт класс указателем: класс из одного
поля — это ровно тот указатель, который ждёт ядро.

## Собрать

```bash
# путь к ядру подставляется вместо @WMLOADER_LIB@ — так же ставит настоящий загрузчик
sed "s|@WMLOADER_LIB@|$PWD/build/native/libwmloader.dylib|g" \
    examples/world-cmd/mod/org/wmloader/examples/worldcmd/Cmd.wmLink > /tmp/Cmd.wmLink
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build <копия mod> --out /tmp/world-cmd
# → /tmp/world-cmd/libWorldCmd.dylib, /tmp/world-cmd/WorldCmd.wmMeta
```

`.wmLink` хранит `from "@WMLOADER_LIB@"`, а не путь машины: `@native` делает `dlopen`
по этому имени, и абсолютный путь — единственный способ не зависеть от `cwd` игры.
В репозитории путь не хранится, его подставляет установщик (или `selftest.sh`).

## Проверить

```bash
./examples/world-cmd/selftest.sh
```

Хост делает всё, что делает игра: привязывает тип `TickPayload` к событию 1500, включает
раздачу тика (`wml_set_tick_event`), отдаёт 5 тиков записями `WML_KIND_TICK` и играет роль
Java — читает `CALL` из обратного кольца, исполняет его таблицей дескрипторов ядра
(`wml_execute`) и закрывает `wml_complete(seq, status, value)`.

## Что видно в логе

```
world-cmd: готов, на каждом тике спрашиваю игру
[wmloader] inf: событие org.wmloader.examples.worldcmd/CmdTick (on …/TickPayload) → номер 1500, prio 0
хост играет Java: CALL исполняется и закрывается wml_complete
world-cmd: тик 1, запрос 1 → wml.echo(40, 2)
CALL seq=1 desc=1 argc=2 args=40,2
JVM ответила: seq=1 status=0 value=42
REPLY seq=1 status=0 value=42
world-cmd: ответ #1 на запрос 1: status 0, значение 42
world-cmd: тик 2, запрос 4 → wml.echo(40, 2)
…
```

Порядок строк — это и есть контракт: мод поставил запрос на тике N, ответ пришёл в кольцо
и слот, мод забрал его на тике N+1. Следующий запрос — только после того, как ответ забран.

## Статус

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` (WrkMine 1.1.x, WMTA/3) | проверено `selftest.sh` |
| `submit` из обработчика тика → `CALL` в обратном кольце | проверено: 5 команд `desc=1 args=40,2` |
| ответ Java (`wml_execute` + `wml_complete`) | проверено: `value=42` на каждом запросе |
| `take_result` из мода → лог | проверено: «ответ #1 на запрос 1: status 0, значение 42», 4 подряд |
| ответ настоящей Java-стороны в клиенте | **не проверено**: нужен живой клиент (M2/M3); запись кольца та же |

## Что изменится, когда `takeResult` появится в пакете API

`org.wmloader.api` сегодня даёт моду только `Wm.submit` — забрать ответ из мода нечем, поэтому
пример объявляет свой `.wmLink` (`Cmd`). Когда в `Wm.wmLink` появится `takeResult` (обёртка
`wml_take_result3`), блок заменяется на `Wm.submit` / `Wm.takeResult`, а `Cmd.wmLink`,
`StatusBox` и `ValueBox` из примера уходят.
