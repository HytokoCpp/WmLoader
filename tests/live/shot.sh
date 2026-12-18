#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Снимает окно процесса игры в PNG: `shot.sh <pid> <файл.png> [подстрока заголовка]`.
#
# Почему окно, а не весь экран: на машине открыты чужие окна, и полный скриншот утащил бы
# их в артефакты прогона. Если окно не найдено или запись экрана запрещена — печатает
# причину и возвращает код, а run.sh честно пишет в лог, что скриншота нет.

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PID="${1:-}"
OUT="${2:-}"
NEEDLE="${3:-}"

[ -n "$PID" ] && [ -n "$OUT" ] || { echo "usage: shot.sh <pid> <out.png> [title]"; exit 2; }
command -v screencapture > /dev/null || { echo "screencapture недоступен (это macOS-скрипт)"; exit 3; }

WINDOW_ID="$(python3 "$SCRIPT_DIR/window-id.py" "$PID" "$NEEDLE" 2>/dev/null || true)"
if [ -z "$WINDOW_ID" ] && [ -n "$NEEDLE" ]; then
    WINDOW_ID="$(python3 "$SCRIPT_DIR/window-id.py" "$PID" 2>/dev/null || true)"
fi
[ -n "$WINDOW_ID" ] || { echo "окно процесса $PID не найдено"; exit 4; }

mkdir -p "$(dirname "$OUT")"
rm -f "$OUT"
if ! screencapture -x -l"$WINDOW_ID" "$OUT" 2>/dev/null; then
    echo "screencapture -l$WINDOW_ID не сработал (вероятно, нет разрешения на запись экрана)"
    exit 5
fi
[ -s "$OUT" ] || { echo "файл $OUT пуст"; exit 6; }

BYTES="$(stat -f%z "$OUT" 2>/dev/null || echo 0)"
SIZE="$(sips -g pixelWidth -g pixelHeight "$OUT" 2>/dev/null | sed -n 's/.*pixelWidth: //p;s/.*pixelHeight: //p' | paste -sd 'x' -)"
# Пустой (чёрный) кадр JPEG/PNG такого размера весит считанные килобайты: по весу видно,
# что запись экрана всё-таки разрешена.
if [ "${BYTES:-0}" -lt 20000 ]; then
    echo "окно $WINDOW_ID, $BYTES байт ${SIZE:-?} — похоже на пустой кадр (нет разрешения на запись экрана)"
    exit 7
fi
echo "окно $WINDOW_ID, $BYTES байт, ${SIZE:-?}"
