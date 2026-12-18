#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: LicenseRef-WmLoader-1.0
#
# Пример из examples/mod собирается компилятором WrkMine и грузится настоящим ядром.
# Без компилятора — SKIP (77): пример проверяется целиком, а не наполовину.
set -u

wrkmine=""
stdlib=""
loader=""
examples=""
work=""

usage() {
    echo "usage: example_load.sh --wrkmine <bin> --stdlib <dir> --loader <bin> --examples <dir> --work <dir>"
    exit 2
}

while [ $# -gt 0 ]; do
    case "$1" in
        --wrkmine) wrkmine="$2"; shift 2 ;;
        --stdlib) stdlib="$2"; shift 2 ;;
        --loader) loader="$2"; shift 2 ;;
        --examples) examples="$2"; shift 2 ;;
        --work) work="$2"; shift 2 ;;
        *) usage ;;
    esac
done

[ -n "$loader" ] && [ -n "$examples" ] && [ -n "$work" ] || usage
if [ -z "$wrkmine" ] || [ ! -x "$wrkmine" ]; then
    echo "SKIP: компилятор WrkMine не найден (${wrkmine:-путь не задан}) — пример не собрать"
    exit 77
fi
if [ -n "$stdlib" ] && [ -d "$stdlib" ]; then
    export WRKMINE_STDLIB="$stdlib"
fi

rm -rf "$work/example" && mkdir -p "$work/example/mods/wmexample" || exit 1

if ! out=$("$wrkmine" build "$examples/mod" --out "$work/example/build" 2>&1); then
    echo "FAIL wrkmine build examples/mod"
    printf '%s\n' "$out"
    exit 1
fi
# Ядро ждёт мод каталогом: mods/<имя>/{libX.dylib, X.wmMeta}.
cp "$work/example/build/libWmExample.dylib" "$work/example/build/WmExample.wmMeta" \
    "$work/example/mods/wmexample/" || exit 1

if ! out=$("$loader" "$work/example/mods" 2>&1); then
    echo "FAIL загрузка примера"
    printf '%s\n' "$out"
    exit 1
fi
printf '%s\n' "$out" | sed 's/^/     /'
if printf '%s\n' "$out" | grep -q "пример загружен и выгружен"; then
    echo "ok   пример собран, загружен ядром и выгружен"
else
    echo "FAIL ядро не подтвердило загрузку примера"
    exit 1
fi
