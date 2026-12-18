#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# selftest примера hello-block: собирает мод текущим wrkmine, кладёт
# lib/meta в тестовый mods/ и грузит настоящим нативным ядром WmLoader.
# Если собраны классы Java-части (java/out/main), дополнительно компилируется
# провайдер контента — та половина, что кладёт блок и предмет в реестры игры.
#
#   ./selftest.sh              код 0 — мод собран, загружен ядром, лог на месте
#   WMLOADER_WORK=/tmp/x ./selftest.sh

set -u
here=$(cd "$(dirname "$0")" && pwd)
source "$here/../harness/selftest-common.sh"

wml_prepare "hello-block"
rm -rf "$wml_work/build" "$wml_work/mods" "$wml_work/log"
mkdir -p "$wml_work/mods/hello-block" || wml_die "нет каталога mods"

wml_build_mod "$here/mod" "$wml_work/build"

lib="$wml_work/build/libHelloBlock.dylib"
meta="$wml_work/build/HelloBlock.wmMeta"
[ -f "$lib" ] || wml_die "нет $lib"
[ -f "$meta" ] || wml_die "нет $meta"
wml_ok "артефакты: libHelloBlock.dylib + HelloBlock.wmMeta"

cp "$lib" "$meta" "$wml_work/mods/hello-block/" || wml_die "не удалось положить мод в mods/"

if ! "$wml_host" "$wml_work/mods" >"$wml_work/log" 2>&1; then
    cat "$wml_work/log"
    wml_die "ядро не загрузило мод"
fi
sed 's/^/   /' "$wml_work/log"

grep -q 'мод hello-block 1.0.0  status=0' "$wml_work/log" ||
    wml_die "ядро не подтвердило загрузку мода hello-block"
wml_ok "ядро загрузило мод hello-block (status=0)"

grep -q 'hello-block: объявляю блок wmhello:glow_cube и предмет wmhello:glow_dust' "$wml_work/log" ||
    wml_die "в логе нет объявления блока и предмета"
wml_ok "лог мода: объявление блока и предмета"

grep -q 'net.wmloader.examples.helloblock.HelloBlockContent' "$wml_work/log" ||
    wml_die "в логе нет имени Java-провайдера"
wml_ok "лог мода: назван Java-провайдер контента"

grep -q 'hello-block: выгружен' "$wml_work/log" ||
    wml_die "wm_unload не позвал withdraw"
wml_ok "wm_unload вызвал withdraw"

# Java-половина: провайдер контента компилируется против нашего jar.
# Классы Java-части собирает свой поток; если их ещё нет (или пакет registry
# сейчас пересобирается), это не провал мода — печатаем SKIP с причиной.
java_main="$wml_repo/java/out/main"
if [ ! -f "$java_main/net/wmloader/registry/RegistryBridge.class" ]; then
    echo "SKIP Java-провайдер: нет $java_main/net/wmloader/registry/RegistryBridge.class"
    echo "     (соберите java/build.sh; классы java/** ведёт свой поток)"
elif mkdir -p "$wml_work/classes" &&
     javac --release 25 -cp "$java_main" -d "$wml_work/classes" \
           "$here/java/net/wmloader/examples/helloblock/HelloBlockContent.java" \
           >"$wml_work/javac.log" 2>&1; then
    wml_ok "Java-провайдер скомпилирован: $(cd "$wml_work/classes" && find . -name '*.class' | wc -l | tr -d ' ') класс(ов)"
else
    cat "$wml_work/javac.log" >&2
    wml_die "Java-провайдер не компилируется против java/out/main"
fi

echo
echo "hello-block: мод собран, загружен ядром и выгружен"
