#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# selftest примера read-world: хост публикует кадры снимка мира так же, как это
# будет делать Java-сторона (begin → set → commit), а мод читает их из обработчика
# тика (`wml_query` / `wml_query_f64`) и пишет игрока и время суток в лог.
#
#   ./selftest.sh

set -u
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../harness/selftest-common.sh"

wml_prepare "read-world"
rm -rf "$wml_work/build" "$wml_work/mods" "$wml_work/log"
mkdir -p "$wml_work/mods/read-world" || wml_die "нет каталога mods"

wml_ensure_api_store                       # пакет API в store (компилятор >= 1.1.2)
wml_build_mod "$here/mod" "$wml_work/build"

lib="$wml_work/build/libReadWorld.dylib"
meta="$wml_work/build/ReadWorld.wmMeta"
[ -f "$lib" ] && [ -f "$meta" ] || wml_die "нет артефактов сборки в $wml_work/build"
wml_ok "артефакты: libReadWorld.dylib + ReadWorld.wmMeta"
cp "$lib" "$meta" "$wml_work/mods/read-world/" || wml_die "не удалось положить мод в mods/"

if ! "$wml_host" "$wml_work/mods" \
        --bind 1600 org.wmloader.examples.readworld/TickPayload - \
        --tick-event 1600 \
        --frame "playerPresent=1,px=128.5,py=64.0,pz=-300.25,dayTime=6000,tick=1" \
        --tick 1 \
        --frame "playerPresent=1,px=129.75,py=64.0,pz=-299.5,dayTime=6020,tick=2" \
        --tick 20 \
        --frame "playerPresent=0,tick=3" \
        --tick 20 >"$wml_work/log" 2>&1; then
    cat "$wml_work/log"
    wml_die "хост не отработал чтение снимка"
fi
sed 's/^/   /' "$wml_work/log"

grep -q 'мод read-world 1.0.0  status=0' "$wml_work/log" ||
    wml_die "ядро не загрузило мод read-world"
wml_ok "ядро загрузило мод read-world (status=0)"

frames=$(grep -c '^кадр .* опубликован' "$wml_work/log")
[ "$frames" -eq 3 ] ||
    wml_die "опубликовано $frames кадр(ов) вместо 3"
wml_ok "хост опубликовал 3 кадра снимка (begin → set → commit)"

grep -q 'read-world: тик 1, игрок в (128.5, 64, -300.25), время 6000, кадр 1, чтение #1' "$wml_work/log" ||
    wml_die "мод не прочитал позицию и время из первого кадра"
wml_ok "мод прочитал кадр 1: (128.5, 64, -300.25), время 6000"

grep -q 'read-world: тик 2, игрок в (129.75, 64, -299.5), время 6020, кадр 2, чтение #2' "$wml_work/log" ||
    wml_die "мод не прочитал второй кадр"
wml_ok "мод прочитал кадр 2: (129.75, 64, -299.5), время 6020"

grep -q 'read-world: тик 3, локального игрока в кадре нет (кадр 3)' "$wml_work/log" ||
    wml_die "мод не заметил, что в кадре нет игрока"
wml_ok "кадр без игрока: мод не выдумывает координаты"

grep -q 'read-world: выгружен' "$wml_work/log" ||
    wml_die "wm_unload не позвал bye"
wml_ok "wm_unload отработал"

echo
echo "read-world: мод прочитал снимок мира и назвал игрока и время"
