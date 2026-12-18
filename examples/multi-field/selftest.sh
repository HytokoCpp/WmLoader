#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# selftest примера multi-field: у события три поля одного типа (F64Box a, b, c).
# Ядро обязано создать каждому полю свой экземпляр — тогда в полях живут
# 1.5 / 2.5 / 3.5 одновременно и на нескольких тиках подряд.
#
#   ./selftest.sh

set -u
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../harness/selftest-common.sh"

wml_prepare "multi-field"
rm -rf "$wml_work/build" "$wml_work/mods" "$wml_work/log"
mkdir -p "$wml_work/mods/multi-field" || wml_die "нет каталога mods"

wml_build_mod "$here/mod" "$wml_work/build"
lib="$wml_work/build/libMultiField.dylib"
meta="$wml_work/build/MultiField.wmMeta"
[ -f "$lib" ] && [ -f "$meta" ] || wml_die "нет артефактов сборки в $wml_work/build"
wml_ok "артефакты: libMultiField.dylib + MultiField.wmMeta"
cp "$lib" "$meta" "$wml_work/mods/multi-field/" || wml_die "не удалось положить мод в mods/"

if ! "$wml_host" "$wml_work/mods" \
        --bind 1900 org.wmloader.examples.multifield/TickPayload - \
        --tick-event 1900 \
        --tick 1 --tick 20 --repeat 4 >"$wml_work/log" 2>&1; then
    cat "$wml_work/log"
    wml_die "хост не отработал тики"
fi
sed 's/^/   /' "$wml_work/log"

grep -q 'мод multi-field 1.0.0  status=0' "$wml_work/log" ||
    wml_die "ядро не загрузило мод multi-field"
wml_ok "ядро загрузило мод multi-field (status=0)"

# Ядро создаёт экземпляр для каждого ссылочного поля отдельно — в журнале три строки.
created=$(grep -c 'поле `[abc]` (F64Box) экземпляра' "$wml_work/log")
[ "$created" -eq 3 ] ||
    wml_die "ядро создало $created экземпляр(ов) F64Box вместо трёх"
wml_ok "ядро создало три отдельных экземпляра F64Box (по одному на поле)"

for tick in 1 5; do
    grep -q "multi-field: тик $tick: a=1.5, b=2.5, c=3.5," "$wml_work/log" ||
        wml_die "на тике $tick значения полей не 1.5 / 2.5 / 3.5"
done
wml_ok "на первом и последнем тике поля читаются как 1.5 / 2.5 / 3.5"

if grep -q 'ЗАТЁРТО' "$wml_work/log"; then
    grep 'ЗАТЁРТО' "$wml_work/log" | sed 's/^/     /' >&2
    wml_die "поля одного типа затирают друг друга"
fi
wml_ok "ни одного «ЗАТЁРТО»: значения в полях независимы и переживают тики"

handled=$(grep -c '^EVENT_RESULT eventId=1900 cancelled=0 handled=1$' "$wml_work/log")
[ "$handled" -eq 5 ] ||
    wml_die "обработчик вызван $handled раз(а) вместо пяти"
wml_ok "обработчик вызван на всех пяти тиках (handled=1)"

grep -q 'multi-field: выгружен' "$wml_work/log" ||
    wml_die "wm_unload не позвал bye"
wml_ok "wm_unload отработал"

echo
echo "multi-field: три поля одного типа живут раздельно"
