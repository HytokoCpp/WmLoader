#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# selftest примера graceful-exit: мод проверяет условие на старте (`grace.conf`
# в рабочем каталоге) и, если условия нет, гасит себя — без падения, без подписки
# и без выключения соседей. Скрипт гоняет два случая: без конфига и с конфигом.
#
#   ./selftest.sh

set -u
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../harness/selftest-common.sh"

wml_prepare "graceful-exit"
rm -rf "$wml_work/build" "$wml_work/mods" "$wml_work/log"
mkdir -p "$wml_work/mods/graceful-exit" "$wml_work/mods/neighbour" ||
    wml_die "нет каталогов mods"

wml_stage_mod "$here/mod"
wml_build_mod "$wml_mod_src" "$wml_work/build-grace"
wml_build_mod "$here/neighbour" "$wml_work/build-neighbour"

for artefact in "$wml_work/build-grace/libGracefulExit.dylib" \
                "$wml_work/build-grace/GracefulExit.wmMeta" \
                "$wml_work/build-neighbour/libNeighbour.dylib" \
                "$wml_work/build-neighbour/Neighbour.wmMeta"; do
    [ -f "$artefact" ] || wml_die "нет артефакта $artefact"
done
wml_ok "артефакты: libGracefulExit.dylib + libNeighbour.dylib"

cp "$wml_work/build-grace/libGracefulExit.dylib" "$wml_work/build-grace/GracefulExit.wmMeta" \
   "$wml_work/mods/graceful-exit/" || wml_die "не удалось положить graceful-exit в mods/"
cp "$wml_work/build-neighbour/libNeighbour.dylib" "$wml_work/build-neighbour/Neighbour.wmMeta" \
   "$wml_work/mods/neighbour/" || wml_die "не удалось положить neighbour в mods/"

run_case() {
    local name=$1 config=$2 log="$wml_work/log-$1"
    rm -rf "$wml_work/case-$name"
    mkdir -p "$wml_work/case-$name"
    if [ "$config" = "yes" ]; then
        printf '{}\n' >"$wml_work/case-$name/grace.conf"
    fi
    if ! (cd "$wml_work/case-$name" &&
          "$wml_host" "$wml_work/mods" \
              --tick-event 1700 \
              --tick 1 --tick 20 --repeat 2 \
              --bind 1701 org.wmloader.examples.neighbour/NeighbourTickPayload - \
              --send 1701 u32=20,u32=1 --send 1701 u32=20,u32=2 >"$log" 2>&1); then
        cat "$log"
        wml_die "случай $name: хост не отработал"
    fi
    sed "s/^/   [$name] /" "$log"
}

echo
echo "== случай 1: grace.conf нет — мод гасит себя"
run_case "no-config" "no"
no_config="$wml_work/log-no-config"

grep -q 'graceful-exit: нет grace.conf в рабочем каталоге — гашу себя' "$no_config" ||
    wml_die "мод не назвал причину отказа"
wml_ok "мод назвал причину: нет grace.conf в рабочем каталоге"

if grep -q 'graceful-exit: работаю' "$no_config"; then
    wml_die "мод считает, что работает, хотя конфига нет"
fi
if grep -q 'EVENT_RESULT eventId=1700 cancelled=0 handled=1' "$no_config"; then
    wml_die "погашенный мод всё равно получил тик (handled=1)"
fi
calls=$(grep -c 'EVENT_RESULT eventId=1700 cancelled=0 handled=0' "$no_config")
[ "$calls" -ge 1 ] ||
    wml_die "тики вообще не дошли до ядра — проверка ничего не показала"
wml_ok "погашенный мод не подписался: тики проходят мимо (handled=0, $calls раз)"

grep -q 'мод graceful-exit 1.0.0  status=0' "$no_config" ||
    wml_die "ядро не подтвердило загрузку graceful-exit"
grep -q 'graceful-exit: выгружен ядром, как и должно быть у погашенного мода' "$no_config" ||
    wml_die "wm_unload не позвал stop"
wml_ok "ядро загрузило погашенный мод и выгрузило штатно (status=0)"

grep -q 'neighbour: тик 2, всего 2' "$no_config" ||
    wml_die "сосед перестал работать из-за погашенного мода"
wml_ok "сосед тикает: отказ одного мода не роняет загрузчик"

if grep -q 'wm_init упал' "$no_config"; then
    wml_die "on load упал — это не graceful-выход"
fi
wml_ok "ни одного падения в on load — ядру не пришлось выключать мод аварийно"

echo
echo "== случай 2: grace.conf есть — мод работает"
run_case "with-config" "yes"
with_config="$wml_work/log-with-config"

grep -q 'graceful-exit: grace.conf на месте, подписываюсь на тик' "$with_config" ||
    wml_die "мод не увидел grace.conf"
grep -q 'graceful-exit: работаю, тик 2, всего 2' "$with_config" ||
    wml_die "работающий мод не обработал второй тик"
grep -q 'EVENT_RESULT eventId=1700 cancelled=0 handled=1' "$with_config" ||
    wml_die "работающий мод не получил тик (handled != 1)"
wml_ok "с конфигом мод подписался и обрабатывает тики (handled=1)"

grep -q 'graceful-exit: выгружен ядром после работы, подписка снята' "$with_config" ||
    wml_die "работающий мод выгрузился не той веткой"
wml_ok "выгрузка идёт штатным путём wm_unload, подписка снята"

echo
echo "graceful-exit: мод гасит себя сам, ядро и соседи живы"
