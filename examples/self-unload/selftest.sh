#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# selftest примера self-unload: мод сам просит ядро выгрузить его из обработчика
# тика (`Wm.unload` → `wml_unload_mod`). Ядро исполняет выгрузку на границе
# `wml_pump`. Проверяем: процесс жив, символ мода больше не резолвится, сосед
# продолжает работать.
#
#   ./selftest.sh

set -u
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../harness/selftest-common.sh"

wml_prepare "self-unload"
rm -rf "$wml_work/build" "$wml_work/mods" "$wml_work/log"
mkdir -p "$wml_work/mods/self-unload" "$wml_work/mods/watchman" ||
    wml_die "нет каталогов mods"

wml_ensure_api_store                       # пакет API в store (компилятор >= 1.1.2)
wml_build_mod "$here/mod" "$wml_work/build-self"
wml_build_mod "$here/neighbour" "$wml_work/build-watchman"

for artefact in "$wml_work/build-self/libSelfUnload.dylib" \
                "$wml_work/build-self/SelfUnload.wmMeta" \
                "$wml_work/build-watchman/libWatchman.dylib" \
                "$wml_work/build-watchman/Watchman.wmMeta"; do
    [ -f "$artefact" ] || wml_die "нет артефакта $artefact"
done
wml_ok "артефакты: libSelfUnload.dylib + libWatchman.dylib"

cp "$wml_work/build-self/libSelfUnload.dylib" "$wml_work/build-self/SelfUnload.wmMeta" \
   "$wml_work/mods/self-unload/" || wml_die "не удалось положить self-unload в mods/"
cp "$wml_work/build-watchman/libWatchman.dylib" "$wml_work/build-watchman/Watchman.wmMeta" \
   "$wml_work/mods/watchman/" || wml_die "не удалось положить watchman в mods/"

symbol='wm$org.wmloader.examples.selfunload$GuardedTick$handle'
if ! "$wml_host" "$wml_work/mods" \
        --tick 1 --tick 20 --repeat 4 \
        --bind 1801 org.wmloader.examples.watchman/WatchmanPayload - \
        --send 1801 u32=20,u32=1 --send 1801 u32=20,u32=2 \
        --probe "$symbol" "(TickPayload) -> void" >"$wml_work/log" 2>&1; then
    cat "$wml_work/log"
    wml_die "хост не отработал само-выгрузку"
fi
sed 's/^/   /' "$wml_work/log"

grep -q 'self-unload: условие выполнено, прошу выгрузку' "$wml_work/log" ||
    wml_die "мод не попросил выгрузку"
wml_ok "мод сам попросил выгрузку из обработчика (условие — третий тик)"

grep -q 'inf: выгрузка мода self-unload отложена до конца пампа' "$wml_work/log" ||
    wml_die "ядро не отложило выгрузку (это dlclose исполняемой библиотеки)"
wml_ok "ядро отложило выгрузку до границы wml_pump (иначе был бы dlclose из мода)"

grep -q 'inf: мод self-unload выгружен' "$wml_work/log" ||
    wml_die "ядро не выгрузило мод"
grep -q 'self-unload: выгружен ядром' "$wml_work/log" ||
    wml_die "wm_unload мода не отработал"
wml_ok "мод выгружен: wm_unload вызван, dlclose сделан"

before=$(grep -c '^EVENT_RESULT eventId=1800 cancelled=0 handled=1$' "$wml_work/log")
[ "$before" -eq 3 ] ||
    wml_die "до выгрузки обработчик сработал $before раз(а) вместо трёх"
after=$(grep -c '^EVENT_RESULT eventId=1800 cancelled=0 handled=0$' "$wml_work/log")
[ "$after" -eq 2 ] ||
    wml_die "после выгрузки тиков мимо обработчика $after вместо двух"
wml_ok "тики до выгрузки обработаны (handled=1 ×3), после — уже нет (handled=0 ×2)"

# Ожидаем любой из двух отказов: -10 (dlsym не нашёл символ — библиотеки уже нет)
# или -4 (мод не загружен). Что символ ЖИВ (rc=0) — значит выгрузки не было.
if grep -q '^проба символа .*: rc=0 ' "$wml_work/log"; then
    wml_die "символ выгруженного мода всё ещё резолвится"
fi
grep -Eq '^проба символа .*: rc=(-10|-4) ' "$wml_work/log" ||
    wml_die "проба символа дала неожиданный код"
wml_ok "символ выгруженного мода не резолвится (rc=-10): библиотека выгружена"

grep -q 'watchman: тик 2, всего 2' "$wml_work/log" ||
    wml_die "сосед перестал работать после само-выгрузки"
wml_ok "сосед тикает после выгрузки другого мода"

grep -q 'хост: пример отработал' "$wml_work/log" ||
    wml_die "хост завершился с отказами"
wml_ok "процесс жив: хост дошёл до конца без падений"

echo
echo "self-unload: мод выгрузил себя, ядро и сосед живы"
