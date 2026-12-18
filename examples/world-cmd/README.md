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
  WorldCmd.wmMod        mod WorldCmd: requires org.wmloader.api 1.0
  CmdTick.wmEvent       event CmdTick on TickPayload @prio(0) — цикл «забрал ответ → послал запрос»
  TickPayload.wmData    struct TickPayload { dtMs: u32, tick: u32 }
```

Мост — штатный `org.wmloader.api`: `Wm.submit(desc, a, b)` возвращает номер запроса,
`Wm.takeResult(seq)` — значение ответа (`0` — ответа ещё нет).

## Собрать

```bash
export WRKMINE_STORE=/tmp/store      # пакет org.wmloader.api (компилятор >= 1.1.2)
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build examples/world-cmd/mod --out /tmp/world-cmd
# → /tmp/world-cmd/libWorldCmd.dylib, /tmp/world-cmd/WorldCmd.wmMeta
```

Как положить пакет API в store — см. `examples/self-subscribe/README.md`, раздел «Собрать».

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
world-cmd: ответ #1 на запрос 1: значение 42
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

## Про `takeResult` и `takeStatus`

`Wm.takeResult(seq)` возвращает значение ответа, `0` — ответа ещё нет (значение `0` от
команды неотличимо от «нет ответа» — для `wml.echo` это неважно, для команд со значением `0`
проверяйте свежесть иначе).

`Wm.takeStatus(seq)` **тоже забирает** ответ: внутри это один и тот же `wml_take_result`,
который читает слот и обнуляет его. Поэтому статус и значение «одним глазом» не прочитать —
или `takeResult` (значение), или `takeStatus` (статус), но не оба подряд. Если понадобится
и то и другое, нужна неразрушающая обёртка (`peek`) в следующих версиях пакета.
