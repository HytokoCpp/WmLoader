#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Единая точка проверки: одна команда говорит, что зелёное, а что нет.
#
#   tools/check-all.sh            полный прогон, итоговая таблица, код возврата
#   tools/check-all.sh --quick    без пересборки (использует готовый build dir)
#
# Клиент Minecraft здесь НЕ запускается ни при каких условиях: живой прогон требует окна
# игры и разрешения владельца машины. Строка live всегда «SKIP: нужен запуск клиента»,
# пока не передан --with-live (тогда запускается tests/live/run.sh как есть).
#
# Что проверяется, по порядку:
#   1. cmake-конфигурация и сборка (ядро + wmprofile + тесты, Java по флагу)
#   2. ctest: интеграционные тесты сборки (pipeline, meta_checker, blake3, profile, install)
#   3. Java-часть: сборка и run-tests (игровые тесты — только если есть client.jar)
#   4. wml_smoke ядра (если собран)
#   5. selftest каждого мода в examples/*/: сборка wrkmine и загрузка настоящим ядром
#   6. tests/live/run.sh — живой прогон (если его написал поток WMLO-8)
#
# Логи складываются в <build>/check-all-logs/, в консоль идёт только итог.

set -u

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root" || exit 2

build="${WMLOADER_BUILD_DIR:-$root/build/check-all}"
quick=0
with_live=0
for arg in "$@"; do
    case "$arg" in
        --quick) quick=1 ;;
        --with-live) with_live=1 ;;
    esac
done

logs="$build/check-all-logs"
mkdir -p "$logs" || exit 2

names=()
results=()
details=()
failures=0

record() {
    names+=("$1")
    results+=("$2")
    details+=("${3:-}")
    [ "$2" = "FAIL" ] && failures=$((failures + 1))
}

run_step() {
    # run_step <имя> <лог> <команда...>
    local name="$1" log="$2"
    shift 2
    if "$@" >"$log" 2>&1; then
        record "$name" "ok" "$(tail -1 "$log" | cut -c1-80)"
        return 0
    fi
    record "$name" "FAIL" "см. ${log#$root/}"
    return 1
}

expected="${WRKMINE_EXPECTED:-1.1}"

# Компилятор и stdlib нужны для smoke и примеров; ищем до этих шагов.
wrkmine="${WRKMINE_BIN:-$(command -v wrkmine 2>/dev/null || true)}"
# Приоритет: WRKMINE_BIN → собранный тег (стабильный формат) → рабочее дерево WrkMine.
if [ -z "$wrkmine" ]; then
    tag_bin=$(ls -1d "$HOME/Documents/wrk-tags"/*/bin/wrkmine 2>/dev/null | sort -V | tail -1)
    if [ -n "$tag_bin" ]; then
        wrkmine="$tag_bin"
        if [ -z "${WRKMINE_STDLIB:-}" ]; then
            tag_root=$(dirname "$(dirname "$tag_bin")")
            export WRKMINE_STDLIB="$tag_root/stdlib"
        fi
    fi
fi
if [ -z "$wrkmine" ] && [ -x "$HOME/Documents/WrkMine/build/wrkmine" ]; then
    wrkmine="$HOME/Documents/WrkMine/build/wrkmine"
fi
if [ -z "${WRKMINE_STDLIB:-}" ] && [ -d "$HOME/Documents/WrkMine/stdlib" ]; then
    export WRKMINE_STDLIB="$HOME/Documents/WrkMine/stdlib"
fi

echo "check-all: дерево $root"
echo "check-all: логи в ${logs#$root/}"
compiler_line="компилятор не найден"
if [ -n "$wrkmine" ] && [ -x "$wrkmine" ]; then
    compiler_line=$("$wrkmine" --version 2>&1 | head -1)
fi
echo "check-all: компилятор модов — $compiler_line"

# ── 1. конфигурация и сборка ───────────────────────────────────────────────
if [ "$quick" -eq 0 ]; then
    if run_step "cmake configure" "$logs/configure.log" \
        cmake -G Ninja -S "$root" -B "$build" \
              -DWMLOADER_BUILD_NATIVE=ON -DWMLOADER_BUILD_JAVA=ON -DWML_BUILD_SMOKE=ON; then
        :
    fi
fi
if [ -f "$build/build.ninja" ]; then
    run_step "build" "$logs/build.log" cmake --build "$build" || true
else
    record "build" "FAIL" "нет $build/build.ninja — конфигурация не прошла"
fi

# ── 1a. официальный клиент ────────────────────────────────────────────────
official=""
for candidate in "$root/runtime/26.3/client.jar" \
                 "$HOME/Library/Application Support/minecraft/versions/26.3/26.3.jar"; do
    if [ -f "$candidate" ]; then official="$candidate"; break; fi
done
if [ -n "$official" ]; then
    record "официальный клиент" "ok" "26.3: ${official#$root/}"
else
    record "официальный клиент" "SKIP" "26.3 нет — скачайте: tools/fetch-vanilla.sh --version 26.3"
fi

# ── 2. ctest ───────────────────────────────────────────────────────────────
if [ -f "$build/CTestTestfile.cmake" ]; then
    if run_step "ctest" "$logs/ctest.log" bash -c "cd '$build' && ctest --output-on-failure"; then
        :
    fi
    passed=$(grep -oE "[0-9]+% tests passed" "$logs/ctest.log" 2>/dev/null | tail -1)
    [ -n "$passed" ] && details[${#details[@]} - 1]="$passed"
else
    record "ctest" "SKIP" "нет сконфигурированного дерева"
fi

# ── 2a. компилятор модов: та ли версия, что в контракте ──────────────────
if [ -n "$wrkmine" ] && [ -x "$wrkmine" ]; then
    version_line=$("$wrkmine" --version 2>&1 | head -1)
    if printf '%s' "$version_line" | grep -Eq "[Ww]rk[Mm]ine v?${expected}\."; then
        record "wrkmine" "ok" "$version_line ($wrkmine)"
    else
        record "wrkmine" "FAIL" "ожидался ${expected}.x (тег), получено: $version_line"
    fi
else
    record "wrkmine" "SKIP" "компилятор не найден (WRKMINE_BIN или PATH)"
fi

# ── 3. Java-часть ──────────────────────────────────────────────────────────
if [ -x "$root/java/gradlew" ] && { [ -f "$root/java/build.gradle" ] || [ -f "$root/java/build.gradle.kts" ]; }; then
    # Gradle-проект: одна команда собирает и гоняет юнит-тесты; игровые — отдельным таском.
    # testFast — быстрые тесты потока java, которым не нужен client.jar; игровые (testGame)
    # гоняются только локально.
    if ( cd "$root/java" && ./gradlew --no-daemon --quiet assemble testFast ) >"$logs/java-gradle.log" 2>&1; then
        record "java gradle" "ok" "gradlew assemble testFast (без client.jar)"
    else
        record "java gradle" "FAIL" "см. ${logs#$root/}/java-gradle.log"
    fi
elif [ -f "$root/java/build.sh" ]; then
    asm="$root/third_party/asm"
    if ASM_DIR="$asm" bash "$root/java/build.sh" >"$logs/java-build.log" 2>&1; then
        record "java build" "ok" "$(grep -c '' "$logs/java-build.log") строк лога"
    else
        record "java build" "FAIL" "см. ${logs#$root/}/java-build.log"
    fi
    # Игровые Java-тесты проверяются только на официальном клиенте: сначала runtime/26.3
    # (tools/fetch-vanilla.sh), затем официальный 26.3 в пользовательском каталоге.
    # Модифицированные сборки не используются.
    reference_jar="${WM_REFERENCE_JAR:-}"
    if [ -z "$reference_jar" ] && [ -f "$root/runtime/26.3/client.jar" ]; then
        reference_jar="$root/runtime/26.3/client.jar"
    fi
    if [ -z "$reference_jar" ] && [ -f "$HOME/Library/Application Support/minecraft/versions/26.3/26.3.jar" ]; then
        reference_jar="$HOME/Library/Application Support/minecraft/versions/26.3/26.3.jar"
    fi
    if [ -n "$reference_jar" ] && [ -f "$reference_jar" ]; then
        if ASM_DIR="$asm" WM_REFERENCE_JAR="$reference_jar" bash "$root/java/run-tests.sh" \
                >"$logs/java-tests.log" 2>&1; then
            record "java tests" "ok" "$(grep -c 'провалов 0' "$logs/java-tests.log") наборов без провалов"
        else
            record "java tests" "FAIL" "см. ${logs#$root/}/java-tests.log"
        fi
    else
        # Игровые наборы требуют client.jar; без него гоняем только независимые.
        cp="$root/java/out/main:$root/java/out/test"
        for jar in "$asm"/*.jar; do cp="$cp:$jar"; done
        failed=0
        for test in AdviceExecutionTest RingBufferTest EventBusTest; do
            if ! java --enable-native-access=ALL-UNNAMED -cp "$cp" "net.wmloader.test.$test" \
                    >>"$logs/java-tests.log" 2>&1; then
                failed=1
            fi
        done
        if [ "$failed" -eq 0 ]; then
            record "java tests" "ok" "без client.jar: 3 набора (игровые пропущены)"
        else
            record "java tests" "FAIL" "см. ${logs#$root/}/java-tests.log"
        fi
    fi
else
    record "java build" "SKIP" "нет ни gradlew с build.gradle, ни java/build.sh"
fi

# ── 4. wml_smoke (демо ядра на нашем тестовом моде) ────────────────────────
smoke=$(find "$build" -type f -name wml_smoke 2>/dev/null | head -1)
if [ -n "$smoke" ] && [ -x "$smoke" ] && [ -n "$wrkmine" ]; then
    demo="$logs/smoke-mods"
    rm -rf "$demo" && mkdir -p "$demo/abi_probe"
    if "$wrkmine" build "$root/tests/mods/abi_probe" --out "$demo/build" \
            >"$logs/wml-smoke-build.log" 2>&1; then
        cp "$demo/build"/*.dylib "$demo/build"/*.wmMeta "$demo/abi_probe/" 2>/dev/null
        if PATH="$(dirname "$wrkmine"):$PATH" "$smoke" demo "$demo" >"$logs/wml-smoke.log" 2>&1; then
            ok_count=$(grep -c '^ok' "$logs/wml-smoke.log")
            record "wml_smoke demo" "ok" "$ok_count проверок, провалов 0"
        else
            record "wml_smoke demo" "FAIL" "$(grep -c '^FAIL' "$logs/wml-smoke.log") провалов: см. ${logs#$root/}/wml-smoke.log"
        fi
    else
        record "wml_smoke demo" "FAIL" "тестовый мод не собрался: см. ${logs#$root/}/wml-smoke-build.log"
    fi
else
    record "wml_smoke demo" "SKIP" "бинарь не собран или нет компилятора"
fi

# ── 4a. пакет моста org.wmloader.api ───────────────────────────────────────
core_lib=$(find "$build" -type f -name libwmloader.dylib 2>/dev/null | head -1)
if [ -n "$wrkmine" ] && [ -x "$wrkmine" ] && [ -n "$core_lib" ]; then
    if "$root/tools/build-api.sh" --out "$build/api" --loader "$core_lib" \
            >"$logs/api.log" 2>&1; then
        record "api package" "ok" "$(grep -m1 'native-маркер' "$logs/api.log" | cut -c1-70)"
    else
        record "api package" "FAIL" "см. ${logs#$root/}/api.log"
    fi
else
    record "api package" "SKIP" "нужны компилятор и собранное ядро"
fi

# ── 5. примеры: сборка модом и загрузка ядром ──────────────────────────────
loader=$(find "$build" -type f -name wmlo_example_load 2>/dev/null | head -1)

# Сначала — собственные selftest примеров: каждый проверяет свой мод от сборки до выгрузки.
selftest_dirs=""
for selftest in $(find "$root/examples" -maxdepth 2 -name selftest.sh 2>/dev/null | sort); do
    name=$(basename "$(dirname "$selftest")")
    dir=$(dirname "$selftest")
    if [ -z "$wrkmine" ] || [ ! -x "$wrkmine" ]; then
        record "selftest $name" "SKIP" "нужен компилятор WrkMine (WRKMINE_BIN или PATH)"
        continue
    fi
    if [ ! -x "$selftest" ]; then
        record "selftest $name" "SKIP" "не исполняемый: ${selftest#$root/}"
        continue
    fi
    if ( cd "$dir" && bash "$selftest" ) >"$logs/selftest-$name.log" 2>&1; then
        ok_count=$(grep -c '^ok' "$logs/selftest-$name.log")
        record "selftest $name" "ok" "$ok_count проверок, см. ${logs#$root/}/selftest-$name.log"
        selftest_dirs="$selftest_dirs $dir"
    else
        record "selftest $name" "FAIL" "см. ${logs#$root/}/selftest-$name.log"
    fi
done

example_count=0
if [ -n "$loader" ] && [ -n "$wrkmine" ] && [ -x "$wrkmine" ]; then
    for modfile in $(find "$root/examples" -name '*.wmMod' 2>/dev/null); do
        name=$(basename "$modfile" .wmMod)
        pkg=$(sed -n '1s/^pkg *//p' "$modfile")
        if [ -z "$pkg" ]; then
            record "example $name" "FAIL" "первая строка $modfile — не pkg"
            continue
        fi
        depth=$(printf '%s' "$pkg" | tr '.' '\n' | wc -l | tr -d ' ')
        moddir=$(dirname "$modfile")
        i=0
        while [ "$i" -lt "$depth" ]; do
            moddir=$(dirname "$moddir")
            i=$((i + 1))
        done
        covered=0
        for covered_dir in $selftest_dirs; do
            case "$moddir" in
                "$covered_dir"/*) covered=1 ;;
            esac
        done
        if [ "$covered" -eq 1 ]; then
            continue
        fi
        out="$logs/example-$name"
        rm -rf "$out" && mkdir -p "$out/mods/$name"
        if ! WRKMINE_STDLIB="${WRKMINE_STDLIB:-}" "$wrkmine" build "$moddir" --out "$out" \
                >"$logs/example-$name-build.log" 2>&1; then
            record "example $name" "FAIL" "сборка $moddir: см. ${logs#$root/}/example-$name-build.log"
            continue
        fi
        cp "$out"/*.dylib "$out"/*.wmMeta "$out/mods/$name/" 2>/dev/null
        if "$loader" "$out/mods" >"$logs/example-$name-load.log" 2>&1; then
            record "example $name" "ok" "загружен ядром из $moddir"
            example_count=$((example_count + 1))
        else
            record "example $name" "FAIL" "загрузка: см. ${logs#$root/}/example-$name-load.log"
        fi
    done
else
    record "examples" "SKIP" "нет ядра или компилятора WrkMine"
fi
if [ "$example_count" -eq 0 ] && [ -n "$loader" ] && [ -n "$wrkmine" ]; then
    record "examples" "SKIP" "в examples/ нет ни одного .wmMod"
fi

# ── 6. живой прогон ────────────────────────────────────────────────────────
# Живой прогон открывает окно игры — только по явному --with-live и с разрешения владельца.
if [ "$with_live" -eq 0 ]; then
    record "live" "SKIP" "нужен запуск клиента (открывает окно) — запускается только с --with-live"
elif [ -x "$root/tests/live/run.sh" ]; then
    if "$root/tests/live/run.sh" >"$logs/live.log" 2>&1; then
        record "live" "ok" "$(tail -1 "$logs/live.log" | cut -c1-80)"
    else
        record "live" "FAIL" "см. ${logs#$root/}/live.log"
    fi
else
    record "live" "SKIP" "tests/live/run.sh нет (пишет поток WMLO-8)"
fi

# ── итог ───────────────────────────────────────────────────────────────────
echo
printf '%-24s %-6s %s\n' "проверка" "итог" "детали"
printf '%-24s %-6s %s\n' "------------------------" "------" "-------"
for i in "${!names[@]}"; do
    printf '%-24s %-6s %s\n' "${names[$i]}" "${results[$i]}" "${details[$i]}"
done
echo
if [ "$failures" -eq 0 ]; then
    echo "check-all: всё зелёное (проверок: ${#names[@]})"
    exit 0
fi
echo "check-all: провалов $failures из ${#names[@]} — логи в ${logs#$root/}/"
exit 1
