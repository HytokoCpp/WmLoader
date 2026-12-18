#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Проверки лога живого прогона. Вызывается из run.sh, но годится и отдельно:
#
#   bash tests/live/check_log.sh --mode positive --client <client.out> --core <wmloader.log> \
#        --exit-code 143 --stopped-by-test 1 --game-dir <game> [--shot <png>] [--shot-note <текст>]
#
# Печатает по строке на проверку: `PASS <что>: <подробность>` или `FAIL <что>: <почему>`,
# в конце итог и код возврата 0/1. Никаких ожиданий «на глаз»: каждая проверка — grep по логу.

set -uo pipefail

MODE="positive"
READY="client"
CORE=""
EXIT_CODE=""
STOPPED_BY_TEST=0
GAME_DIR=""
SHOT=""
SHOT_NOTE=""

while [ "$#" -gt 0 ]; do
    case "$1" in
        --mode) MODE="$2"; shift 2 ;;
        --ready) READY="$2"; shift 2 ;;
        --client) CLIENT="$2"; shift 2 ;;
        --core) CORE="$2"; shift 2 ;;
        --exit-code) EXIT_CODE="$2"; shift 2 ;;
        --stopped-by-test) STOPPED_BY_TEST="$2"; shift 2 ;;
        --game-dir) GAME_DIR="$2"; shift 2 ;;
        --shot) SHOT="$2"; shift 2 ;;
        --shot-note) SHOT_NOTE="$2"; shift 2 ;;
        *) echo "check_log.sh: неизвестный аргумент $1" >&2; exit 2 ;;
    esac
done

[ -f "$CLIENT" ] || { echo "check_log.sh: нет лога клиента: $CLIENT" >&2; exit 2; }
[ -f "$CORE" ] || { echo "check_log.sh: нет лога ядра: $CORE" >&2; exit 2; }

PASSED=0
FAILED=0
pass() { PASSED=$((PASSED + 1)); printf 'PASS  %s\n' "$1"; [ -n "${2:-}" ] && printf '      %s\n' "$2"; return 0; }
fail() { FAILED=$((FAILED + 1)); printf 'FAIL  %s\n' "$1"; [ -n "${2:-}" ] && printf '      %s\n' "$2"; return 0; }

# Логи ядра и игры пересекаются (WmLog пишет и в stdout, и в свой файл), поэтому ищем в обоих.
found() { grep -qaF -- "$1" "$CLIENT" 2>/dev/null || grep -qaF -- "$1" "$CORE" 2>/dev/null; }
found_re() { grep -qaE -- "$1" "$CLIENT" 2>/dev/null || grep -qaE -- "$1" "$CORE" 2>/dev/null; }
trim() { sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]\{2,\}/ /g'; }
first_line() {
    { grep -am1 -E -- "$1" "$CLIENT" 2>/dev/null || grep -am1 -E -- "$1" "$CORE" 2>/dev/null; } \
        | head -1 | trim
}
last_line() {
    { cat "$CLIENT" 2>/dev/null; cat "$CORE" 2>/dev/null; } \
        | grep -aE -- "$1" 2>/dev/null | tail -1 | trim
}
failure_reason() {
    # Ищем известные причины отказа и последнюю непустую строку игры: без этого FAIL
    # «нет Done» не отличает занятый порт от падения main.
    local known last
    known="$(grep -aoE 'Address already in use|FAILED TO BIND TO PORT|Failed to start the minecraft server|java.lang.OutOfMemoryError|Unable to access javascript|Exception in thread [^:]*' "$CLIENT" 2>/dev/null | head -3 | paste -sd ';' -)"
    last="$(grep -av '^[[:space:]]*$' "$CLIENT" 2>/dev/null | tail -1 | trim)"
    if [ -n "$known" ]; then
        printf '; причина: %s; последняя строка: %s' "$known" "${last:-<нет>}"
    else
        printf '; последняя строка лога: %s' "${last:-<лог пуст>}"
    fi
}

count_re() {
    { cat "$CLIENT" 2>/dev/null; cat "$CORE" 2>/dev/null; } | grep -acE -- "$1" 2>/dev/null
}
metric() {
    # metric <метка>: последнее «<метка> N». Итоговую строку пишет shutdown-hook загрузчика,
    # и до stdout она не всегда доезжает (лог к этому моменту уже погашен) — поэтому сперва
    # смотрим файл ядра, а stdout игры берём как запасной источник.
    local value
    value="$(grep -aoE -- "$1 [0-9]+" "$CORE" 2>/dev/null | tail -1 | grep -oE '[0-9]+')"
    if [ -z "$value" ]; then
        value="$(grep -aoE -- "$1 [0-9]+" "$CLIENT" 2>/dev/null | tail -1 | grep -oE '[0-9]+')"
    fi
    printf '%s' "$value"
}

echo "── проверки ($MODE) ────────────────────────────────────────────────────────"

# ── Игра и загрузчик ──────────────────────────────────────────────────────────
if [ "$READY" = "server" ]; then
    # Режим без окна: доказательством «игра живёт» служит готовность сервера и его тики.
    if found "Done ("; then
        pass "сервер поднялся и тикает" "$(first_line 'Done \(')"
    else
        fail "сервер поднялся и тикает" \
             "в логе нет 'Done (' — сервер не дошёл до тиков$(failure_reason)"
    fi
elif found "startup title-screen"; then
    pass "клиент дошёл до титульного экрана" "$(first_line 'startup title-screen')"
else
    fail "клиент дошёл до титульного экрана" \
         "в логе нет 'startup title-screen' — клиент не отрисовал ни одного кадра$(failure_reason)"
fi

if found "трансформер установлен"; then
    pass "агент установил трансформер" "$(first_line 'трансформер установлен')"
else
    fail "агент установил трансформер" "нет строки 'трансформер установлен' — -javaagent не отработал"
fi

if found "нативное ядро подключено"; then
    pass "нативное ядро подключено" "$(first_line 'нативное ядро подключено')"
else
    fail "нативное ядро подключено" "нет строки 'нативное ядро подключено' — dylib не загрузился"
fi

# ── Ожидаемый отказ мода (отрицательные режимы) ───────────────────────────────
if [ "$MODE" = "broken-hash" ] || [ "$MODE" = "both" ]; then
    # Имя мода в строке ядра берётся либо из .wmMeta (WMTA/3), либо из имени каталога,
    # поэтому смотрим на причину отказа, а не на имя.
    if found "binary_hash не сошёлся" && found_re '\[failed\]'; then
        pass "мод с битым binary_hash отбит до dlopen" "$(first_line 'binary_hash не сошёлся')"
    elif found_re '\[failed\]'; then
        fail "мод с битым binary_hash отбит до dlopen" \
             "мод отбит, но причина не названа: $(first_line '\[failed\]')"
    else
        fail "мод с битым binary_hash отбит до dlopen" \
             "мод не отбит — ядро приняло испорченный .dylib"
    fi
fi

# Падения в wm_init различаются по сигналу: обычный SIGSEGV (запись в нулевой указатель)
# и SIGABRT (abort внутри мода). Ядро должно назвать именно тот сигнал, который был.
EXPECT_SIGNAL=""
EXPECT_MARKER=""
case "$MODE" in
    crash-init|no-fault) EXPECT_SIGNAL="SIGSEGV"; EXPECT_MARKER="livecrash: пишу в нулевой указатель" ;;
    crash-abort)         EXPECT_SIGNAL="SIGABRT"; EXPECT_MARKER="liveabort: зову abort()" ;;
    # Переполнение стека на arm64 macOS приходит то SIGSEGV, то SIGBUS (ядро упирается
    # в сторожевую страницу по-разному) — принимаем оба.
    # Ядро с failureName() называет такое падение «переполнение стека», старое — просто
    # SIGSEGV/SIGBUS; принимаем обе формулировки.
    stack-overflow)      EXPECT_SIGNAL="переполнение стека|SIGSEGV|SIGBUS"
                         EXPECT_MARKER="livestack: ухожу в бесконечную рекурсию" ;;
    both)                EXPECT_SIGNAL="SIGSEGV"; EXPECT_MARKER="livecrash: пишу в нулевой указатель" ;;
esac
if [ -n "$EXPECT_SIGNAL" ]; then
    if found_re "wm_init упал: ($EXPECT_SIGNAL)" && found "$EXPECT_MARKER"; then
        pass "мод, падающий в wm_init ($EXPECT_SIGNAL), отбит" "$(first_line 'wm_init упал')"
    elif found "wm_init упал"; then
        fail "мод, падающий в wm_init ($EXPECT_SIGNAL), отбит" \
             "падение названо другим сигналом: $(first_line 'wm_init упал')"
    elif found "$EXPECT_MARKER"; then
        fail "мод, падающий в wm_init ($EXPECT_SIGNAL), отбит" \
             "мод дошёл до падения, но ядро его не перехватило: нет строки 'wm_init упал'"
    else
        fail "мод, падающий в wm_init ($EXPECT_SIGNAL), отбит" \
             "мод не дошёл до падения — в логе нет '$EXPECT_MARKER'"
    fi
fi

# ── Рабочий мод ───────────────────────────────────────────────────────────────
# В режиме flagship рабочий мод — витрина «Фонарь», у неё свой блок проверок ниже.
if [ "$MODE" != "flagship" ]; then
# Имя мода в строке ядра: из .wmMeta (WMTA/3) или из имени каталога — принимаем оба вида.
if found_re '\[loaded\]' && found_re '[Ll]ive[Tt]ick'; then
    pass "рабочий мод загружен" "$(first_line '\[loaded\]')"
else
    fail "рабочий мод загружен" "нет строки 'мод N livetick/LiveTickMod [loaded]'"
fi

if found "livetest: wm_init ok"; then
    pass "wm_init выполнен в живом клиенте" "$(first_line 'livetest: wm_init ok')"
else
    fail "wm_init выполнен в живом клиенте" "мод не напечатал 'livetest: wm_init ok'"
fi

HEARTBEATS=$(count_re 'livetest: тиков [0-9]+')
HEARTBEATS=${HEARTBEATS:-0}
if found "livetest: первое событие тика"; then
    pass "событие тика дошло до мода" "$(first_line 'livetest: первое событие тика')"
else
    fail "событие тика дошло до мода" "обработчик мода не получил ни одного события тика"
fi
if [ "$HEARTBEATS" -ge 2 ]; then
    pass "тики идут потоком" "мод насчитал $HEARTBEATS порций по 20 тиков, последняя: $(last_line 'livetest: тиков')"
else
    fail "тики идут потоком" "мод напечатал $HEARTBEATS порций по 20 тиков (нужно ≥2)"
fi
fi  # не flagship

if [ "$MODE" = "flagship" ]; then
    # Мод-витрина «Фонарь» из examples/flagship: живые строки самого мода.
    if found_re 'мод [0-9]+ (flagship|Lantern) \[loaded\]'; then
        pass "мод «Фонарь» загружен" "$(first_line '\[loaded\]')"
    else
        fail "мод «Фонарь» загружен" "нет строки 'мод N flagship/Lantern [loaded]'"
    fi
    if found "lantern: готов"; then
        pass "wm_init мода фонаря" "$(first_line 'lantern: готов')"
    else
        fail "wm_init мода фонаря" "мод не напечатал 'lantern: готов …'"
    fi
    LANTERN_TICKS=$(count_re 'lantern: тик [0-9]+')
    LANTERN_TICKS=${LANTERN_TICKS:-0}
    if [ "$LANTERN_TICKS" -ge 2 ]; then
        pass "тик доходит и мод его считает" "отчётов мода: $LANTERN_TICKS, последний: $(last_line 'lantern: тик [0-9]+')"
    else
        fail "тик доходит и мод его считает" "мод напечатал $LANTERN_TICKS отчётов по тику (нужно ≥2)"
    fi
    # Снимок: мод спрашивает Wm.query(PLAYER_PRESENT) и, если игрок есть, читает координаты
    # через Wm.queryF64. На headless-сервере игрока нет — тогда строка честно говорит об этом,
    # и это всё равно доказывает, что запрос к снимку вернулся.
    if found_re 'lantern: тик [0-9]+, горит'; then
        if found "игрока в снимке нет"; then
            pass "снимок мира читается (Wm.query)" "игрока в снимке нет (сервер без клиента): $(first_line 'игрока в снимке нет')"
        else
            pass "снимок мира читается (Wm.query/queryF64)" "$(first_line 'lantern: тик [0-9]+, горит')"
        fi
    else
        fail "снимок мира читается (Wm.query)" "мод не дошёл до отчёта по снимку"
    fi
    # Фикстура зажигает фонарь принудительно (в продукте его зажигает игрок пылью) —
    # строка-маркер должна быть в логе, иначе непонятно, откуда взялось горение.
    if found "flagship-fixture: фонарь зажжён принудительно"; then
        pass "фикстура помечена (фонарь зажжён принудительно)" "$(first_line 'flagship-fixture')"
    else
        echo "ЗАМЕЧАНИЕ: нет строки 'flagship-fixture: фонарь зажжён принудительно' — горение фонаря не отмечено как принудительное"
    fi
    if found_re 'lantern: игра ответила кадром [0-9]+'; then
        pass "команда мода получила ответ (Wm.submit + Wm.takeResult)" \
             "$(first_line 'игра ответила кадром')"
    else
        fail "команда мода получила ответ (Wm.submit + Wm.takeResult)" \
             "нет строки 'lantern: игра ответила кадром N' — запрос кадра не отправлялся или ответ не пришёл"
    fi
    if found "wmflag:lantern_block" && found "wmflag:lantern_dust"; then
        pass "блок и предмет фонаря в креативе" "$(first_line 'креатив-приёмка.*wmflag')"
    else
        fail "блок и предмет фонаря в креативе" "в логе нет обоих id (wmflag:lantern_block, wmflag:lantern_dust)"
    fi
fi

if [ "$MODE" = "content" ] || [ "$MODE" = "flagship" ]; then
    REGISTERED="$(found_re 'зарегистрировано [0-9]+ записей' && first_line 'зарегистрировано' || true)"
    REGISTERED_COUNT="$(printf '%s' "$REGISTERED" | grep -oE 'зарегистрировано [0-9]+' | grep -oE '[0-9]+' || true)"
    if [ -n "$REGISTERED_COUNT" ] && [ "$REGISTERED_COUNT" -ge 2 ]; then
        pass "блок и предмет зарегистрированы" "$REGISTERED"
    else
        fail "блок и предмет зарегистрированы" \
             "нет строки 'зарегистрировано N записей' с N≥2: ${REGISTERED:-<нет>}"
    fi
    if grep -qaF "аудит: все состояния зарегистрированных блоков имеют id" "$CLIENT" "$CORE" 2>/dev/null; then
        pass "у состояний блока есть id" "$(first_line 'аудит: все состояния')"
    else
        fail "у состояний блока есть id" "нет строки 'аудит: все состояния зарегистрированных блоков имеют id'"
    fi
    # Ядро приёмки: сколько стаков контента реально оказалось во вкладках креатива.
    TAB_LINES="$(grep -ahF 'креатив-приёмка: вкладка' "$CLIENT" "$CORE" 2>/dev/null || true)"
    if [ -z "$TAB_LINES" ]; then
        fail "контент виден во вкладках креатива" \
             "нет ни одной строки 'креатив-приёмка: вкладка …' — verifyCreative не отработал"
    else
        CONTENT_FOUND="$(printf '%s\n' "$TAB_LINES" | grep -oE 'из них контента [0-9]+' | grep -oE '[0-9]+' | sort -n | tail -1)"
        if [ -n "$CONTENT_FOUND" ] && [ "$CONTENT_FOUND" -ge 1 ]; then
            pass "контент виден во вкладках креатива" \
                 "$(printf '%s\n' "$TAB_LINES" | grep -F "контента $CONTENT_FOUND" | head -1 | trim)"
        else
            fail "контент виден во вкладках креатива" \
                 "вкладки собраны, но контента в них 0: $(printf '%s\n' "$TAB_LINES" | head -1 | trim)"
        fi
    fi
fi

# ── Кольцо: публикации и backpressure ─────────────────────────────────────────
PUBLICATIONS="$(metric 'публикаций')"
BACKPRESSURE="$(metric 'отказов по backpressure')"
TICKS="$(metric 'шина: тиков')"
# Порог «публикаций» нельзя брать с потолка: тест гасит игру сам, и число тиков у него
# в руках. Честная проверка — каждый тик, который насчитала шина, дошёл до кольца
# (запись TICK на тик), с допуском на тик в полёте на момент остановки.
TICK_TOLERANCE="${WM_TICK_TOLERANCE:-5}"
if [ -z "$PUBLICATIONS" ]; then
    fail "публикации в кольцо ядра" "нет итоговой строки 'публикаций N' — не сработал shutdown-hook загрузчика"
elif [ -z "$TICKS" ]; then
    fail "публикации в кольцо ядра: $PUBLICATIONS" "в итоговой строке нет 'шина: тиков N' — не с чем сверить"
elif [ "$TICKS" -lt 20 ]; then
    fail "публикации в кольцо ядра: $PUBLICATIONS" "шина насчитала всего $TICKS тиков (нужно ≥20) — игра почти не тикала"
elif [ "$PUBLICATIONS" -ge $((TICKS - TICK_TOLERANCE)) ]; then
    pass "публикации в кольцо ядра: $PUBLICATIONS при $TICKS тиках" "каждый тик дошёл до кольца (допуск $TICK_TOLERANCE)"
else
    fail "публикации в кольцо ядра: $PUBLICATIONS при $TICKS тиках" \
         "потеряно $((TICKS - PUBLICATIONS)) тиков: запись TICK не дошла до ядра"
fi
if [ "${BACKPRESSURE:-x}" = "0" ]; then
    pass "отказов по backpressure: 0"
elif [ -n "$BACKPRESSURE" ]; then
    fail "отказов по backpressure: $BACKPRESSURE" "кольцо переполнялось: потребитель не успевает за тиком"
else
    fail "отказов по backpressure" "счётчик не найден в логе"
fi

if [ "$MODE" = "stack-overflow" ]; then
    # Ядро отличает переполнение стека от прочих SIGSEGV/SIGBUS (сверяет si_addr с адресом
    # сторожа) и обязано назвать это в двух местах: в статусе мода при загрузке и в строке
    # выключения. Проверяем оба, чтобы «переполнение» не потерялось при смене формулировок.
    STATUS_LINE="$(first_line 'причина: wm_init упал: переполнение стека')"
    if found_re 'причина: wm_init упал: переполнение стека'; then
        pass "статус мода: переполнение стека" "$STATUS_LINE"
    else
        fail "статус мода: переполнение стека" \
             "нет 'причина: wm_init упал: переполнение стека'; в логе: $(first_line 'wm_init упал')"
    fi
    if found "выключен: wm_init упал: переполнение стека"; then
        pass "ядро выключило мод с причиной «переполнение стека»" "$(first_line 'выключен: wm_init упал')"
    else
        fail "ядро выключило мод с причиной «переполнение стека»" \
             "нет строки 'выключен: wm_init упал: переполнение стека'"
    fi
    if found_re 'арена|arena|поврежд'; then
        fail "падение именно стека, не памяти" \
             "в логе есть сообщение об арене/повреждении памяти: $(first_line 'арена|arena|поврежд')"
    else
        pass "падение именно стека, не памяти" "сообщений об арене/повреждении памяти в логе нет"
    fi
fi

if [ -n "$EXPECT_SIGNAL" ]; then
    # Сосед по каталогу модов должен продолжать работать ПОСЛЕ отказа: иначе «изоляция» —
    # это только красивая строка в логе.
    FAULT_LINE="$(grep -anF 'wm_init упал' "$CLIENT" 2>/dev/null | head -1 | cut -d: -f1)"
    [ -n "$FAULT_LINE" ] || FAULT_LINE="$(grep -anF 'wm_init упал' "$CORE" 2>/dev/null | head -1 | cut -d: -f1)"
    LAST_TICK_LINE="$(grep -anF 'livetest: тиков' "$CLIENT" 2>/dev/null | tail -1 | cut -d: -f1)"
    [ -n "$LAST_TICK_LINE" ] || LAST_TICK_LINE="$(grep -anF 'livetest: тиков' "$CORE" 2>/dev/null | tail -1 | cut -d: -f1)"
    if [ -n "$FAULT_LINE" ] && [ -n "$LAST_TICK_LINE" ] && [ "$LAST_TICK_LINE" -gt "$FAULT_LINE" ]; then
        pass "сосед тикает после отказа" \
             "отказ на строке $FAULT_LINE, последний тик мода — на строке $LAST_TICK_LINE: $(last_line 'livetest: тиков')"
    elif [ -z "$FAULT_LINE" ]; then
        fail "сосед тикает после отказа" "нет строки отказа — проверять нечего"
    else
        fail "сосед тикает после отказа" "после отказа не было ни одного тика соседнего мода"
    fi
fi

# ── FAULT и живучесть ─────────────────────────────────────────────────────────
FAULTS=$(count_re 'FAULT')
FAULTS=${FAULTS:-0}
if [ -n "$EXPECT_SIGNAL" ]; then
    if [ "$FAULTS" -ge 1 ]; then
        pass "FAULT зафиксирован для упавшего мода" "строк с FAULT: $FAULTS"
    else
        # Падение видно по 'wm_init упал'; отдельный FAULT — признак, что ядро ещё и в кольцо
        # об этом сообщило. Пока это не контракт, проверка идёт как замечание, а не как провал.
        echo "ЗАМЕЧАНИЕ: падение мода в wm_init не отмечено записью FAULT в кольце/логе"
    fi
elif [ "$FAULTS" -ne 0 ]; then
    fail "FAULT отсутствует" "в логе $FAULTS строк с FAULT"
else
    pass "FAULT отсутствует"
fi

CRASH_REPORTS=""
if [ -n "$GAME_DIR" ] && [ -d "$GAME_DIR/crash-reports" ]; then
    CRASH_REPORTS="$(find "$GAME_DIR/crash-reports" -name 'crash-*.txt' 2>/dev/null | head -3)"
fi

# Смерть процесса по сигналу — отдельный, самый частый вид регресса в живой игре:
# нативный код или мод роняет всю JVM, и в логе об этом нет ни исключения, ни сообщения.
SIGNAL=""
case "${EXIT_CODE:-}" in
    ''|*[!0-9]*) ;;
    *)
        if [ "$EXIT_CODE" -gt 128 ]; then
            case $((EXIT_CODE - 128)) in
                6) SIGNAL="SIGABRT" ;;
                9) SIGNAL="SIGKILL" ;;
                10) SIGNAL="SIGBUS" ;;
                11) SIGNAL="SIGSEGV" ;;
                15) SIGNAL="SIGTERM" ;;
                2) SIGNAL="SIGINT" ;;
                *) SIGNAL="сигнал $((EXIT_CODE - 128))" ;;
            esac
        fi
        ;;
esac
LAST_GAME_LINE="$(tail -n 20 "$CLIENT" 2>/dev/null | grep -v '^[[:space:]]*$' | tail -1 | trim)"

HARD_CRASH=0
if found "Segmentation fault"; then
    HARD_CRASH=1
fi
# SIGSEGV/SIGBUS допустим только как отбитый мод: ядро обязано назвать его в строке «wm_init упал».
if found "SIGSEGV" && ! found "wm_init упал"; then
    HARD_CRASH=1
fi

if [ -n "$SIGNAL" ] && [ "$SIGNAL" != "SIGTERM" ] && [ "$SIGNAL" != "SIGKILL" ] && [ "$SIGNAL" != "SIGINT" ]; then
    fail "процесс жив до конца прогона" \
         "процесс умер по сигналу $SIGNAL (код $EXIT_CODE); последняя строка лога: ${LAST_GAME_LINE:-<лог пуст>}"
elif [ -n "$SIGNAL" ] && [ "$STOPPED_BY_TEST" != "1" ]; then
    fail "процесс жив до конца прогона" \
         "процесс завершён сигналом $SIGNAL, но не тестом (код $EXIT_CODE)"
elif [ "$HARD_CRASH" = 1 ]; then
    fail "процесс жив до конца прогона" \
         "в логе есть SIGSEGV/Segmentation fault вне обработки падения мода; последняя строка: ${LAST_GAME_LINE:-<нет>}"
elif [ -n "$CRASH_REPORTS" ]; then
    fail "процесс жив до конца прогона" "Minecraft записал crash-report: $(echo "$CRASH_REPORTS" | head -1)"
elif [ "$STOPPED_BY_TEST" = "1" ]; then
    pass "процесс жив до конца прогона" "погашен тестом по SIGTERM, код $EXIT_CODE"
elif [ "$EXIT_CODE" = "0" ]; then
    pass "процесс жив до конца прогона" "завершился сам с кодом 0"
else
    fail "процесс жив до конца прогона" \
         "процесс завершился сам с кодом $EXIT_CODE до остановки тестом; последняя строка лога: ${LAST_GAME_LINE:-<лог пуст>}"
fi

if [ -n "$SHOT" ] && [ -f "$SHOT" ]; then
    pass "скриншот окна игры" "$SHOT"
elif [ -n "$SHOT_NOTE" ]; then
    echo "ЗАМЕЧАНИЕ: $SHOT_NOTE"
fi

echo "───────────────────────────────────────────────────────────────────────────"
printf 'ИТОГ %s: PASS %d, FAIL %d\n' "$MODE" "$PASSED" "$FAILED"
[ "$FAILED" -eq 0 ] || exit 1
exit 0
