#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Ночная сводка состояния: прогоняет check-all (без живой игры), собирает коммиты за сутки
# и складывает markdown-отчёт в artifacts капитана.
#
#   tools/nightly-report.sh                 обычный прогон
#   tools/nightly-report.sh --with-live     плюс tests/live/run.sh --all (открывает окно игры!)
#   tools/nightly-report.sh --quick         без пересборки
#
# Отчёт: <artifacts>/reports/nightly-<дата>.md

set -u

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root" || exit 2

artifacts="${WMLOADER_ARTIFACTS:-$HOME/.capy/artifacts/captain-wmloader}"
reports="$artifacts/reports"
today=$(date +%Y-%m-%d)
out="$reports/nightly-$today.md"
log="$reports/nightly-$today.log"
mkdir -p "$reports" || exit 2

check_args=()
with_live=0
for arg in "$@"; do
    case "$arg" in
        --quick) check_args+=(--quick) ;;
        --with-live) with_live=1 ;;
        -h|--help) sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "nightly-report: неизвестный аргумент $arg" >&2; exit 2 ;;
    esac
done

echo "nightly-report: check-all ${check_args[*]:-}"
bash "$root/tools/check-all.sh" "${check_args[@]}" >"$log" 2>&1
check_status=$?

# Таблица check-all — из лога, как есть (строки «имя итог детали»).
table=$(awk '/^проверка +итог/{flag=1} flag{print} /^check-all:/{if(flag) exit}' "$log" |
        sed '/^check-all:/d')
summary=$(grep -m1 '^check-all:' "$log")
[ -z "$summary" ] && summary="check-all: прогон завершился с кодом $check_status"

# Коммиты за сутки.
commits=$(git log --since="24 hours ago" --pretty='- `%h` %s (%an, %ad)' --date=short 2>/dev/null)
[ -z "$commits" ] && commits="- за сутки коммитов нет"
head_sha=$(git rev-parse --short HEAD 2>/dev/null || echo "нет")
branch=$(git rev-parse --abbrev-ref HEAD 2>/dev/null || echo "?")
dirty=$(git status --porcelain | wc -l | tr -d ' ')

# Живой прогон: только по флагу, он открывает окно игры.
live_line="- live: skip (по умолчанию; запускается только с --with-live)"
if [ "$with_live" -eq 1 ]; then
    if [ -x "$root/tests/live/run.sh" ]; then
        if "$root/tests/live/run.sh" --all >>"$log" 2>&1; then
            live_line="- live: ok (tests/live/run.sh --all)"
        else
            live_line="- live: FAIL (tests/live/run.sh --all, см. лог)"
        fi
    else
        live_line="- live: skip (нет tests/live/run.sh)"
    fi
fi

# Примеры: сколько selftest-ов зелёных (индикатор живого состояния дерева).
examples_ok=$(awk '/^selftest /{total++; if ($2=="ok") ok++} END{printf "%d из %d", ok, total}' "$log" 2>/dev/null)
[ -z "$examples_ok" ] || [ "$examples_ok" = "0 из 0" ] && examples_ok="нет строк selftest в прогоне"

# Числа стенда, если свежий TSV есть.
bench_line="- стенд: нет свежего прогона (tests/bench/run.sh)"
latest_tsv=$(ls -1t "$root/tests/bench/results"/*.tsv 2>/dev/null | head -1)
if [ -n "$latest_tsv" ]; then
    key_rows=$(grep -E '^(call_mod|load_[0-9]+_mods|ring_publish_64b)' "$latest_tsv" |
               awk -F'\t' '{printf "`%s` %.1f %s; ", $1, $3, $2}')
    bench_line="- стенд: ${key_rows:-см. ${latest_tsv#$root/}}($(basename "$latest_tsv"))"
fi

cat >"$out" <<EOF
# Ночная сводка WmLoader — $today

- ветка \`$branch\`, HEAD \`$head_sha\`, незакоммиченных путей: $dirty
- прогон: \`tools/check-all.sh ${check_args[*]:-}\` (без живой игры)
- сырой лог: \`nightly-$today.log\`

## Итог проверок

$summary

\`\`\`
$table
\`\`\`

## Коммиты за сутки

$commits

## Прочее

- примеров зелёных: $examples_ok
$live_line
$bench_line

## Известные ограничения

- живой запуск клиента не автоматизирован (открывает окно) — только \`--with-live\`;
- официальный \`26.3\` проверяется, если установлен в \`versions/\`; иначе берётся свежая полная версия;
- игровые Java-тесты требуют \`client.jar\` и в CI не гоняются;
- \`tools/run-client.sh\` — делегат к Gradle-задачам потока java.
EOF

echo "nightly-report: $out"
grep -m1 '^check-all:' "$log"
exit "$check_status"
