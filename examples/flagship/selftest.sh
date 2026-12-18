#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# selftest витрины flagship (мод «Фонарь»): собирает мод компилятором из тега,
# грузит настоящим ядром и проигрывает сессию без окна — кадры мира публикует
# хост, команду мода исполняет роль Java, события использования и тика идут
# через кольцо. Проверяется вся логика: зажигание, кулдаун, отказ днём, чтение
# снимка, запрос кадра командой, реакция на замерший кадр, выгрузка.
#
#   ./selftest.sh

set -u
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../harness/selftest-common.sh"

wml_prepare "flagship"
rm -rf "$wml_work/build" "$wml_work/mods" "$wml_work/log" "$wml_work/classes"
mkdir -p "$wml_work/mods/flagship" || wml_die "нет каталога mods"

wml_stage_mod "$here/mod"
wml_build_mod "$wml_mod_src" "$wml_work/build"

lib="$wml_work/build/libLantern.dylib"
meta="$wml_work/build/Lantern.wmMeta"
[ -f "$lib" ] && [ -f "$meta" ] || wml_die "нет артефактов сборки в $wml_work/build"
wml_ok "артефакты: libLantern.dylib + Lantern.wmMeta"
cp "$lib" "$meta" "$wml_work/mods/flagship/" || wml_die "не удалось положить мод в mods/"

# Java-половина: провайдер контента компилируется против нашего jar.
java_main="$wml_repo/java/out/main"
if [ ! -f "$java_main/net/wmloader/registry/RegistryBridge.class" ]; then
    echo "SKIP Java-провайдер: нет $java_main/net/wmloader/registry/RegistryBridge.class"
else
    mkdir -p "$wml_work/classes"
    if javac --release 25 -cp "$java_main" -d "$wml_work/classes" \
             "$here/java/net/wmloader/examples/lantern/LanternContent.java" >"$wml_work/javac.log" 2>&1; then
        wml_ok "Java-провайдер контента скомпилирован (блок и предмет)"
    else
        cat "$wml_work/javac.log" >&2
        wml_die "Java-провайдер не компилируется против java/out/main"
    fi
fi

night='playerPresent=1,px=128.5,py=64.0,pz=-300.25,dayTime=13800'
day='playerPresent=1,px=128.5,py=64.0,pz=-300.25,dayTime=6000'

# Сессия 1: ночь, игрок жжёт пыль, 100 тиков с живым кадром.
args=(--bind 1004 org.wmloader.examples.lantern/TickPayload -
      --tick-event 1004
      --bind 1100 org.wmloader.examples.lantern/UseEvent -
      --answer-calls
      --frame "$night,tick=1"
      --send 1100 i64=1,i32=0)          # зажигание
args+=(--send 1100 i64=1,i32=0)          # повторное использование — кулдаун
frame=1
for tick in $(seq 1 100); do
    if [ $((tick % 20)) -eq 0 ]; then
        frame=$((frame + 1))
        args+=(--frame "$night,tick=$frame")
    fi
    args+=(--tick 20)
done
args+=(--frame "$day,tick=$((frame + 1))")   # день
args+=(--send 1100 i64=1,i32=0)              # днём фонарь не нужен

if ! "$wml_host" "$wml_work/mods" "${args[@]}" >"$wml_work/log" 2>&1; then
    cat "$wml_work/log"
    wml_die "хост не проиграл сессию"
fi
sed 's/^/   /' "$wml_work/log"

grep -q 'мод flagship 1.0.0  status=0  events=2' "$wml_work/log" ||
    wml_die "ядро не загрузило мод flagship с двумя обработчиками"
wml_ok "ядро загрузило мод flagship (2 обработчика: использование и тик)"

grep -q 'lantern: фонарь зажжён игроком 1 на 400 тиков' "$wml_work/log" ||
    wml_die "использование пыли не зажгло фонарь"
wml_ok "событие использования: фонарь зажжён на 400 тиков"

refused=$(grep -c '^EVENT_RESULT eventId=1100 cancelled=1 handled=1$' "$wml_work/log")
[ "$refused" -eq 2 ] ||
    wml_die "отмен использования $refused вместо двух (кулдаун и день)"
wml_ok "кулдаун и день отменяют использование (@cancel, cancelled=1 ×2)"

grep -q 'lantern: кулдаун, ещё 1200 тиков' "$wml_work/log" ||
    wml_die "кулдаун не отсчитан от тика"
wml_ok "кулдаун считается тиками: «ещё 1200 тиков»"

grep -q 'lantern: время 6000 — не ночь, фонарь не нужен' "$wml_work/log" ||
    wml_die "днём мод не отказал"
wml_ok "днём мод отказывает: «время 6000 — не ночь»"

answers=$(grep -c 'lantern: игра ответила кадром' "$wml_work/log")
[ "$answers" -ge 3 ] ||
    wml_die "команда в игру сработала $answers раз(а) вместо трёх и больше"
grep -q 'CALL seq=.* desc=3 argc=0' "$wml_work/log" ||
    wml_die "в обратном кольце нет команды snapshot_tick"
wml_ok "команда в игру: $answers ответ(ов) на wml.snapshot_tick (desc=3)"

grep -q 'lantern: тик 100, горит 300, игрок в (128.5, 64, -300.25), время 13800' "$wml_work/log" ||
    wml_die "отчёт на 100-м тике не сошёлся с кадром"
wml_ok "чтение снимка мира: позиция игрока и время суток на 100-м тике"

grep -q 'lantern: выгружен, зажиганий 1, отказов 2' "$wml_work/log" ||
    wml_die "итог выгрузки не сошёлся"
wml_ok "wm_unload: «зажиганий 1, отказов 2»"

# Сессия 2: кадр не растёт — фонарь должен погаснуть сам.
if ! "$wml_host" "$wml_work/mods" \
        --bind 1004 org.wmloader.examples.lantern/TickPayload - \
        --tick-event 1004 \
        --bind 1100 org.wmloader.examples.lantern/UseEvent - \
        --answer-calls \
        --frame "$night,tick=1" \
        --send 1100 i64=1,i32=0 \
        --tick 1 --tick 20 --repeat 40 >"$wml_work/log-stall" 2>&1; then
    cat "$wml_work/log-stall"
    wml_die "сессия с замершим кадром не отработала"
fi
sed 's/^/   [stall] /' "$wml_work/log-stall"

grep -q 'lantern: кадр не растёт' "$wml_work/log-stall" ||
    wml_die "мод не заметил, что игра перестала публиковать кадры"
grep -q 'lantern: выгружен, зажиганий 1, отказов 0' "$wml_work/log-stall" ||
    wml_die "сессия с замершим кадром закончилась неожиданно"
wml_ok "замерший кадр: мод пишет «кадр не растёт» и гасит фонарь"

echo
echo "flagship: мод собран, загружен ядром и проиграл полную сессию"
