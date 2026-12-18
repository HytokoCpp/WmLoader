#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
# Прогон тестов Java-части. Тесты — обычные main(); ненулевой код возврата = провал.
# Эталонный jar: -Dwm.jar=<path>, WM_REFERENCE_JAR=<path>, либо известные пути на машине.
set -euo pipefail
cd "$(dirname "$0")"

if [ -z "${JAVA_HOME:-}" ]; then
    JAVA_HOME="$(/usr/libexec/java_home -v 25 2>/dev/null || true)"
fi
if [ -z "${JAVA_HOME:-}" ] || [ ! -x "$JAVA_HOME/bin/javac" ]; then
    echo "build: не найдена JDK 25 — задайте JAVA_HOME (нужен javac из JDK 25)" >&2
    exit 2
fi
if [ -z "${ASM_DIR:-}" ]; then
    for candidate in "$PWD/../third_party/asm" "$PWD/lib/asm"; do
        if compgen -G "$candidate/*.jar" > /dev/null; then
            ASM_DIR="$candidate"
            break
        fi
    done
fi
ASM_DIR="${ASM_DIR:-$PWD/../third_party/asm}"

CP="out/main:out/test"
for jar in "$ASM_DIR"/*.jar; do
    CP="$CP:$jar"
done

FAILED=0
run() {
    local name="$1"
    echo "=== $name"
    if ! "$JAVA_HOME/bin/java" --enable-native-access=ALL-UNNAMED -cp "$CP" \
        -Dwm.jar="${WM_REFERENCE_JAR:-}" "net.wmloader.test.$name"; then
        FAILED=1
    fi
}

run AdviceExecutionTest
run RingBufferTest
run ProfileResolveTest
run TransformSmokeTest
run ClassLoaderTest
run RedirectTest
run RegistryBridgeTest
run EventBusTest
run FieldHookTest
run NativeBridgeTest
run NativeEventTest

if [ "$FAILED" -ne 0 ]; then
    echo "run-tests: ЕСТЬ ПРОВАЛЫ"
    exit 1
fi
echo "run-tests: все тесты прошли"
