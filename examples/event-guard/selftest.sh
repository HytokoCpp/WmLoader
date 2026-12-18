#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# selftest примера event-guard: собирает мод, кладёт lib/meta в тестовый mods/,
# грузит настоящим нативным ядром и отдаёт три атаки через кольцо — две выше
# порога (страж отменяет) и одну ниже (её видит наблюдатель). В выводе видно,
# что после `@cancel` цепочка прерывается и наблюдатель не вызывается.
#
#   ./selftest.sh

set -u
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../harness/selftest-common.sh"

wml_prepare "event-guard"
rm -rf "$wml_work/build" "$wml_work/mods" "$wml_work/log"
mkdir -p "$wml_work/mods/event-guard" || wml_die "нет каталога mods"

wml_build_mod "$here/mod" "$wml_work/build"

lib="$wml_work/build/libEventGuard.dylib"
meta="$wml_work/build/EventGuard.wmMeta"
[ -f "$lib" ] && [ -f "$meta" ] || wml_die "нет артефактов сборки в $wml_work/build"
wml_ok "артефакты: libEventGuard.dylib + EventGuard.wmMeta"
cp "$lib" "$meta" "$wml_work/mods/event-guard/" || wml_die "не удалось положить мод в mods/"

if ! "$wml_host" "$wml_work/mods" \
        --bind 1100 org.wmloader.examples.eventguard/AttackEvent - \
        --send 1100 i64=11,f32=9.5,i32=0 \
        --send 1100 i64=12,f32=2.5,i32=0 \
        --send 1100 i64=13,f32=7.0,i32=0 >"$wml_work/log" 2>&1; then
    cat "$wml_work/log"
    wml_die "хост не отработал события атаки"
fi
sed 's/^/   /' "$wml_work/log"

grep -q 'мод event-guard 1.0.0  status=0  events=2' "$wml_work/log" ||
    wml_die "ядро не загрузило мод event-guard с двумя обработчиками"
wml_ok "ядро загрузило event-guard (2 обработчика из .wmMeta)"

grep -q 'событие org.wmloader.examples.eventguard/AttackGuard (on ' "$wml_work/log" ||
    wml_die "страж не привязался к номеру события"
grep -q 'prio 100' "$wml_work/log" ||
    wml_die "в привязке нет приоритета 100"
wml_ok "привязка из .wmMeta: страж prio 100, наблюдатель prio 0"

grep -q 'атака 11 на 9.5 отменена порогом 5.0' "$wml_work/log" ||
    wml_die "страж не отменил первую атаку"
grep -q 'атака 13 на 7 отменена порогом 5.0' "$wml_work/log" ||
    wml_die "страж не отменил вторую атаку"
grep -q 'атака 12 на 2.5 пропущена' "$wml_work/log" ||
    wml_die "атака ниже порога не была пропущена"
wml_ok "порог стража работает: 9.5 и 7.0 отменены, 2.5 пропущена"

blocked=$(grep -c 'наблюдатель видит атаку' "$wml_work/log")
[ "$blocked" -eq 1 ] ||
    wml_die "наблюдатель вызван $blocked раз(а) вместо одного — цепочка не прерывается @cancel"
grep -q 'наблюдатель видит атаку 12 на 2.5' "$wml_work/log" ||
    wml_die "наблюдатель видел не ту атаку"
wml_ok "@cancel прерывает цепочку: наблюдатель вызван только на пропущенной атаке"

expected='EVENT_RESULT eventId=1100 cancelled=1 handled=1'
expected="$expected
EVENT_RESULT eventId=1100 cancelled=0 handled=2
EVENT_RESULT eventId=1100 cancelled=1 handled=1"
actual=$(grep '^EVENT_RESULT' "$wml_work/log")
if [ "$actual" != "$expected" ]; then
    printf 'ожидалось:\n%s\nполучено:\n%s\n' "$expected" "$actual" >&2
    wml_die "результаты событий разошлись с ожидаемыми"
fi
wml_ok "EVENT_RESULT: 1/1, 0/2, 1/1 — отмена видна ядру в кольце"

grep -q 'event-guard: страж выключен' "$wml_work/log" ||
    wml_die "wm_unload не позвал disarm"
wml_ok "wm_unload вызвал disarm"

echo
echo "event-guard: мод собран, загружен ядром, отменил две атаки из трёх"
