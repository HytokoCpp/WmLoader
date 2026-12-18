#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# selftest примера self-subscribe: мод сам подписывается на событие через мост
# (`Wm.registerEvent` + `Wm.subscribe`) в `on load`. Хост ничего не привязывает:
# он только кладёт событие 1300 в кольцо, и обработчик обязан вызваться.
#
#   ./selftest.sh

set -u
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../harness/selftest-common.sh"

wml_prepare "self-subscribe"
rm -rf "$wml_work/build" "$wml_work/mods" "$wml_work/log"
mkdir -p "$wml_work/mods/self-subscribe" || wml_die "нет каталога mods"

wml_ensure_api_store                       # пакет API в store, компилятор >= 1.1.2
wml_build_mod "$here/mod" "$wml_work/build"

lib="$wml_work/build/libSelfSub.dylib"
meta="$wml_work/build/SelfSub.wmMeta"
[ -f "$lib" ] && [ -f "$meta" ] || wml_die "нет артефактов сборки в $wml_work/build"
wml_ok "артефакты: libSelfSub.dylib + SelfSub.wmMeta"
cp "$lib" "$meta" "$wml_work/mods/self-subscribe/" || wml_die "не удалось положить мод в mods/"

# Никакого --bind: подписку делает сам мод. Payload — GameEvent {kind=7, value=42}.
if ! "$wml_host" "$wml_work/mods" \
        --send 1300 i32=7,i64=42,i32=0 \
        --send 1300 i32=9,i64=100,i32=0 >"$wml_work/log" 2>&1; then
    cat "$wml_work/log"
    wml_die "хост не отработал события"
fi
sed 's/^/   /' "$wml_work/log"

grep -q 'мод self-subscribe 1.0.0  status=0' "$wml_work/log" ||
    wml_die "ядро не загрузило мод self-subscribe"
wml_ok "ядро загрузило мод self-subscribe (status=0)"

grep -q 'self-subscribe: подписываюсь сама через мост org.wmloader.api' "$wml_work/log" ||
    wml_die "on load не отработал"
grep -q 'self-subscribe: обработчик HitWatch на событии 1300' "$wml_work/log" ||
    wml_die "мод не сообщил о подписке"
wml_ok "on load: мод подписался сам (Wm.registerEvent + Wm.subscribe)"

if grep -q 'привязано:' "$wml_work/log"; then
    wml_die "хост привязывал событие — самоподписка не проверена"
fi
wml_ok "хост событие не привязывал: подписка только из мода"

results=$(grep -c '^EVENT_RESULT eventId=1300 cancelled=0 handled=1$' "$wml_work/log")
[ "$results" -eq 2 ] ||
    wml_die "обработчик вызван не на обоих событиях: подходящих строк $results"
wml_ok "обработчик из мода вызван на обоих событиях (handled=1)"

grep -q 'self-subscribe: событие 7, значение 42, всего 1' "$wml_work/log" ||
    wml_die "в логе нет первого события"
grep -q 'self-subscribe: событие 9, значение 100, всего 2' "$wml_work/log" ||
    wml_die "в логе нет второго события"
wml_ok "лог мода: значения из payload и счётчик состояния (1 → 2)"

grep -q 'self-subscribe: подписка снята' "$wml_work/log" ||
    wml_die "wm_unload не позвал release"
wml_ok "wm_unload снял подписку"

echo
echo "self-subscribe: мод подписался сам и получил оба события"
