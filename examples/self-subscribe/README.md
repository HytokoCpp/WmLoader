<!-- SPDX-FileCopyrightText: 2026 Hytoko_cpp
     SPDX-License-Identifier: PolyForm-Strict-1.0.0 -->

# self-subscribe — мод подписывается сам, через официальный мост

Мод в `on load` сам зовёт мост ядра из пакета API: `Wm.registerEvent(1300,
"org.wmloader.api/GameEvent")` говорит, какой тип несёт событие, `Wm.subscribe(1300, 5,
guard.handle)` ставит обработчик. Ни `wmloader.json`, ни `wml_bind_event2` снаружи не нужно —
подписка живёт в моде и снимается в `on unload` через `Wm.unsubscribe`.

Путь для мода, который сам решает, на что реагировать, и не хочет, чтобы номер события
кто-то прописывал в конфиге.

## Что внутри

```
mod/org/wmloader/examples/selfsub/
  SelfSub.wmMod      mod SelfSub: requires org.wmloader.api 1.0, mount обработчика,
                     on load register / on unload release
  HitWatch.wmEvent   event HitWatch on GameEvent @prio(5) — счётчик и строка в лог
```

Своего `.wmLink` здесь нет: мост берётся из пакета `org.wmloader.api`
(`use org.wmloader.api -> Wm` — без версии, диапазон приходит из `requires`), а тип нагрузки —
его `GameEvent`: `Wm.subscribe` принимает обработчик ровно с этой нагрузкой.

`mount …/HitWatch as guard` важен: экземпляр обработчика создаёт `wm_init` мода, поэтому
его состояние (`hits`) уже настроено, а мосту передаётся значение-функция `guard.handle`
(пара {fn, ctx}).

## Собрать

Пакет `org.wmloader.api` кладётся в store — и он должен быть собран **компилятором ≥ 1.1.2**,
иначе в мете нет native-обёрток `wm$…$Wm$…` и вызов моста из мода обрывается.

```bash
# 1. ядро (нужен абсолютный путь к .dylib для .wmLink пакета API)
cmake -G Ninja -S . -B /tmp/wmlo-core -DWMLOADER_BUILD_NATIVE=ON
cmake --build /tmp/wmlo-core --target wmloader

# 2. пакет API в store
cp -R native/api/org.wmloader.api /tmp/api-src
sed -i '' "s|@WMLOADER_LIB@|/tmp/wmlo-core/native/libwmloader.dylib|g" /tmp/api-src/org/wmloader/api/Wm.wmLink
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build /tmp/api-src --out /tmp/api-out
export WRKMINE_STORE=/tmp/store
mkdir -p "$WRKMINE_STORE/org.wmloader.api/1.0.0"
cp /tmp/api-out/WmLoaderApi.wmMeta /tmp/api-out/libWmLoaderApi.dylib \
   "$WRKMINE_STORE/org.wmloader.api/1.0.0/"

# 3. мод против store
WRKMINE_STDLIB=/path/to/WrkMine/stdlib wrkmine build examples/self-subscribe/mod --out /tmp/self-sub
```

Ядро резолвит зависимость из того же `WRKMINE_STORE` при загрузке.

## Проверить

```bash
./examples/self-subscribe/selftest.sh
```

Скрипт собирает ядро, пересобирает пакет API в store (компилятором из снимка тега), собирает
мод, грузит его ядром **без привязки события** (никакого `--bind`: подписку делает сам мод) и
кладёт в кольцо два события 1300 с payload `GameEvent {kind, value}`.

## Что видно в логе

```
self-subscribe: подписываюсь сама через мост org.wmloader.api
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
| сборка `wrkmine build` (WrkMine 1.1.4 из тега, WMTA/3) + пакет API из store | проверено `selftest.sh` |
| подписка из `on load` (`Wm.registerEvent` + `Wm.subscribe` из пакета API) | проверено: «обработчик HitWatch на событии 1300» |
| событие доходит до обработчика без привязки снаружи | проверено: `handled=1` на обоих событиях, счётчик 1 → 2 |
| снятие подписки в `on unload` | проверено: «подписка снята» |
| то же в живом клиенте | **не проверено**: нужен профиль M2/M3 |

Подписка из мода опирается на экземпляр, созданный модом (`mount`). Если передать мосту
значение-функцию без `mount`-экземпляра, состояние обработчика негде хранить — подписывайтесь
через `mount`, как здесь.
