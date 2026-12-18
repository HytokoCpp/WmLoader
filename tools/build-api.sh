#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Сборка пакета API `org.wmloader.api` — того, на который ссылаются моды
# (`requires org.wmloader.api 1.0` + `use org.wmloader.api -> Wm`).
#
#   tools/build-api.sh                    собрать в build/api и (если есть dist) положить туда
#   tools/build-api.sh --out <dir>        свой каталог вывода
#   tools/build-api.sh --loader <path>    путь к libwmloader.dylib для @WMLOADER_LIB@
#
# Компилятор — снимок тега (~/Documents/wrk-tags/v1.1.4 или новее), не рабочее дерево:
# иначе в .wmMeta попадут промежуточные форматы. Пакет пересобирается компилятором ≥ 1.1.2,
# иначе в `funcs` нет native-маркеров (бит 1) и вызовы моста из мода не работают.

set -u

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root" || exit 2

out="build/api"
loader=""
while [ $# -gt 0 ]; do
    case "$1" in
        --out) out="${2:-build/api}"; shift 2 ;;
        --loader) loader="${2:-}"; shift 2 ;;
        -h|--help) sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "build-api: неизвестный аргумент $1" >&2; exit 2 ;;
    esac
done

wrkmine="${WRKMINE_BIN:-$(command -v wrkmine 2>/dev/null || true)}"
if [ -z "$wrkmine" ]; then
    wrkmine=$(ls -1d "$HOME/Documents/wrk-tags"/*/bin/wrkmine 2>/dev/null | sort -V | tail -1)
fi
[ -n "$wrkmine" ] && [ -x "$wrkmine" ] || {
    echo "build-api: нет компилятора WrkMine (WRKMINE_BIN или ~/Documents/wrk-tags/*/bin/wrkmine)" >&2
    exit 2
}
if [ -z "${WRKMINE_STDLIB:-}" ]; then
    tag_root=$(dirname "$(dirname "$wrkmine")")
    [ -d "$tag_root/stdlib" ] && export WRKMINE_STDLIB="$tag_root/stdlib"
fi

version_line=$("$wrkmine" --version 2>&1 | head -1)
echo "build-api: компилятор $version_line"
case "$version_line" in
    *[Ww]rk[Mm]ine*v?1.1.*|*[Ww]rk[Mm]ine*v?1.*) : ;;
    *) echo "build-api: ожидался WrkMine 1.1.x (тег) — пакет API соберётся чужим форматом" >&2 ;;
esac

if [ -z "$loader" ]; then
    for candidate in "$out/libwmloader.dylib" "$root/build/native/libwmloader.dylib" \
                     "$root/build/check-all/native/libwmloader.dylib" \
                     "$root/dist/lib/libwmloader.dylib"; do
        [ -f "$candidate" ] && loader="$candidate" && break
    done
fi
[ -n "$loader" ] || {
    echo "build-api: нет libwmloader.dylib — соберите ядро (-DWMLOADER_BUILD_NATIVE=ON) или задайте --loader" >&2
    exit 2
}
loader_abs=$(cd "$(dirname "$loader")" && pwd)/$(basename "$loader")
echo "build-api: ядро для @WMLOADER_LIB@ — $loader_abs"

work=$(mktemp -d "${TMPDIR:-/tmp}/wmlo-api.XXXXXX") || exit 2
trap 'rm -rf "$work"' EXIT
cp -R "$root/native/api/org.wmloader.api" "$work/src"
while IFS= read -r wmlink; do
    sed -i '' "s|@WMLOADER_LIB@|$loader_abs|g" "$wmlink" 2>/dev/null ||
        sed -i "s|@WMLOADER_LIB@|$loader_abs|g" "$wmlink"
done < <(find "$work/src" -name "*.wmLink")

rm -rf "$out/org.wmloader.api" && mkdir -p "$out/org.wmloader.api"
if ! "$wrkmine" build "$work/src" --out "$out/org.wmloader.api"; then
    echo "build-api: сборка пакета API упала" >&2
    exit 1
fi

meta="$out/org.wmloader.api/WmLoaderApi.wmMeta"
[ -f "$meta" ] || { echo "build-api: нет $meta" >&2; exit 1; }

# Проверяем, что в мете есть native-маркер (бит 1 flags) — иначе мост из модов не вызовется.
python3 - "$meta" <<'PY'
import struct, sys
data = open(sys.argv[1], "rb").read()
fmt, compiler, flags = struct.unpack_from("<HHI", data, 4)
native = bool(flags & 2)
print(f"build-api: мета fmt={fmt} compiler={compiler >> 8}.{compiler & 0xFF} native-маркер={'да' if native else 'НЕТ'}")
if fmt != 3:
    sys.exit("build-api: ожидался WMTA/3")
if not native:
    sys.exit("build-api: в мете нет native-маркеров (бит 1) — пересоберите компилятором >= 1.1.2")
PY
[ $? -eq 0 ] || exit 1

# Кладём рядом с дистрибутивом, если он уже собран.
if [ -d "$root/dist/share/wmloader" ]; then
    mkdir -p "$root/dist/share/wmloader/api"
    cp -R "$out/org.wmloader.api/." "$root/dist/share/wmloader/api/"
    echo "build-api: пакет скопирован в dist/share/wmloader/api"
fi

echo "build-api: готово — $out/org.wmloader.api"
ls -1 "$out/org.wmloader.api"
