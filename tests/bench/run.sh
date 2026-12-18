#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Запуск стенда: готовит моды (один реальный мод для wml_call, десять копий для цикла
# загрузки), снимает числа, кладёт TSV в tests/bench/results/<дата>.tsv и печатает
# markdown-таблицу. Окно игры не открывается, Java-клиент не участвует.
set -u

root="$(cd "$(dirname "$0")/../.." && pwd)"
bench="${WMLOADER_BENCH:-$root/build/check-all/tests/wmlo_bench}"
[ -x "$bench" ] || bench="$root/build/tests/wmlo_bench"
wrkmine="${WRKMINE_BIN:-$(command -v wrkmine 2>/dev/null || true)}"
[ -z "$wrkmine" ] && [ -x "$HOME/Documents/WrkMine/build/wrkmine" ] && wrkmine="$HOME/Documents/WrkMine/build/wrkmine"
[ -z "${WRKMINE_STDLIB:-}" ] && [ -d "$HOME/Documents/WrkMine/stdlib" ] && export WRKMINE_STDLIB="$HOME/Documents/WrkMine/stdlib"

if [ ! -x "$bench" ]; then
    echo "bench: нет собранного wmlo_bench (соберите -DWMLOADER_BUILD_NATIVE=ON)" >&2
    exit 2
fi

work="${WMLOADER_BENCH_WORK:-$(mktemp -d /tmp/wmlo-bench.XXXXXX)}"
mods="$work/mods"
mods10="$work/mods10"
rm -rf "$mods" "$mods10" && mkdir -p "$mods/abi_probe" || exit 1

if [ -n "$wrkmine" ] && [ -x "$wrkmine" ]; then
    if "$wrkmine" build "$root/tests/mods/abi_probe" --out "$work/build" >"$work/build.log" 2>&1; then
        cp "$work/build"/*.dylib "$work/build"/*.wmMeta "$mods/abi_probe/" 2>/dev/null
        # десять копий одного мода: цикл «загрузка набора из кэша» без сборки
        mkdir -p "$mods10"
        i=1
        while [ "$i" -le 10 ]; do
            mkdir -p "$mods10/mod$i"
            cp "$work/build"/*.dylib "$work/build"/*.wmMeta "$mods10/mod$i/" 2>/dev/null
            i=$((i + 1))
        done
    else
        echo "bench: тестовый мод не собрался, call_mod и load_* будут пропущены" >&2
        tail -3 "$work/build.log" >&2
    fi
else
    echo "bench: компилятор WrkMine не найден — меряем только кольцо и события" >&2
fi

results="$root/tests/bench/results"
mkdir -p "$results"
stamp=$(date +%Y-%m-%d)
tsv="$results/$stamp.tsv"
markdown="$work/table.md"

args=(--mods "$mods" --mods10 "$mods10" --tsv "$tsv" --markdown "$markdown")
[ "${1:-}" = "--iterations" ] && args+=(--iterations "$2")

"$bench" "${args[@]}" | tee "$work/run.log"
rc=${PIPESTATUS[0]}

echo
echo "== markdown"
cat "$markdown" 2>/dev/null
echo
echo "TSV: ${tsv#$root/}"
[ "$rc" -eq 0 ] || { echo "bench: провал (${work}/run.log)" >&2; exit 1; }
