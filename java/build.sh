#!/usr/bin/env bash
# Оффлайн-сборка Java-части WmLoader: javac + ASM из lib/asm (или из ASM_DIR).
# Артефакты: wmloader.jar (классы ядра) и wmloader-agent.jar (ядро + ASM, для -javaagent).
set -euo pipefail
cd "$(dirname "$0")"

JAVA_HOME="${JAVA_HOME:-/Users/bogdanhytokovich/Library/Java/JavaVirtualMachines/openjdk-25.0.2/Contents/Home}"
ASM_DIR="${ASM_DIR:-$PWD/lib/asm}"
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

"$JAVA_HOME/bin/jar" --create --file wmloader.jar --manifest "$OUT/MANIFEST.MF" -C "$OUT/main" .

# агент обязан быть самодостаточным: -javaagent-архив попадает в classpath игры,
# но без ASM трансформер не поднимется. ASM вкладывается без META-INF.
cp -R "$OUT/main/." "$OUT/agent/"
for jar in "$ASM_DIR"/*.jar; do
    (cd "$OUT/agent" && unzip -q -o "$jar" -x 'META-INF/*' 'module-info.class')
done
"$JAVA_HOME/bin/jar" --create --file wmloader-agent.jar --manifest "$OUT/MANIFEST.MF" -C "$OUT/agent" .

echo "build: готово"
echo "  ядро:  $(pwd)/wmloader.jar"
echo "  агент: $(pwd)/wmloader-agent.jar"
