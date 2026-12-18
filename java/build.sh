#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
# Оффлайн-сборка Java-части WmLoader: javac + ASM из third_party/asm (или из ASM_DIR).
# Артефакты: wmloader.jar (классы ядра) и wmloader-agent.jar (ядро + ASM, для -javaagent).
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
OUT=out

if [ ! -x "$JAVA_HOME/bin/javac" ]; then
    echo "build: не найден javac в JAVA_HOME=$JAVA_HOME" >&2
    exit 2
fi
if ! compgen -G "$ASM_DIR/*.jar" > /dev/null; then
    echo "build: в $ASM_DIR нет jars ASM (ожидаются asm, asm-tree, asm-commons, asm-util, asm-analysis)" >&2
    exit 2
fi

CP=""
for jar in "$ASM_DIR"/*.jar; do
    CP="$CP:$jar"
done
CP="${CP#:}"

rm -rf "$OUT/main" "$OUT/test" "$OUT/agent"
mkdir -p "$OUT/main" "$OUT/test" "$OUT/agent"

echo "build: javac ($("$JAVA_HOME/bin/java" -version 2>&1 | head -1))"
echo "build: ASM из $ASM_DIR"
find src/main/java -name '*.java' > "$OUT/sources-main.txt"
"$JAVA_HOME/bin/javac" --release 25 -encoding UTF-8 -Xlint:all,-restricted -cp "$CP" -d "$OUT/main" @"$OUT/sources-main.txt"

find src/test/java -name '*.java' > "$OUT/sources-test.txt"
"$JAVA_HOME/bin/javac" --release 25 -encoding UTF-8 -cp "$CP:$OUT/main" -d "$OUT/test" @"$OUT/sources-test.txt"

cat > "$OUT/MANIFEST.MF" <<'EOF'
Premain-Class: net.wmloader.bootstrap.WmPremain
Agent-Class: net.wmloader.bootstrap.WmPremain
Can-Retransform-Classes: true
Main-Class: net.wmloader.bootstrap.WmBootstrap
Implementation-Title: WmLoader
EOF

# перенос ASM в net.wmloader.shaded.asm: агент не должен зависеть от чужого ASM на класспуте игры
rm -rf "$OUT/shade"
mkdir -p "$OUT/shade"
"$JAVA_HOME/bin/javac" --release 25 -encoding UTF-8 -cp "$CP" -d "$OUT/build-tools" build-tools/Shade.java
"$JAVA_HOME/bin/java" -cp "$OUT/build-tools:$CP" Shade "$OUT/agent" "$OUT/main" "$ASM_DIR"/*.jar

"$JAVA_HOME/bin/jar" --create --file wmloader.jar --manifest "$OUT/MANIFEST.MF" -C "$OUT/agent" .
"$JAVA_HOME/bin/jar" --create --file wmloader-agent.jar --manifest "$OUT/MANIFEST.MF" -C "$OUT/agent" .

echo "build: готово"
echo "  ядро:  $(pwd)/wmloader.jar"
echo "  агент: $(pwd)/wmloader-agent.jar"
