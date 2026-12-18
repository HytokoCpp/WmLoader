#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
# Пересборка всех тестовых модов и наполнение store для тестов ядра.
#
#   WRKMINE=/path/to/wrkmine WRKMINE_STDLIB=/path/to/stdlib WRKMINE_STORE=/path/to/store \
#       tests/fixtures/rebuild.sh <loader.dylib>
#
# <loader.dylib> нужен, чтобы подставить абсолютный путь в .wmLink пакета API.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
wrkmine=${WRKMINE:-wrkmine}
stdlib=${WRKMINE_STDLIB:-}
store=${WRKMINE_STORE:?нужен WRKMINE_STORE}
loader=${1:?нужен путь к libwmloader.dylib}
out=${WML_FIXTURE_OUT:-/tmp/wmlo3-build}

export WRKMINE_STDLIB="$stdlib"
export WRKMINE_STORE="$store"

echo "== зависимость com.wml.dep"
"$wrkmine" build "$here/deps/provider" --out "$out/fix-prov" --emit-llvm >/dev/null
mkdir -p "$store/com.wml.dep/1.0.0"
cp "$out/fix-prov/FeedMod.wmMeta" "$out/fix-prov/libFeedMod.dylib" "$store/com.wml.dep/1.0.0/"

echo "== пакет API org.wmloader.api (абсолютный путь к ядру в .wmLink)"
rm -rf "$out/api-src"
cp -R "$here/../../api/org.wmloader.api" "$out/api-src"
sed -i '' "s|@WMLOADER_LIB@|$loader|" "$out/api-src/org/wmloader/api/Wm.link" 2>/dev/null || true
sed -i '' "s|@WMLOADER_LIB@|$loader|" "$out/api-src/org/wmloader/api/Wm.wmLink"
# .wmLink фикстур ссылаются на ядро абсолютным путём — подставляем путь сборки.
while IFS= read -r wmlink; do
    sed -i '' "s|@WMLOADER_LIB@|$loader|" "$wmlink"
done < <(find "$here" -name "*.wmLink")
"$wrkmine" build "$out/api-src" --out "$out/fix-api" >/dev/null
mkdir -p "$store/org.wmloader.api/1.0.0"
cp "$out/fix-api/WmLoaderApi.wmMeta" "$out/fix-api/libWmLoaderApi.dylib" "$store/org.wmloader.api/1.0.0/"

echo "== тестовые моды (ядро соберёт их само, здесь — проверка компилируемости)"
for mod in retmod eventmod deps/consumer crashmod crashinit statemod bridgemod tickmod; do
    "$wrkmine" build "$here/$mod" --out "$out/fix-$(basename "$mod")" >/dev/null
    echo "   ok $mod"
done

echo "готово: store=$store, артефакты=$out"
