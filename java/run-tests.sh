#!/usr/bin/env bash
# Прогон тестов Java-части. Тесты — обычные main(); ненулевой код возврата = провал.
# Эталонный jar: -Dwm.jar=<path>, WM_REFERENCE_JAR=<path>, либо известные пути на машине.
set -euo pipefail
cd "$(dirname "$0")"

JAVA_HOME="${JAVA_HOME:-/Users/bogdanhytokovich/Library/Java/JavaVirtualMachines/openjdk-25.0.2/Contents/Home}"
ASM_DIR="${ASM_DIR:-$PWD/lib/asm}"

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

if [ "$FAILED" -ne 0 ]; then
    echo "run-tests: ЕСТЬ ПРОВАЛЫ"
    exit 1
fi
echo "run-tests: все тесты прошли"
