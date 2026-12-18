#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0

# Сквозной интеграционный тест WmLoader без Minecraft и Java (отчёт WMLO-5, §4).
#
#   T1  сборка исходника мода компилятором WrkMine → библиотека + .wmMeta
#   T2  повторная сборка попадает в кэш: «нечего пересобирать» и файлы не перезаписаны
#   T3  .wmMeta разбирается строго (WMTA/2, трейлер, полное потребление) и совпадает
#       с тем, что печатает `wrkmine meta --dump`
#   T5  расхождение abi_hash зависимости → WM4001 при проверке потребителя
#   T8  собранная библиотека грузится dlopen, все экспорты на месте
#   T9  вызовы C-ABI по фактической раскладке агрегатов (см. §4.3 отчёта)
#
# Код выхода 77 — компилятора WrkMine нет на машине (ctest пометит SKIP).
# Моды-фикстуры копируются в рабочий каталог: репозиторий теста не портится.
set -u

wrkmine=""
stdlib=""
abi_probe=""
meta_check=""
mods=""
work=""

usage() {
    echo "usage: run.sh --wrkmine <bin> --stdlib <dir> --abi-probe <bin> --meta-check <bin>"
    echo "              --mods <dir> --work <dir>"
    exit 2
}

while [ $# -gt 0 ]; do
    case "$1" in
        --wrkmine) wrkmine="$2"; shift 2 ;;
        --stdlib) stdlib="$2"; shift 2 ;;
        --abi-probe) abi_probe="$2"; shift 2 ;;
        --meta-check) meta_check="$2"; shift 2 ;;
        --mods) mods="$2"; shift 2 ;;
        --work) work="$2"; shift 2 ;;
        *) usage ;;
    esac
done

[ -n "$abi_probe" ] && [ -n "$meta_check" ] && [ -n "$mods" ] && [ -n "$work" ] || usage

# Без компилятора тест не «падает», а пропускается: ctest видит код 77 → SKIP.
if [ -z "$wrkmine" ] || [ ! -x "$wrkmine" ]; then
    echo "SKIP: компилятор WrkMine не найден (${wrkmine:-путь не задан}) — интеграция не запускается"
    echo "      задайте -DWMLOADER_WRKMINE_BIN=/path/to/wrkmine"
    exit 77
fi

version=$("$wrkmine" --version 2>&1 | head -1)
echo "wrkmine: $version"
# Фикстуры собираем компилятором ожидаемой версии: промежуточные состояния рабочего дерева
# могут выпускать формат, которого ещё нет в контракте (WMTA/4 успел побывать в дереве).
expected="${WRKMINE_EXPECTED:-1.1}"
if ! printf '%s' "$version" | grep -Eq "[Ww]rk[Mm]ine v?${expected}\."; then
    echo "FAIL: ожидался компилятор WrkMine ${expected}.x (тег), получено: $version"
    echo "      сборка модов чужим форматом бессмысленна: поставьте WRKMINE_BIN на собранный тег"
    echo "      или переопределите ожидание через WRKMINE_EXPECTED"
    exit 1
fi
echo "версия совпадает с ожидаемой: ${expected}.x"
if [ -n "$stdlib" ] && [ -d "$stdlib" ]; then
    export WRKMINE_STDLIB="$stdlib"
fi

pass=0
fail=0
ok() { echo "ok   $1"; pass=$((pass + 1)); }
bad() { echo "FAIL $1"; shift; printf '     %s\n' "$@" 2>/dev/null; fail=$((fail + 1)); }
# mtime с долями секунды: BSD stat на macOS, GNU stat на Linux.
mtimes() {
    for f in "$@"; do
        if /usr/bin/stat -f "%Fm" "$f" >/dev/null 2>&1; then
            /usr/bin/stat -f "%Fm" "$f"
        else
            stat -c "%.9Y" "$f"
        fi
    done | tr '\n' ' '
}

rm -rf "$work"
mkdir -p "$work/src" "$work/out" "$work/store" || exit 1
export WRKMINE_STORE="$work/store"

echo
echo "== T1: сборка исходника мода"
cp -R "$mods/abi_probe" "$work/src/abi_probe" || exit 1
if out=$("$wrkmine" build "$work/src/abi_probe" --out "$work/out/abi_probe" --emit-llvm 2>&1); then
    ok "wrkmine build вернул 0"
else
    bad "wrkmine build упал" "$out"
    echo "integration: $pass ok, $fail fail"
    exit 1
fi
lib="$work/out/abi_probe/libProbeMod.dylib"
meta="$work/out/abi_probe/ProbeMod.wmMeta"
object="$work/out/abi_probe/ProbeMod.o"
cache="$work/out/abi_probe/.wrkbuild/cache.index"
for artefact in "$lib" "$meta" "$object" "$cache"; do
    if [ -f "$artefact" ]; then ok "артефакт $(basename "$artefact")"; else bad "нет артефакта $artefact"; fi
done
if [ -f "$lib" ] && file "$lib" | grep -q 'Mach-O'; then
    ok "libProbeMod.dylib — Mach-O"
else
    bad "libProbeMod.dylib не является Mach-O" "$(file "$lib" 2>/dev/null)"
fi
# В выводе сборки должна быть abi-хеш-строка: по ней ядро решает, грузить ли кэш.
if printf '%s\n' "$out" | grep -q 'abi blake3:'; then
    ok "сборка напечатала abi_hash"
else
    bad "в выводе сборки нет abi_hash" "$out"
fi

echo
echo "== T2: попадание в кэш"
before=$(mtimes "$lib" "$meta" "$object" "$cache")
if out=$("$wrkmine" build "$work/src/abi_probe" --out "$work/out/abi_probe" --emit-llvm 2>&1); then
    if printf '%s\n' "$out" | grep -q 'нечего пересобирать'; then
        ok "повторный build сообщил «нечего пересобирать»"
    else
        bad "повторный build не сообщил о пропуске" "$out"
    fi
else
    bad "повторный build вернул не-0" "$out"
fi
after=$(mtimes "$lib" "$meta" "$object" "$cache")
if [ "$before" = "$after" ]; then
    ok "артефакты не перезаписаны (mtime совпал)"
else
    bad "кэш сработал, но артефакты перезаписаны" "до:  $before" "после: $after"
fi
if printf '%s\n' "$out" | grep -q "ProbeMod"; then
    ok "причина пропуска названа (ProbeMod)"
else
    bad "причина пропуска не названа" "$out"
fi

echo
echo "== T3: строгий разбор .wmMeta и сверка с компилятором"
if ours=$("$meta_check" "$meta" 2>&1); then
    fmt=$(printf '%s\n' "$ours" | sed -n 's/^format=//p')
    case "$fmt" in
        WMTA/2|WMTA/3) ok "формат $fmt" ;;
        *) bad "неизвестный формат меты: ${fmt:-нет}" "$ours" ;;
    esac
    if printf '%s\n' "$ours" | grep -q '^library=libProbeMod.dylib$'; then
        ok "library указывает на собранную библиотеку"
    else
        bad "library не совпадает с файлом" "$ours"
    fi
    if printf '%s\n' "$ours" | grep -q '^trailer=ok$'; then
        ok "трейлер abi_hash проверен"
    else
        bad "трейлер не проверен" "$ours"
    fi
    # Смещения сверяем независимо от парсера: берём байты по вычисленному смещению
    # системным od и сравниваем с тем, что напечатал парсер.
    offset_abi=$(printf '%s\n' "$ours" | sed -n 's/^offset\.abi=//p')
    offset_bin=$(printf '%s\n' "$ours" | sed -n 's/^offset\.binary=//p')
    abi_hex=$(printf '%s\n' "$ours" | sed -n 's/^abi=//p')
    bin_hex=$(printf '%s\n' "$ours" | sed -n 's/^binary=//p')
    file_abi=$(od -An -tx1 -j "${offset_abi:-0}" -N 32 "$meta" | tr -d ' \n')
    file_bin=$(od -An -tx1 -j "${offset_bin:-0}" -N 32 "$meta" | tr -d ' \n')
    if [ -n "$offset_abi" ] && [ "$file_abi" = "$abi_hex" ] && [ "$file_bin" = "$bin_hex" ]; then
        ok "смещения шапки: abi@$offset_abi, binary@$offset_bin совпали с байтами файла"
    else
        bad "смещения шапки не совпали с байтами файла" \
            "abi@${offset_abi:-?} файл=$file_abi парсер=$abi_hex" \
            "binary@${offset_bin:-?} файл=$file_bin парсер=$bin_hex"
    fi
    if printf '%s\n' "$ours" | grep -q '^aggregates_by_pointer=yes$'; then
        ok "флаг ABI: агрегаты передаются указателем"
    else
        bad "в мете нет бита aggregates-by-pointer" "$ours"
    fi
    our_abi=$(printf '%s\n' "$ours" | sed -n 's/^abi=//p')
    if dump=$("$wrkmine" meta --dump "$meta" 2>&1); then
        their_abi=$(printf '%s\n' "$dump" | sed -n 's/.*abi blake3:\([0-9a-f]*\).*/\1/p' | head -1)
        their_compiler=$(printf '%s\n' "$dump" | sed -n 's/.*compiler=\([0-9.]*\).*/\1/p' | head -1)
        our_compiler=$(printf '%s\n' "$ours" | sed -n 's/^compiler=//p')
        if [ -n "$their_compiler" ] && [ "$our_compiler" = "$their_compiler" ]; then
            ok "compiler=$their_compiler совпал с компилятором"
        else
            bad "версия компилятора расходится" "наш: ${our_compiler:-нет}" "их:  ${their_compiler:-нет}"
        fi
        if [ -n "$our_abi" ] && [ -n "$their_abi" ] &&
           [ "$(printf '%s' "$our_abi" | cut -c1-12)" = "$their_abi" ]; then
            ok "abi_hash совпал с wrkmine meta --dump: ${their_abi}…"
        else
            bad "abi_hash расходится с компилятором" "наш:   ${our_abi:-нет}" "их:    ${their_abi:-нет}"
        fi
    else
        bad "wrkmine meta --dump упал" "$dump"
    fi
else
    bad "валидная мета отвергнута нашим парсером" "$ours"
    our_abi=""
fi

echo
echo "== T5: расхождение abi_hash зависимости → WM4001"
cp -R "$mods/dep_pair" "$work/src/dep_pair" || exit 1
provider="$work/src/dep_pair/provider"
consumer="$work/src/dep_pair/consumer"
feeder="$provider/org/wmlo/hotpass/Feeder.wmClass"
if out=$("$wrkmine" build "$provider" --out "$work/out/provider" 2>&1); then
    ok "провайдер собран"
else
    bad "провайдер не собрался" "$out"
fi
mkdir -p "$work/store/org.wmlo.hotpass/1.0.0"
cp "$work/out/provider/HotPass.wmMeta" "$work/out/provider/libHotPass.dylib" \
    "$work/store/org.wmlo.hotpass/1.0.0/" || bad "не удалось положить провайдера в store"
if out=$("$wrkmine" build "$consumer" --out "$work/out/consumer" 2>&1); then
    ok "потребитель собран против провайдера из store"
else
    bad "потребитель не собрался" "$out"
fi
if out=$("$wrkmine" host "$work/out/consumer" 2>&1); then
    ok "host загрузил потребителя с совпадающим abi"
else
    bad "host отказал на совпадающем abi" "$out"
fi
sed -i '' 's/pub fun rate(x: f64) -> f64 {/pub fun rate(x: f64, k: f64) -> f64 {/' "$feeder"
sed -i '' 's/return x \* gain/return x * gain + k/' "$feeder"
if out=$("$wrkmine" build "$provider" --out "$work/out/provider" 2>&1); then
    ok "провайдер пересобран с изменённой pub-сигнатурой"
else
    bad "провайдер не пересобрался после правки сигнатуры" "$out"
fi
if printf '%s\n' "$out" | grep -q 'abi_hash изменился'; then
    ok "компилятор увидел смену abi_hash"
else
    bad "смена pub-сигнатуры не сдвинула abi_hash" "$out"
fi
cp "$work/out/provider/HotPass.wmMeta" "$work/out/provider/libHotPass.dylib" \
    "$work/store/org.wmlo.hotpass/1.0.0/"
out=$("$wrkmine" host "$work/out/consumer" 2>&1)
rc=$?
if [ "$rc" -eq 1 ] && printf '%s\n' "$out" | grep -q 'WM4001'; then
    ok "host отказал с WM4001: $(printf '%s\n' "$out" | head -1)"
else
    bad "расхождение abi_hash не поймано" "rc=$rc" "$out"
fi
if printf '%s\n' "$out" | grep -q 'WM4001: ABI-хеш'; then
    ok "отказ назвал пакет и хеши"
else
    bad "в отказе нет деталей по abi_hash" "$out"
fi

echo
echo "== T8: dlopen и экспорты"
if out=$("$abi_probe" check "$lib" 2>&1); then
    ok "все экспорты найдены ($(printf '%s\n' "$out" | grep -c '^T8 ') символов)"
else
    bad "не все экспорты найдены" "$out"
fi
missing=$(printf '%s\n' "$out" | grep -c 'НЕТ$')
if [ "$missing" -eq 0 ]; then
    ok "ни одного отсутствующего символа"
else
    bad "отсутствует символов: $missing" "$out"
fi

echo
echo "== T9: C-ABI по фактической раскладке"
ir="$work/out/abi_probe/ProbeMod.ll"
# Раскладку берём из IR, а не из головы: агрегат обязан идти указателем (C-совместимо),
# передача по значению — регресс, который тест обязан поймать (отчёт §4.3).
sig=$(sed -n 's/^define i32 @"wm\$org\.wmlo\.probe\$Probe\$sumSmall"(ptr %0, \(.*\)) {.*/\1/p' "$ir" | head -1)
if [ -z "$sig" ]; then
    bad "в IR не найдена подпись sumSmall" "$(grep -c 'define' "$ir" 2>/dev/null)"
elif printf '%s' "$sig" | grep -q '^ptr %1'; then
    ok "IR: агрегаты передаются указателем (C-совместимая раскладка)"
elif printf '%s' "$sig" | grep -q '%wm\.org\.wmlo\.probe\.Small'; then
    bad "IR: агрегат передан по значению — C-ABI несовместим (отчёт §4.3)" "sumSmall(ptr %0, $sig)"
else
    bad "IR: неизвестная раскладка параметров sumSmall" "$sig"
fi
out=$("$abi_probe" call "$lib" 2>&1)
rc=$?
printf '%s\n' "$out" | sed 's/^/     /'
if [ "$rc" -eq 0 ]; then
    ok "матрица вызовов сошлась"
else
    bad "расхождение в матрице C-ABI" "$out"
fi

echo
echo "integration: $pass ok, $fail fail"
[ "$fail" -eq 0 ]
