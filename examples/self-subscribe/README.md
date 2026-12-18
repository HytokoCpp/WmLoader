<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# self-subscribe — мод подписывается сам, без конфига

Мод в `on load` сам зовёт мост ядра: `Wm.registerEvent(1300, "…/HitEvent")` говорит, какой
тип несёт событие, `Wm.subscribe(1300, 5, guard.handle)` ставит обработчик. Ни
`wmloader.json`, ни `wml_bind_event2` снаружи не нужно — подписка живёт в моде и снимается
в `on unload` через `Wm.unsubscribe`.

Путь для мода, который сам решает, на что реагировать, и не хочет, чтобы номер события
кто-то прописывал в конфиге.

## Что внутри

```
mod/org/wmloader/examples/selfsub/
  SelfSub.wmMod      mod SelfSub: on load register / on unload release, mount обработчика
  Wm.wmLink          мост: registerEvent (wml_register_event2), subscribe/unsubscribe (wml_*2)
  HitEvent.wmClass   тип события: kind, value, cancelled
  HitWatch.wmEvent   event HitWatch on HitEvent @prio(5) — счётчик и строка в лог
```

`mount …/HitWatch as guard` важен: экземпляр обработчика создаёт `wm_init` мода, поэтому
его состояние (`hits`) уже настроено, а мосту передаётся значение-функция `guard.handle`
(пара {fn, ctx}). Без `mount` обработчику негде хранить состояние.

Мост объявлен в пакете мода (как в `world-cmd`): вызов члена чужого native-типа
(`Wm` из `org.wmloader.api`) сейчас упирается в ограничение загрузчика — «foreign member
`registerEvent` не разрешён: у зависимости нет прочитанного .wmMeta». Когда это снимется,
`Wm.wmLink` из примера заменяется на `use org.wmloader.api 1.0 -> Wm` без других правок.

## Собрать

```bash
# путь к ядру подставляется вместо @WMLOADER_LIB@ (так же ставит настоящий загрузчик)
sed "s|@WMLOADER_LIB@|$PWD/build/native/libwmloader.dylib|g" \
    examples/self-subscribe/mod/org/wmloader/examples/selfsub/Wm.wmLink > /tmp/Wm.wmLink
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build <копия mod> --out /tmp/self-sub
# → /tmp/self-sub/libSelfSub.dylib, /tmp/self-sub/SelfSub.wmMeta
```

В `.wmLink` хранится `from "@WMLOADER_LIB@"`, а не путь машины: `@native` делает `dlopen`
по этому имени, и абсолютный путь — единственный способ не зависеть от `cwd` игры.

## Проверить

```bash
./examples/self-subscribe/selftest.sh
```

Скрипт собирает ядро и мод, грузит мод **без привязки события** (никакого `--bind`:
подписку делает сам мод) и кладёт в кольцо два события 1300 с payload
`HitEvent {kind, value, cancelled}`.

## Что видно в логе

```
self-subscribe: подписываюсь сама, без привязки из конфига
self-subscribe: обработчик HitWatch на событии 1300
self-subscribe: событие 7, значение 42, всего 1
self-subscribe: событие 9, значение 100, всего 2
self-subscribe: подписка снята
EVENT_RESULT eventId=1300 cancelled=0 handled=1
EVENT_RESULT eventId=1300 cancelled=0 handled=1
```

`selftest.sh` отдельно проверяет, что в логе хоста нет ни одной строки «привязано:» — иначе
проверялась бы не самоподписка, а конфигная привязка.

## Статус

| Шаг | Статус |
|---|---|
| сборка `wrkmine build` (WrkMine 1.1.x, WMTA/3) | проверено `selftest.sh` |
| подписка из `on load` (`registerEvent` + `subscribe` через мост) | проверено: «обработчик HitWatch на событии 1300» |
| событие доходит до обработчика без привязки снаружи | проверено: `handled=1` на обоих событиях, счётчик 1 → 2 |
| снятие подписки в `on unload` | проверено: «подписка снята» |
| то же в живом клиенте | **не проверено**: нужен профиль M2/M3 |
