#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Живой прогон Minecraft 26.3 с настоящим WmLoader и модом на WrkMine.
#
#   bash tests/live/run.sh                        # основная линия приёмки: сервер, без окна
#   WM_LIVE_MODE=broken-hash bash tests/live/run.sh   # отказ битого binary_hash
#   WM_LIVE_MODE=crash-init  bash tests/live/run.sh   # мод падает в wm_init (SIGSEGV)
#   WM_LIVE_MODE=crash-abort  bash tests/live/run.sh  # мод падает в wm_init (SIGABRT)
#   WM_LIVE_MODE=stack-overflow bash tests/live/run.sh # мод переполняет стек в wm_init
#   WM_LIVE_MODE=flagship     bash tests/live/run.sh # мод-витрина «Фонарь» из examples/flagship
#   WM_LIVE_MODE=both        bash tests/live/run.sh   # битый хеш + падение + рабочий мод
#   bash tests/live/run.sh --with-window          # клиент с окном (нужно разрешение владельца машины)
#
# По умолчанию поднимается выделенный сервер (`net.minecraft.server.Main --nogui`): окно не
# создаётся, а тики, мод, кольцо и события проверяются те же. `--with-window` поднимает клиент
# с `-XstartOnFirstThread`, ждёт титульный экран и снимает окно в PNG.
#
# В обоих случаях скрипт держит процесс до нужного числа тиков, гасит его SIGTERM (чтобы
# сработал shutdown-hook и в лог попал итог по кольцу) и отдаёт оба лога check_log.sh.
#
# Код возврата: 0 — все проверки PASS, 1 — есть FAIL, 2 — предусловия (нет клиента/Java/компилятора).
# Подробности — tests/live/README.md.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"

WITH_WINDOW=0
RUN_ALL=0
REPEAT=1
NEXT_IS_REPEAT=0
for arg in "$@"; do
    if [ "$NEXT_IS_REPEAT" = 1 ]; then
        REPEAT="$arg"; NEXT_IS_REPEAT=0; continue
    fi
    case "$arg" in
        --all) RUN_ALL=1 ;;
        --repeat) NEXT_IS_REPEAT=1 ;;
        --with-window) WITH_WINDOW=1 ;;
        --no-window) WITH_WINDOW=0 ;;
        -h|--help)
            sed -n '5,26p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
            exit 0 ;;
        *) echo "run.sh: неизвестный аргумент $arg (--with-window, --no-window, --help)" >&2; exit 2 ;;
    esac
done

MODE="${WM_LIVE_MODE:-server}"
case "$MODE" in
    server|positive|content|broken-hash|crash-init|crash-abort|no-fault|stack-overflow|flagship|both) ;;
    *) echo "run.sh: неизвестный WM_LIVE_MODE=$MODE (server|positive|content|broken-hash|crash-init|crash-abort|no-fault|stack-overflow|flagship|both)" >&2; exit 2 ;;
esac
if [ "$MODE" = "positive" ] && [ "$WITH_WINDOW" = 0 ]; then
    echo "run.sh: режим positive открывает окно — запускайте его как 'bash tests/live/run.sh --with-window'" >&2
    exit 2
fi
SERVER_MODE=1
if [ "$WITH_WINDOW" = 1 ]; then
    SERVER_MODE=0
    # Окно — это всегда клиент: у режима server клиентской формы нет, значит это positive.
    [ "$MODE" = "server" ] && MODE=positive
fi

WORK="${WM_LIVE_WORK:-$ROOT/build/live}"
RENDERS="${WM_RENDERS_DIR:-$HOME/.capy/artifacts/captain-wmloader/renders/WMLO-8}"
STARTUP_TIMEOUT="${WM_STARTUP_TIMEOUT:-90}"
RUN_SECONDS="${WM_RUN_SECONDS:-25}"
TICK_TARGET="${WM_TICK_TARGET:-3}"
GRACE="${WM_GRACE:-25}"
WINDOW_W="${WM_WINDOW_WIDTH:-1280}"
WINDOW_H="${WM_WINDOW_HEIGHT:-720}"
SHOT="${WM_SHOT:-1}"
free_port() {
    "${JAVA_FREE_PORT_PY:-python3}" -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1]); s.close()'
}

mkdir -p "$WORK/logs" "$WORK/mods" "$RENDERS"
BUILD_LOG="$WORK/logs/build.log"
: > "$BUILD_LOG"

# ── --repeat N: один режим N раз подряд, таблица «прогон / PASS / FAIL / код / время» ──
# Нужен ровно для того, чтобы отличить флейк от стабильного результата.
if [ "$REPEAT" -gt 1 ] && [ "${WM_ALL_CHILD:-0}" != "1" ]; then
    printf '%-7s %5s %5s %5s %7s  %s\n' "прогон" "PASS" "FAIL" "код" "секунд" "лог"
    REPEAT_FAILED=0
    for i in $(seq 1 "$REPEAT"); do
        rep_log="$WORK/logs/repeat-$MODE-$i.log"
        started_at=$SECONDS
        WM_ALL_CHILD=1 bash "${SCRIPT_DIR}/run.sh" > "$rep_log" 2>&1
        rep_code=$?
        rep_seconds=$((SECONDS - started_at))
        rep_pass=$(grep -c '^PASS' "$rep_log" || true)
        rep_fail=$(grep -c '^FAIL' "$rep_log" || true)
        printf '%-7s %5s %5s %5s %7s  %s\n' "$i" "${rep_pass:-0}" "${rep_fail:-0}" "$rep_code" "$rep_seconds" "$rep_log"
        [ "$rep_code" -eq 0 ] || REPEAT_FAILED=1
        sleep 2
    done
    if [ "$REPEAT_FAILED" -eq 0 ]; then
        echo "ИТОГ --repeat $REPEAT ($MODE): все прогоны зелёные"
    else
        echo "ИТОГ --repeat $REPEAT ($MODE): есть провалы (логи в таблице)"
    fi
    exit "$REPEAT_FAILED"
fi

# ── --all: прогон всех режимов подряд и таблица итогов ────────────────────────
# Эту форму дёргают check-all и CI: один код возврата на всё, построчный лог на режим.
if [ "$RUN_ALL" = 1 ]; then
    ALL_MODES="server content flagship broken-hash crash-init crash-abort stack-overflow no-fault both"
    printf '%-14s %5s %5s %5s  %s\n' "режим" "PASS" "FAIL" "код" "лог"
    ALL_FAILED=0
    ALL_CHILD=""
    # Если --all прервут, дочерний прогон не должен остаться сиротой с живым сервером:
    # держим его в отдельной группе процессов и гасим группу целиком.
    trap '[ -n "$ALL_CHILD" ] && kill -TERM -"$ALL_CHILD" 2>/dev/null; exit 130' INT TERM
    for all_mode in $ALL_MODES; do
        all_log="$WORK/logs/all-$all_mode.log"
        set -m
        WM_LIVE_MODE="$all_mode" WM_ALL_CHILD=1 bash "${SCRIPT_DIR}/run.sh" > "$all_log" 2>&1 &
        ALL_CHILD=$!
        set +m
        all_code=0
        wait "$ALL_CHILD" || all_code=$?
        ALL_CHILD=""
        sleep 2   # даём JVM предыдущего режима вернуть память перед следующей сборкой
        all_pass=$(grep -c '^PASS' "$all_log" || true)
        all_fail=$(grep -c '^FAIL' "$all_log" || true)
        printf '%-14s %5s %5s %5s  %s\n' "$all_mode" "${all_pass:-0}" "${all_fail:-0}" "$all_code" "$all_log"
        [ "$all_code" -eq 0 ] || ALL_FAILED=1
    done
    if [ "$ALL_FAILED" -eq 0 ]; then
        echo "ИТОГ --all: все режимы прошли"
    else
        echo "ИТОГ --all: есть провалы (коды в таблице, логи выше)"
    fi
    exit "$ALL_FAILED"
fi

# ── Один прогон за раз и гарантированное гашение клиента ───────────────────────
# Окно игры не должно пережить ни падения проверок, ни Ctrl-C: клиент гасится в trap EXIT.
LOCK_DIR="$WORK/.lock"
GAME_PID=""
release_lock() { rm -rf "$LOCK_DIR"; }
cleanup() {
    local code=$?
    if [ -n "${GAME_PID:-}" ] && kill -0 "$GAME_PID" 2>/dev/null; then
        echo "гашу клиент (pid $GAME_PID) при выходе теста"
        kill -TERM "$GAME_PID" 2>/dev/null || true
        for _ in $(seq 1 10); do kill -0 "$GAME_PID" 2>/dev/null || break; sleep 1; done
        kill -0 "$GAME_PID" 2>/dev/null && kill -KILL "$GAME_PID" 2>/dev/null || true
    fi
    release_lock
    exit "$code"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

LOCK_WAIT="${WM_LOCK_WAIT:-600}"
waited=0
while ! mkdir "$LOCK_DIR" 2>/dev/null; do
    other="$(cat "$LOCK_DIR/pid" 2>/dev/null || true)"
    if [ -z "$other" ] || ! kill -0 "$other" 2>/dev/null; then
        rm -rf "$LOCK_DIR"   # хвост от убитого прогона
        continue
    fi
    [ "$waited" -eq 0 ] && echo "run.sh: идёт другой прогон (pid $other) — жду освобождения lock до ${LOCK_WAIT} с"
    [ "$waited" -ge "$LOCK_WAIT" ] && {
        echo "run.sh: lock $LOCK_DIR держит pid $other уже ${LOCK_WAIT} с — прогон не начат" >&2
        exit 2
    }
    sleep 2
    waited=$((waited + 2))
done
echo $$ > "$LOCK_DIR/pid"

say() { printf '%s\n' "$*"; }
log() { printf '%s\n' "$*" >> "$BUILD_LOG"; }
precondition_fail() { printf 'ПРЕДУСЛОВИЕ: %s\n' "$*" >&2; exit 2; }

# ── Java ────────────────────────────────────────────────────────────────────────
pick_java() {
    local candidate
    for candidate in "${JAVA_HOME:-}" "$(/usr/libexec/java_home -v 25 2>/dev/null || true)" \
                     "$(/usr/libexec/java_home 2>/dev/null || true)"; do
        if [ -n "$candidate" ] && [ -x "$candidate/bin/java" ]; then
            printf '%s' "$candidate"
            return 0
        fi
    done
    return 1
}
JAVA_HOME_RESOLVED="$(pick_java)" || precondition_fail "не найдена JDK (нужна 25): задайте JAVA_HOME"
JAVA="$JAVA_HOME_RESOLVED/bin/java"
JAVA_VERSION="$("$JAVA" -version 2>&1 | head -1)"
JAVA_MAJOR="$(printf '%s' "$JAVA_VERSION" | sed -n 's/.*version "\([0-9]*\).*/\1/p')"
[ -n "$JAVA_MAJOR" ] && [ "$JAVA_MAJOR" -ge 25 ] || precondition_fail \
    "нужна Java 25+, найдено: $JAVA_VERSION ($JAVA)"

# ── Компилятор модов ───────────────────────────────────────────────────────────
WRKMINE_BIN="${WRKMINE:-$(command -v wrkmine || true)}"
if [ -z "$WRKMINE_BIN" ]; then
    for candidate in "$ROOT/../WrkMine/build/wrkmine" "$HOME/Documents/WrkMine/build/wrkmine"; do
        [ -x "$candidate" ] && WRKMINE_BIN="$candidate" && break
    done
fi
[ -x "${WRKMINE_BIN:-}" ] || precondition_fail "не найден wrkmine: задайте WRKMINE=/path/to/wrkmine"
if [ -z "${WRKMINE_STDLIB:-}" ]; then
    for candidate in "$(cd "$(dirname "$WRKMINE_BIN")/.." && pwd)/stdlib" "$HOME/Documents/WrkMine/stdlib"; do
        [ -d "$candidate" ] && WRKMINE_STDLIB="$candidate" && break
    done
fi
[ -n "${WRKMINE_STDLIB:-}" ] && [ -d "$WRKMINE_STDLIB" ] || precondition_fail \
    "не найден stdlib WrkMine: задайте WRKMINE_STDLIB=/path/to/WrkMine/stdlib"
export WRKMINE_STDLIB

# ── Клиент игры ────────────────────────────────────────────────────────────────
# Источник игры: официальная ванильная установка. Порядок поиска —
#   1) WM_LIVE_GAME (явный путь к client.jar);
#   2) runtime/26.3/ в проекте (его готовит tools/fetch-vanilla.sh);
#   3) модифицированная сборка 26.3-mcp — ТОЛЬКО при WM_LIVE_MODIFIED=1, с предупреждением.
# Тихого отката на чужую сборку нет: без ванильной установки прогон не начинается.
VANILLA_ROOT="$ROOT/runtime/26.3"
MODIFIED_ROOT="${WM_MODIFIED_ROOT:-$HOME/Library/Application Support/minecraft/versions/26.3-mcp}"
GAME_SOURCE=""

if [ -n "${WM_LIVE_GAME:-}" ]; then
    CLIENT_JAR="$WM_LIVE_GAME"
    GAME_ROOT="$(cd "$(dirname "$CLIENT_JAR")" 2>/dev/null && pwd || true)"
    GAME_SOURCE="WM_LIVE_GAME"
elif [ -f "$VANILLA_ROOT/client.jar" ]; then
    CLIENT_JAR="$VANILLA_ROOT/client.jar"
    GAME_ROOT="$VANILLA_ROOT"
    GAME_SOURCE="ванильная установка runtime/26.3"
elif [ "${WM_LIVE_MODIFIED:-0}" = "1" ] && [ -f "$MODIFIED_ROOT/26.3-mcp.jar" ]; then
    CLIENT_JAR="$MODIFIED_ROOT/26.3-mcp.jar"
    GAME_ROOT="$MODIFIED_ROOT"
    GAME_SOURCE="модифицированная сборка 26.3-mcp (WM_LIVE_MODIFIED=1)"
    say "ВНИМАНИЕ: играю на модифицированной сборке 26.3-mcp — это не приёмка на чистой ванили"
    log "WARN modified build: $CLIENT_JAR"
else
    precondition_fail "нет официального клиента 26.3: запусти tools/fetch-vanilla.sh (ожидается $VANILLA_ROOT/client.jar)"
fi
[ -f "$CLIENT_JAR" ] || precondition_fail "нет client.jar: $CLIENT_JAR"

VERSION_JSON="${WM_MC_VERSION_JSON:-}"
if [ -z "$VERSION_JSON" ]; then
    for candidate in "$GAME_ROOT/$(basename "$CLIENT_JAR" .jar).json" "$GAME_ROOT/26.3.json" \
                     "$MODIFIED_ROOT/26.3-mcp.json"; do
        [ -f "$candidate" ] && VERSION_JSON="$candidate" && break
    done
fi
[ -f "$VERSION_JSON" ] || precondition_fail "нет version json для $CLIENT_JAR (задайте WM_MC_VERSION_JSON)"
VERSION_ID="${WM_MC_VERSION:-$(basename "$VERSION_JSON" .json)}"

LIBRARIES="${WM_MC_LIBRARIES:-}"
if [ -z "$LIBRARIES" ]; then
    for candidate in "$GAME_ROOT/libraries" "$(dirname "$MODIFIED_ROOT")/../libraries"; do
        [ -d "$candidate" ] && LIBRARIES="$candidate" && break
    done
fi
[ -d "$LIBRARIES" ] || precondition_fail "нет каталога библиотек Minecraft (задайте WM_MC_LIBRARIES)"

CLASSPATH="$(python3 "$SCRIPT_DIR/classpath.py" "$VERSION_JSON" "$LIBRARIES" --format=classpath)"
[ -n "$CLASSPATH" ] || precondition_fail "classpath из $VERSION_JSON пуст"
MAIN_CLASS="$(python3 "$SCRIPT_DIR/classpath.py" "$VERSION_JSON" "$LIBRARIES" --format=main-class)"
ASSET_INDEX="${WM_ASSET_INDEX:-$(python3 "$SCRIPT_DIR/classpath.py" "$VERSION_JSON" "$LIBRARIES" --format=asset-index)}"
ASSET_INDEX="${ASSET_INDEX:-34}"

ASSETS=""
for candidate in "${WM_ASSETS_DIR:-}" "$GAME_ROOT/assets" \
                 "$HOME/Library/Application Support/PrismLauncher/assets"; do
    if [ -n "$candidate" ] && [ -f "$candidate/indexes/$ASSET_INDEX.json" ]; then
        ASSETS="$candidate"
        break
    fi
done
[ -n "$ASSETS" ] || precondition_fail \
    "нет ассетов с индексом $ASSET_INDEX: задайте WM_ASSETS_DIR (нужен каталог с indexes/$ASSET_INDEX.json)"

say "== WmLoader live: режим $MODE =="
say "java    $JAVA_VERSION"
say "игра    $CLIENT_JAR"
say "источник $GAME_SOURCE"
say "ассеты  $ASSETS (индекс $ASSET_INDEX)"
say "моды    $SCRIPT_DIR/mods"
say "компилятор $("$WRKMINE_BIN" --version 2>/dev/null | head -1) — $WRKMINE_BIN"
log "mode=$MODE java=$JAVA_VERSION client=$CLIENT_JAR assets=$ASSETS index=$ASSET_INDEX"

# ── Сборка агента ──────────────────────────────────────────────────────────────
AGENT="${WM_AGENT_JAR:-}"
if [ -z "$AGENT" ]; then
    AGENT="$WORK/agent-tree/java/wmloader-agent.jar"
    if [ "${WM_SKIP_BUILD:-0}" = "1" ] && [ -f "$AGENT" ]; then
        say "агент   $AGENT (пересборка пропущена: WM_SKIP_BUILD=1)"
    else
        # Собираем копию java/ в своём рабочем каталоге, а не в java/out: поток Java-части
        # собирает туда же, и два javac в одном out/ рвут друг другу артефакты.
        say "агент   собираю копию java/ (чтобы не мешать сборке потока java)"
        rm -rf "$WORK/agent-tree"
        mkdir -p "$WORK/agent-tree"
        cp -R "$ROOT/java" "$WORK/agent-tree/java"
        cp -R "$ROOT/third_party" "$WORK/agent-tree/third_party"
        rm -rf "$WORK/agent-tree/java/out"
        if ! ( cd "$WORK/agent-tree/java" && JAVA_HOME="$JAVA_HOME_RESOLVED" ./build.sh ) >> "$BUILD_LOG" 2>&1; then
            tail -20 "$BUILD_LOG" >&2
            precondition_fail "java/build.sh упал (полный лог: $BUILD_LOG)"
        fi
    fi
fi
[ -f "$AGENT" ] || precondition_fail "агент не собран: $AGENT"

# ── Сборка нативного ядра ──────────────────────────────────────────────────────
NATIVE_LIB="${WM_NATIVE_LIB:-}"
if [ -z "$NATIVE_LIB" ]; then
    NATIVE_LIB="$WORK/native/libwmloader.dylib"
    if [ "${WM_SKIP_BUILD:-0}" = "1" ] && [ -f "$NATIVE_LIB" ]; then
        say "ядро    $NATIVE_LIB (пересборка пропущена: WM_SKIP_BUILD=1)"
    else
        say "ядро    собираю cmake native/"
        {
            cmake -G Ninja -S "$ROOT/native" -B "$WORK/native" -DCMAKE_BUILD_TYPE=Release
            cmake --build "$WORK/native"
        } >> "$BUILD_LOG" 2>&1 || { tail -20 "$BUILD_LOG" >&2; precondition_fail "сборка native/ упала (лог: $BUILD_LOG)"; }
    fi
fi
[ -f "$NATIVE_LIB" ] || precondition_fail "нет нативного ядра: $NATIVE_LIB"

# ── Сборка модов ───────────────────────────────────────────────────────────────
build_mod() {
    local name="$1" src="$SCRIPT_DIR/mods/$1" out="$WORK/mods/$1"
    say "мод     $name ← $(basename "$src")"
    rm -rf "$out"
    if ! "$WRKMINE_BIN" build "$src" --out "$out" >> "$BUILD_LOG" 2>&1; then
        tail -20 "$BUILD_LOG" >&2
        precondition_fail "wrkmine build $src упал (лог: $BUILD_LOG)"
    fi
}
build_flagship() {
    # Мод-витрина «Фонарь» из examples/flagship: в его мосту стоит заглушка @WMLOADER_LIB@,
    # её подставляет установщик — здесь подставляем путь нашего ядра.
    local dst="$WORK/mods/flagship-src" out="$WORK/mods/flagship"
    say "мод     flagship ← examples/flagship (сборка компилятором из шапки)"
    rm -rf "$dst" "$out"
    mkdir -p "$dst"
    cp -R "$ROOT/examples/flagship/mod/." "$dst/"
    while IFS= read -r wmlink; do
        sed -i '' "s|@WMLOADER_LIB@|$NATIVE_LIB|g" "$wmlink" 2>/dev/null \
            || sed -i "s|@WMLOADER_LIB@|$NATIVE_LIB|g" "$wmlink"
    done < <(find "$dst" -name '*.wmLink')

    # Патч фикстуры, а не примера: на headless-сервере нет игрока, поэтому фонарь некому
    # зажечь пылью, и проверка «команда мода получила ответ» недостижима. Зажигаем фонарь
    # принудительно в on load и пишем об этом отдельной строкой — чтобы принудительное
    # поведение нельзя было принять за поведение продукта.
    if ! python3 - "$dst/org/wmloader/examples/lantern/Lantern.wmMod" <<'PATCH'
import sys
path = sys.argv[1]
source = open(path, encoding="utf-8").read()
anchor = '        WmLocal.registerEvent(1004, "org.wmloader.examples.lantern/TickPayload")\n'
if anchor not in source:
    print("не найден якорь registerEvent в Lantern.wmMod", file=sys.stderr)
    sys.exit(1)
injected = anchor + (
    '        LanternState.light()\n'
    '        note("flagship-fixture: фонарь зажжён принудительно (headless)")\n'
)
if 'flagship-fixture' in source:
    sys.exit(0)
open(path, "w", encoding="utf-8").write(source.replace(anchor, injected, 1))
PATCH
    then
        precondition_fail "не удалось пропатчить фикстуру flagship (Lantern.wmMod)"
    fi
    if ! "$WRKMINE_BIN" build "$dst" --out "$out" >> "$BUILD_LOG" 2>&1; then
        tail -20 "$BUILD_LOG" >&2
        precondition_fail "wrkmine build examples/flagship упал (лог: $BUILD_LOG)"
    fi

    # Пакет API в store (org.wmloader.api): сборка тем же компилятором, ядро — наше.
    say "api     пакет org.wmloader.api ← tools/build-api.sh"
    if ! WRKMINE_BIN="$WRKMINE_BIN" WRKMINE_STDLIB="$WRKMINE_STDLIB" \
            bash "$ROOT/tools/build-api.sh" --out "$WORK/api" --loader "$NATIVE_LIB" >> "$BUILD_LOG" 2>&1; then
        tail -20 "$BUILD_LOG" >&2
        precondition_fail "tools/build-api.sh упал (лог: $BUILD_LOG)"
    fi

    # Java-провайдер контента: блок и предмет фонаря регистрирует Java-сторона.
    say "контент компилирую LanternContent.java"
    local classes="$WORK/mods/flagship-classes"
    rm -rf "$classes"
    mkdir -p "$classes"
    if ! "$JAVA_HOME_RESOLVED/bin/javac" --release 25 -encoding UTF-8 \
            -cp "$WORK/agent-tree/java/out/main" -d "$classes" \
            "$ROOT/examples/flagship/java/net/wmloader/examples/lantern/LanternContent.java" \
            >> "$BUILD_LOG" 2>&1; then
        tail -20 "$BUILD_LOG" >&2
        precondition_fail "не собран LanternContent.java (лог: $BUILD_LOG)"
    fi
    "$JAVA_HOME_RESOLVED/bin/jar" --create --file "$WORK/mods/flagship-content.jar" -C "$classes" .
    FLAGSHIP_CONTENT_JAR="$WORK/mods/flagship-content.jar"
}
FLAGSHIP_CONTENT_JAR=""

build_mod tick
case "$MODE" in
    broken-hash) build_mod broken ;;
    crash-init|no-fault) build_mod crash ;;
    crash-abort)   build_mod abort ;;
    stack-overflow) build_mod stack ;;
    flagship)      build_flagship ;;
    both)        build_mod broken; build_mod crash ;;
esac

lib_of() {  # lib_of <dir>: путь к собранному .dylib
    find "$1" -maxdepth 1 -name '*.dylib' | head -1
}
meta_of() { find "$1" -maxdepth 1 -name '*.wmMeta' | head -1; }

# ── Домашний каталог прогона ───────────────────────────────────────────────────
RUN_ID="$(date +%H%M%S)-$$"
HOME_DIR="$WORK/runs/$RUN_ID-$MODE"
GAME_DIR="$HOME_DIR/game"
# Сервер прошлого прогона этого же каталога держит порт и мир: гасим его до старта.
# Пока мы держим lock, таких процессов быть не должно — значит это хвосты.
LEFTOVERS="$(pgrep -f "wmloader.home=$HOME_DIR( |$)" 2>/dev/null || true)"
if [ -n "$LEFTOVERS" ]; then
    say "хвосты убираю процессы прошлых прогонов режима $MODE: $(echo "$LEFTOVERS" | tr '\n' ' ')"
    kill -TERM $LEFTOVERS 2>/dev/null || true
    sleep 3
    LEFTOVERS="$(pgrep -f "wmloader.home=$HOME_DIR( |$)" 2>/dev/null || true)"
    [ -n "$LEFTOVERS" ] && kill -KILL $LEFTOVERS 2>/dev/null || true
fi
SERVER_PORT="${WM_SERVER_PORT:-$(free_port)}"
rm -rf "$HOME_DIR"
mkdir -p "$HOME_DIR/profiles" "$HOME_DIR/mods" "$GAME_DIR"

PROFILE=""
for profile_dir in "$WORK/agent-tree/java/profiles" "$ROOT/java/profiles"; do
    [ -d "$profile_dir" ] || continue
    PROFILE="$(find "$profile_dir" -maxdepth 1 -name '*.json' | head -1)"
    [ -n "$PROFILE" ] && break
done
[ -n "$PROFILE" ] || precondition_fail "нет профиля версии в java/profiles/"
cp "$PROFILE" "$HOME_DIR/profiles/"

place_mod() {  # place_mod <каталог-в-mods> <каталог сборки> [--corrupt]
    local target="$HOME_DIR/mods/$1" built="$2" corrupt="${3:-}"
    mkdir -p "$target"
    cp "$(lib_of "$built")" "$(meta_of "$built")" "$target/"
    if [ "$corrupt" = "--corrupt" ]; then
        # Портим последний байт .dylib: binary_hash перестаёт сходиться, код остаётся целым.
        python3 - "$target" <<'PY'
import glob, os, sys
lib = glob.glob(os.path.join(sys.argv[1], "*.dylib"))[0]
with open(lib, "r+b") as handle:
    handle.seek(-1, os.SEEK_END)
    last = handle.read(1)
    handle.seek(-1, os.SEEK_END)
    handle.write(bytes([last[0] ^ 0xFF]))
PY
    fi
}

case "$MODE" in
    positive)               place_mod livetick "$WORK/mods/tick" ;;
    server)                 place_mod livetick "$WORK/mods/tick" ;;
    content)                place_mod livetick "$WORK/mods/tick" ;;
    broken-hash)            place_mod 01-broken "$WORK/mods/broken" --corrupt
                            place_mod 02-livetick "$WORK/mods/tick" ;;
    crash-init|no-fault)    place_mod 01-crash "$WORK/mods/crash"
                            place_mod 02-livetick "$WORK/mods/tick" ;;
    crash-abort)            place_mod 01-abort "$WORK/mods/abort"
                            place_mod 02-livetick "$WORK/mods/tick" ;;
    stack-overflow)         place_mod 01-stack "$WORK/mods/stack"
                            place_mod 02-livetick "$WORK/mods/tick" ;;
    flagship)               place_mod flagship "$WORK/mods/flagship" ;;
    both)                   place_mod 01-broken "$WORK/mods/broken" --corrupt
                            place_mod 02-crash "$WORK/mods/crash"
                            place_mod 03-livetick "$WORK/mods/tick" ;;
esac

cat > "$HOME_DIR/wmloader.json" <<JSON
{
  "profile": "minecraft-26.3",
  "profilesDir": "profiles",
  "modsDir": "mods",
  "nativeLib": "$NATIVE_LIB",
  "mode": "agent",
  "side": "$([ "$SERVER_MODE" = 1 ] && echo server || echo client)",
  "strict": false,
  "verify": true,
  "contentProviders": [$([ "$MODE" = "flagship" ] && echo '"net.wmloader.examples.lantern.LanternContent"')],
  "events": [$([ "$MODE" = "flagship" ] \
      && echo '{"id": 1004, "fqn": "org.wmloader.examples.lantern/TickPayload"}, {"id": 1100, "fqn": "org.wmloader.examples.lantern/UseEvent"}' \
      || echo '{"id": 1, "fqn": "org.wmloader.livetest/TickData"}')],
  "tickEventId": $([ "$MODE" = "flagship" ] && echo 1004 || echo 1),
  "loadBuild": false,
  "pumpBudgetMicros": 2000,
  "contentFile": "content.json",
  "verifyCreative": $([ "$MODE" = "content" ] || [ "$MODE" = "flagship" ] && echo true || echo false)
}
JSON

if [ "$MODE" = "content" ]; then
    # Блок и предмет объявляются данными: JsonContent создаёт Block/Item/BlockItem отражением,
    # а CreativeTabBridge проверяет, что они реально попали в вкладки креатива.
    cat > "$HOME_DIR/content.json" <<'JSON'
{
  "blocks": [{ "id": "wmlive:probe_cube", "hardness": 1.5 }],
  "items": [{ "id": "wmlive:probe_dust", "stack": 64 }],
  "blockItems": ["wmlive:probe_cube"]
}
JSON
fi

# ── Запуск клиента ────────────────────────────────────────────────────────────
CLIENT_LOG="$WORK/logs/client-$MODE-$RUN_ID.out"
CORE_LOG="$HOME_DIR/logs/wmloader.log"
: > "$CLIENT_LOG"

if [ "$SERVER_MODE" = 1 ]; then
    # Сервер без окна: тот же агент, то же ядро и тот же мод, но тики идут из
    # MinecraftServer.tickServer. Нужен, чтобы проверять цепочку события тика там,
    # где открывать окно нельзя или не нужно.
    SERVER_DIR="$GAME_DIR/server"
    mkdir -p "$SERVER_DIR"
    printf 'eula=true\n' > "$SERVER_DIR/eula.txt"
    cat > "$SERVER_DIR/server.properties" <<PROPS
online-mode=false
level-type=minecraft:flat
spawn-protection=0
max-tick-time=-1
sync-chunk-writes=false
server-port=$SERVER_PORT
PROPS
    CMD=(
        "$JAVA"
        --enable-native-access=ALL-UNNAMED
        "-javaagent:$AGENT"
        "-Dwmloader.home=$HOME_DIR"
        "-Dwmloader.java=$JAVA_MAJOR"
        -Xms512m -Xmx2G
        -cp "$CLIENT_JAR:$CLASSPATH${FLAGSHIP_CONTENT_JAR:+:$FLAGSHIP_CONTENT_JAR}"
        net.minecraft.server.Main
        --nogui
    )
else
    CMD=(
        "$JAVA"
        -XstartOnFirstThread
        --enable-native-access=ALL-UNNAMED
        "-javaagent:$AGENT"
        "-Dwmloader.home=$HOME_DIR"
        "-Dwmloader.java=$JAVA_MAJOR"
        -Xms512m -Xmx"${WM_XMX:-1G}"
        -cp "$CLIENT_JAR:$CLASSPATH${FLAGSHIP_CONTENT_JAR:+:$FLAGSHIP_CONTENT_JAR}"
        "$MAIN_CLASS"
        --username LiveTest
        --version "$VERSION_ID"
        --gameDir "$GAME_DIR"
        --assetsDir "$ASSETS"
        --assetIndex "$ASSET_INDEX"
        --uuid 00000000000000000000000000000001
        --accessToken 0
        --versionType release
        --width "$WINDOW_W"
        --height "$WINDOW_H"
    )
fi
log "cmd=${CMD[*]}"

say "запуск  $([ "$SERVER_MODE" = 1 ] && echo "сервер (без окна)" || echo "клиент"), лог $CLIENT_LOG"
if [ "$SERVER_MODE" = 1 ]; then
    # Сервер считает cwd своим каталогом игры (eula.txt, world, crash-reports).
    ( cd "$SERVER_DIR" && exec "${CMD[@]}" ) > "$CLIENT_LOG" 2>&1 &
else
    "${CMD[@]}" > "$CLIENT_LOG" 2>&1 &
fi
GAME_PID=$!

STOPPED_BY_US=0
EXIT_CODE=""
stop_game() {
    local pid="$1" waited=0
    kill -TERM "$pid" 2>/dev/null || true
    while kill -0 "$pid" 2>/dev/null; do
        waited=$((waited + 1))
        [ "$waited" -ge "$GRACE" ] && break
        sleep 1
    done
    if kill -0 "$pid" 2>/dev/null; then
        say "клиент не завершился по SIGTERM за ${GRACE}s — SIGKILL"
        kill -KILL "$pid" 2>/dev/null || true
        sleep 1
    fi
}

# Ждём готовность игры: клиент — титульный экран (до него не отрисовано ни одного кадра),
# сервер — строку "Done (" после генерации мира и запуска тиков.
READY_PATTERN="startup title-screen"
[ "$SERVER_MODE" = 1 ] && READY_PATTERN='Done ('
started=0
deadline=$((SECONDS + STARTUP_TIMEOUT))
while [ "$SECONDS" -lt "$deadline" ]; do
    if grep -qF "$READY_PATTERN" "$CLIENT_LOG" 2>/dev/null; then
        started=1
        break
    fi
    if ! kill -0 "$GAME_PID" 2>/dev/null; then
        break
    fi
    sleep 1
done
say "старт   $([ "$started" = 1 ] && echo "готовность через $SECONDS с" || echo "готовности не дождались за ${STARTUP_TIMEOUT} с")"

SHOT_PATH=""
SHOT_NOTE=""
if [ "$started" = 1 ] && [ "$SHOT" = 1 ] && [ "$SERVER_MODE" = 0 ] && kill -0 "$GAME_PID" 2>/dev/null; then
    sleep 3   # даём титульному экрану отрисоваться (панорама + atlas GUI)
    SHOT_PATH="$RENDERS/live-$MODE.png"
    if note="$(bash "$SCRIPT_DIR/shot.sh" "$GAME_PID" "$SHOT_PATH" Minecraft 2>&1)"; then
        say "скриншот $SHOT_PATH ($note)"
    else
        SHOT_NOTE="скриншот не снят: $note"
        SHOT_PATH=""
        say "скриншот НЕ снят: $note"
    fi
fi

# Держим клиент, пока мод не насчитает нужное число событий тика (или не выйдет время).
if [ "$started" = 1 ] && kill -0 "$GAME_PID" 2>/dev/null; then
    deadline=$((SECONDS + RUN_SECONDS))
    while [ "$SECONDS" -lt "$deadline" ]; do
        heartbeats=$(grep -c "livetest: тиков" "$CLIENT_LOG" 2>/dev/null || true)
        [ "${heartbeats:-0}" -ge "$TICK_TARGET" ] && break
        kill -0 "$GAME_PID" 2>/dev/null || break
        sleep 1
    done
fi

if kill -0 "$GAME_PID" 2>/dev/null; then
    STOPPED_BY_US=1
    stop_game "$GAME_PID"
fi
set +e
wait "$GAME_PID" 2>/dev/null
EXIT_CODE=$?
set -e

say "итог    код клиента $EXIT_CODE$([ "$STOPPED_BY_US" = 1 ] && echo ' (погашен тестом)')"
say "логи    $CLIENT_LOG"
say "        $CORE_LOG"

# ── Проверки ──────────────────────────────────────────────────────────────────
set +e
bash "$SCRIPT_DIR/check_log.sh" \
    --mode "$MODE" \
    --ready "$([ "$SERVER_MODE" = 1 ] && echo server || echo client)" \
    --client "$CLIENT_LOG" \
    --core "$CORE_LOG" \
    --exit-code "$EXIT_CODE" \
    --stopped-by-test "$STOPPED_BY_US" \
    --game-dir "$([ "$SERVER_MODE" = 1 ] && echo "$GAME_DIR/server" || echo "$GAME_DIR")" \
    --shot "${SHOT_PATH:-}" \
    --shot-note "${SHOT_NOTE:-}"
CHECK_CODE=$?
set -e

ln -sfn "$(basename "$CLIENT_LOG")" "$WORK/logs/last-$MODE.out" 2>/dev/null || true
if [ -n "${SHOT_PATH:-}" ]; then
    say "скриншот: $SHOT_PATH"
fi
say "полный лог клиента: $CLIENT_LOG"
say "лог ядра: $CORE_LOG"
exit "$CHECK_CODE"
