#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# selftest примера world-cmd: мод на каждом тике отправляет команду в игру
# (`Cmd.submit` → запись CALL в обратном кольце) и забирает ответ
# (`Cmd.takeResult` → слот таблицы ответов). Хост играет роль Java: исполняет
# CALL таблицей дескрипторов ядра и закрывает его `wml_complete`.
#
#   ./selftest.sh

set -u
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../harness/selftest-common.sh"

wml_prepare "world-cmd"
rm -rf "$wml_work/build" "$wml_work/mods" "$wml_work/log"
mkdir -p "$wml_work/mods/world-cmd" || wml_die "нет каталога mods"

wml_ensure_api_store                       # пакет API в store (компилятор >= 1.1.2)
wml_build_mod "$here/mod" "$wml_work/build"

lib="$wml_work/build/libWorldCmd.dylib"
meta="$wml_work/build/WorldCmd.wmMeta"
[ -f "$lib" ] && [ -f "$meta" ] || wml_die "нет артефактов сборки в $wml_work/build"
wml_ok "артефакты: libWorldCmd.dylib + WorldCmd.wmMeta"
cp "$lib" "$meta" "$wml_work/mods/world-cmd/" || wml_die "не удалось положить мод в mods/"

if ! "$wml_host" "$wml_work/mods" \
        --bind 1500 org.wmloader.examples.worldcmd/TickPayload - \
        --tick-event 1500 \
        --answer-calls \
        --tick 1 \
        --tick 20 --repeat 4 >"$wml_work/log" 2>&1; then
    cat "$wml_work/log"
    wml_die "хост не отработал цепочку команд"
fi
sed 's/^/   /' "$wml_work/log"

grep -q 'мод world-cmd 1.0.0  status=0' "$wml_work/log" ||
    wml_die "ядро не загрузило мод world-cmd"
wml_ok "ядро загрузило мод world-cmd (status=0)"

grep -q 'world-cmd: тик 1, запрос 1 → wml.echo(40, 2)' "$wml_work/log" ||
    wml_die "мод не отправил команду с первого тика"
wml_ok "submit: мод поставил команду и получил номер запроса"

calls=$(grep -c '^CALL seq=.* desc=1 argc=2 args=40,2$' "$wml_work/log")
[ "$calls" -ge 4 ] ||
    wml_die "в обратном кольце меньше 4 команд CALL: $calls"
wml_ok "обратное кольцо: команда видна как CALL {desc=1, args=40,2} ($calls раз)"

answers=$(grep -c '^JVM ответила: seq=.* status=0 value=42$' "$wml_work/log")
[ "$answers" -ge 4 ] ||
    wml_die "ответов Java меньше 4: $answers"
wml_ok "ответ Java: wml_execute + wml_complete ($answers раз, value=42)"

grep -q 'world-cmd: ответ #1 на запрос 1: значение 42' "$wml_work/log" ||
    wml_die "мод не забрал ответ на первый запрос"
wml_ok "take_result: мод забрал ответ по номеру запроса"

taken=$(grep -c '^world-cmd: ответ #' "$wml_work/log")
[ "$taken" -eq 4 ] ||
    wml_die "мод забрал $taken ответ(ов) вместо 4 (по одному на тик)"
wml_ok "цепочка идёт каждый тик: 4 запроса, 4 ответа"

grep -q 'world-cmd: выгружен' "$wml_work/log" ||
    wml_die "wm_unload не позвал bye"
wml_ok "wm_unload отработал"

echo
echo "world-cmd: мод спросил игру и получил ответ через обратное кольцо"
