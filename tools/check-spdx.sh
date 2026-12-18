#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Проверка, что в исходниках есть SPDX-заголовок, а лицензия в нём — наша.
# Для `.wm*`-файлов заголовок обязан быть в первых трёх строках: WrkMine требует `pkg`
# первой строкой, поэтому SPDX идёт второй.
#
# По умолчанию проверяются каталоги, которые ведёт поток сборки (корень, cmake/, tests/,
# tools/, .github/, examples/). `native/**` и `java/**` принадлежат другим потокам: заголовки
# там уже стоят в рабочем дереве, но попадут в репозиторий их коммитами — иначе мы бы
# коммитили чужую незавершённую работу. Для полной проверки: `bash tools/check-spdx.sh --all`.
set -u

scope_all=0
[ "${1:-}" = "--all" ] && scope_all=1

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root" || exit 1

license_id="PolyForm-Strict-1.0.0"
missing=0
wrong=0
checked=0

files=$(git ls-files 2>/dev/null || find . -type f)
while IFS= read -r path; do
    case "$path" in
        .github/*|*/third_party/*|third_party/*|*.jar|*.png|*.ico) continue ;;
        native/*|java/*)
            [ "$scope_all" -eq 1 ] || continue
            ;;
    esac
    case "$path" in
        *.c|*.cc|*.cpp|*.h|*.hpp|*.java|*.sh|*.cmake|*CMakeLists.txt|*.wm*|*.yml|*.md)
            ;;
        *) continue ;;
    esac
    [ -f "$path" ] || continue
    checked=$((checked + 1))
    if ! grep -q "SPDX-License-Identifier" "$path"; then
        echo "нет SPDX: $path"
        missing=$((missing + 1))
        continue
    fi
    if ! grep -q "SPDX-License-Identifier: $license_id" "$path"; then
        echo "чужой SPDX: $path ($(grep -m1 'SPDX-License-Identifier' "$path"))"
        wrong=$((wrong + 1))
    fi
done <<< "$files"

echo "spdx: проверено $checked файлов, без заголовка $missing, с другой лицензией $wrong"
[ $((missing + wrong)) -eq 0 ]
