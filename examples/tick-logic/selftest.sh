#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# selftest примера tick-logic: собирает мод, кладёт lib/meta в тестовый mods/,
# грузит настоящим нативным ядром WmLoader и отдаёт тики путём самого ядра —
# записями WML_KIND_TICK (`wml_set_tick_event` + `wml_pump`): один разминочный
# тик, 12 по 20 мс и провал в 1200 мс. В логе видно, как состояние мода накопило
# 1440 мс и закрыло окно бюджета.
#
#   ./selftest.sh

set -u
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../harness/selftest-common.sh"

wml_prepare "tick-logic"
rm -rf "$wml_work/build" "$wml_work/mods" "$wml_work/log"
mkdir -p "$wml_work/mods/tick-logic" || wml_die "нет каталога mods"

wml_build_mod "$here/mod" "$wml_work/build"

lib="$wml_work/build/libTickLogic.dylib"
meta="$wml_work/build/TickLogic.wmMeta"
[ -f "$lib" ] && [ -f "$meta" ] || wml_die "нет артефактов сборки в $wml_work/build"
wml_ok "артефакты: libTickLogic.dylib + TickLogic.wmMeta"
cp "$lib" "$meta" "$wml_work/mods/tick-logic/" || wml_die "не удалось положить мод в mods/"

# Разминочный тик (ядро даёт dt=0, сравнивать ещё не с чем), 12 тиков по 20 мс
# (240 мс) и провал в 1200 мс: 1440 ≥ 1000 — окно закрывается на 14-м тике,
# остаток 440 мс.
args=(--bind 1004 org.wmloader.examples.ticklogic/TickPayload -
      --tick-event 1004
      --tick 1
      --tick 20 --repeat 12
      --tick 1200)

if ! "$wml_host" "$wml_work/mods" "${args[@]}" >"$wml_work/log" 2>&1; then
    cat "$wml_work/log"
    wml_die "хост не отработал события тика"
fi
sed 's/^/   /' "$wml_work/log"

grep -q 'мод tick-logic 1.0.0  status=0' "$wml_work/log" ||
    wml_die "ядро не загрузило мод tick-logic"
wml_ok "ядро загрузило мод tick-logic (status=0)"

grep -q 'tick-logic: подписан на тик' "$wml_work/log" ||
    wml_die "on load не отработал"
wml_ok "on load: мод объявил подписку на тик"

grep -q 'тик раздаётся событию 1004' "$wml_work/log" ||
    wml_die "тик не привязан к событию (wml_set_tick_event)"
wml_ok "тик идёт путём ядра: wml_set_tick_event(1004)"

results=$(grep -c '^EVENT_RESULT eventId=1004 cancelled=0 handled=1$' "$wml_work/log")
[ "$results" -eq 14 ] ||
    wml_die "обработчик вызван не на всех 14 тиках: подходящих строк $results"
wml_ok "обработчик тика вызван 14 раз (раздача WML_KIND_TICK из wml_pump)"

windows=$(grep -c 'окно 1 закрыто' "$wml_work/log")
[ "$windows" -eq 1 ] ||
    wml_die "окно бюджета закрылось $windows раз(а) вместо одного"
grep -q 'окно 1 закрыто: 14 тиков, остаток 440 мс' "$wml_work/log" ||
    wml_die "не сошлась арифметика окна (ожидалось 14 тиков и 440 мс остатка)"
wml_ok "порог сработал один раз: 14 тиков, остаток 440 мс"

grep -q 'долгий тик #14: 1200 мс, всего долгих 1' "$wml_work/log" ||
    wml_die "порог долгого тика не поймал провал 1200 мс"
wml_ok "порог долгого тика: поймал провал 1200 мс на 14-м тике"

grep -q 'tick-logic: остановлен' "$wml_work/log" ||
    wml_die "wm_unload не позвал stop"
wml_ok "wm_unload вызвал stop"

echo
echo "tick-logic: мод собран, загружен ядром и отработал 14 тиков путём WML_KIND_TICK"
