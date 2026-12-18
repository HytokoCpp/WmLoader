#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Обёртка над `wmprofile install`: находит бинарник (dist/bin, build, PATH) и передаёт
# аргументы как есть. Полная справка: `tools/install.sh --help`.
set -u

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/.." && pwd)"

wmprofile=""
for candidate in \
    "$WMLOADER_WMPROFILE" \
    "$root/dist/bin/wmprofile" \
    "$root/build/wmprofile" \
    "$(command -v wmprofile 2>/dev/null || true)"; do
    if [ -n "${candidate:-}" ] && [ -x "$candidate" ]; then
        wmprofile="$candidate"
        break
    fi
done

if [ -z "$wmprofile" ]; then
    echo "install.sh: не найден wmprofile." >&2
    echo "            соберите (cmake --build build) или укажите WMLOADER_WMPROFILE=/path/to/wmprofile" >&2
    exit 2
fi

exec "$wmprofile" install "$@"
