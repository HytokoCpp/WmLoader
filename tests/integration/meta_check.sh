#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0

# Строгость парсера WMTA/2 без компилятора (отчёт WMLO-5, §4.1 T3, §4.5).
#
# Фикстуры строит wmlo_meta_fixture по формату src/meta.cpp WrkMine. Проверяем, что
# wmlo_meta_check принимает валидный файл и отказывает каждому испорченному — включая
# усечённые: `wrkmine meta --dump` такие принимает молча (проверено, отчёт §4.5), и это
# ровно та дыра, которую загрузчик не должен повторить.
set -u

fixture=""
checker=""
work=""

usage() {
    echo "usage: meta_check.sh --fixture <wmlo_meta_fixture> --meta-check <wmlo_meta_check> --work <dir>"
    exit 2
}

while [ $# -gt 0 ]; do
    case "$1" in
        --fixture) fixture="$2"; shift 2 ;;
        --meta-check) checker="$2"; shift 2 ;;
        --work) work="$2"; shift 2 ;;
        *) usage ;;
    esac
done

[ -n "$fixture" ] && [ -n "$checker" ] && [ -n "$work" ] || usage
[ -x "$fixture" ] || { echo "FAIL нет генератора фикстур: $fixture"; exit 1; }
[ -x "$checker" ] || { echo "FAIL нет проверяющего: $checker"; exit 1; }

pass=0
fail=0
ok() { echo "ok   $1"; pass=$((pass + 1)); }
bad() { echo "FAIL $1"; shift; printf '     %s\n' "$@"; fail=$((fail + 1)); }

rm -rf "$work/meta"; mkdir -p "$work/meta" || exit 1
dir="$work/meta"

echo "== валидная фикстура принимается"
"$fixture" valid "$dir/valid.wmMeta" >/dev/null || bad "генератор фикстур не отработал"
if out=$("$checker" "$dir/valid.wmMeta" 2>&1); then
    if printf '%s\n' "$out" | grep -q '^trailer=ok$' &&
       printf '%s\n' "$out" | grep -q '^format=WMTA/3$' &&
       printf '%s\n' "$out" | grep -q '^mod=FixtureMod$' &&
       printf '%s\n' "$out" | grep -q '^library=libFixtureMod.dylib$' &&
       printf '%s\n' "$out" | grep -q '^package=org.wmlo.fixture 1.0.0$' &&
       printf '%s\n' "$out" | grep -q '^types=1$' &&
       printf '%s\n' "$out" | grep -q '^resolved=1$'; then
        ok "валидная мета WMTA/3 разобрана полностью (заголовок, 9 таблиц, трейлер)"
    else
        bad "валидная мета разобрана неверно" "$out"
    fi
else
    bad "валидная мета отвергнута" "$out"
fi

echo
echo "== мета старого формата WMTA/2 тоже принимается (см. предупреждение ниже)"
"$fixture" valid2 "$dir/valid2.wmMeta" >/dev/null || bad "генератор фикстуры valid2"
if out=$("$checker" "$dir/valid2.wmMeta" 2>&1); then
    if printf '%s\n' "$out" | grep -q '^format=WMTA/2$' &&
       printf '%s\n' "$out" | grep -q '^trailer=ok$'; then
        ok "WMTA/2 разобран (обратная совместимость формата)"
    else
        bad "WMTA/2 разобран неверно" "$out"
    fi
else
    bad "WMTA/2 отвергнут" "$out"
fi

echo
echo "== испорченные меты отвергаются с кодом WM4001"
for mode in magic format format4 trailer extrab flags0; do
    file="$dir/$mode.wmMeta"
    "$fixture" "$mode" "$file" >/dev/null || bad "генератор фикстуры $mode"
    out=$("$checker" "$file" 2>&1)
    rc=$?
    if [ "$rc" -eq 1 ] && printf '%s\n' "$out" | grep -q 'WM4001'; then
        ok "$mode → отказ: $(printf '%s\n' "$out" | head -1)"
    else
        bad "$mode не отвергнут" "rc=$rc" "$out"
    fi
done

echo
echo "== неизвестная версия формата: отказ называет поддерживаемые"
"$fixture" format4 "$dir/format4.wmMeta" >/dev/null 2>&1 || true
out=$("$checker" "$dir/format4.wmMeta" 2>&1)
if printf '%s\n' "$out" | grep -qE 'неподдерживаемая версия формата: 4.*поддерживаются 3.*2'; then
    ok "fmt=4 → отказ с перечнем поддерживаемых версий"
else
    bad "fmt=4: отказ без перечня версий" "$out"
fi

echo
echo "== бит 1 в flags: native-маркер в funcs читается"
"$fixture" flags2 "$dir/flags2.wmMeta" >/dev/null 2>&1 || bad "генератор фикстуры flags2"
if out=$("$checker" "$dir/flags2.wmMeta" 2>&1); then
    if printf '%s\n' "$out" | grep -q '^funcs_extended=yes$' &&
       printf '%s\n' "$out" | grep -q '^func\[0\]\.kind=1$' &&
       printf '%s\n' "$out" | grep -q '^func\[0\]\.c_symbol=thermo_read$' &&
       printf '%s\n' "$out" | grep -q '^func\[0\]\.library=thermo$'; then
        ok "kind/cSymbol/library доступны, файл с битом 1 читается"
    else
        bad "хвост native-маркера разобран неверно" "$out"
    fi
else
    bad "файл с битом 1 отвергнут" "$out"
fi
plain=$("$checker" "$dir/valid.wmMeta" 2>&1)
if printf '%s\n' "$plain" | grep -q '^funcs_extended=no$'; then
    ok "файл без бита 1 читается как раньше (хвоста нет)"
else
    bad "файл без бита 1 разобран не так, как раньше" "$plain"
fi

echo
echo "== устаревший ABI отвергается по флагу aggregates-by-pointer"
out=$("$checker" "$dir/flags0.wmMeta" 2>&1)
rc=$?
if [ "$rc" -eq 1 ] && printf '%s\n' "$out" | grep -q 'aggregates-by-pointer'; then
    ok "flags без бита aggregates-by-pointer → отказ"
else
    bad "мета без бита aggregates-by-pointer принята" "rc=$rc" "$out"
fi

echo
echo "== WMTA/2 читается с предупреждением"
if out=$("$checker" "$dir/valid2.wmMeta" 2>&1); then
    if printf '%s\n' "$out" | grep -q '^warning=WMTA/2'; then
        ok "WMTA/2: разобран, предупреждение о старом формате есть"
    else
        bad "WMTA/2: нет предупреждения" "$out"
    fi
else
    bad "WMTA/2 отвергнут" "$out"
fi

echo
echo "== усечённые меты отвергаются на любой длине"
"$fixture" valid "$dir/valid.wmMeta" >/dev/null
total=$(wc -c < "$dir/valid.wmMeta" | tr -d ' ')
for length in 4 12 20 60 120 200 400 1000; do
    if [ "$length" -ge "$total" ]; then continue; fi
    file="$dir/trunc_$length.wmMeta"
    "$fixture" "truncate:$length" "$file" >/dev/null || { bad "генератор truncate:$length"; continue; }
    out=$("$checker" "$file" 2>&1)
    rc=$?
    if [ "$rc" -eq 1 ] && printf '%s\n' "$out" | grep -q 'WM4001'; then
        ok "truncate:$length → отказ"
    else
        bad "усечённая мета ($length байт) принята" "rc=$rc" "$out"
    fi
done

echo
echo "meta_check: $pass ok, $fail fail"
[ "$fail" -eq 0 ]
