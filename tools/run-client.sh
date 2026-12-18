#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Тонкий делегат к Gradle-задачам потока java. Единственный источник правды — задачи
# `runClient`/`runServer` в java/build.gradle(.kts): здесь только проверки предусловий,
# прокидывание свойств и показ логов. Своей команды запуска нет намеренно — иначе две
# параллельные реализации разъедутся.
#
#   tools/run-client.sh                 клиент (откроется окно игры)
#   tools/run-client.sh --server        dedicated-сервер (без окна — годится для автопроверок)
#   tools/run-client.sh --wait 120      ждать окончания, затем показать последние строки лога
#   tools/run-client.sh --version 0.2.0 --mods build/example/mods
#
# Переменные: JAVA_HOME (JDK 25), WMLOADER_MC_HOME (каталог Minecraft),
#             GRADLE_USER_HOME (кэш Gradle), WMLOADER_LOG_LINES (по умолчанию 60).

set -u

root="$(cd "$(dirname "$0")/.." && pwd)"
java_dir="$root/java"
target="runClient"
version=""
mods=""
log_lines="${WMLOADER_LOG_LINES:-60}"
mc_home="${WMLOADER_MC_HOME:-$HOME/Library/Application Support/minecraft}"

while [ $# -gt 0 ]; do
    case "$1" in
        --server) target="runServer"; shift ;;
        --client) target="runClient"; shift ;;
        --version) version="${2:-}"; shift 2 ;;
        --mods) mods="${2:-}"; shift 2 ;;
        --mc-home) mc_home="${2:-}"; shift 2 ;;
        --lines) log_lines="${2:-60}"; shift 2 ;;
        -h|--help) sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "run-client: неизвестный аргумент $1" >&2; exit 2 ;;
    esac
done

die() { echo "run-client: $*" >&2; exit 2; }

# ── предусловия ───────────────────────────────────────────────────────────
[ -x "$java_dir/gradlew" ] || die "нет java/gradlew — соберите wrapper (см. README, раздел Gradle)"
[ -f "$java_dir/build.gradle" ] || [ -f "$java_dir/build.gradle.kts" ] ||
    die "java/ ещё не Gradle-проект: нет build.gradle(.kts)"

if grep -q "$target" "$java_dir"/build.gradle* 2>/dev/null; then
    :
else
    echo "run-client: задача $target ещё не готова — её пишет поток java." >&2
    echo "            смотрите java/README.md и java/build.gradle.kts; своей команды запуска" >&2
    echo "            этот скрипт не изобретает, чтобы не разойтись с Gradle-задачей." >&2
    exit 3
fi

# Официальная установка внутри проекта важнее пользовательского каталога.
if [ -z "${WMLOADER_MC_HOME:-}" ] && [ -d "$root/runtime/26.3" ]; then
    mc_home="$root/runtime/26.3"
fi
version_for_home=$(basename "$mc_home")
[ -z "${version:-}" ] && version="$version_for_home"

java_bin="${JAVA_HOME:+$JAVA_HOME/bin/}java"
command -v "$java_bin" >/dev/null 2>&1 || die "нет java — задайте JAVA_HOME на JDK 25"
java_major=$("$java_bin" -version 2>&1 | head -1 | sed -n 's/.*version "\([0-9]*\).*/\1/p')
[ "${java_major:-0}" -ge 25 ] || die "нужна Java 25, найдена ${java_major:-неизвестно}"

if [ -f "$mc_home/$(basename "$mc_home").json" ] || [ -d "$mc_home/versions" ]; then
    :
else
    die "нет установленного Minecraft: $mc_home (скачайте: tools/fetch-vanilla.sh, или задайте WMLOADER_MC_HOME)"
fi
[ -d "$mc_home/assets" ] || echo "run-client: предупреждение: в $mc_home нет assets — клиент докачает при первом запуске" >&2

agent_jar=""
for candidate in "$java_dir/wmloader-agent.jar" "$root/build/java/wmloader-agent.jar" \
                 "$root/dist/share/wmloader/wmloader-agent.jar"; do
    [ -f "$candidate" ] && agent_jar="$candidate" && break
done
[ -n "$agent_jar" ] || die "нет wmloader-agent.jar — соберите: (cd java && ./gradlew assemble) или java/build.sh"

if [ -z "$version" ]; then
    version=$(git -C "$root" describe --tags --always 2>/dev/null || echo "dev")
fi
if [ -n "$mods" ] && [ ! -d "$mods" ]; then
    die "нет каталога модов: $mods"
fi

# Пустой каталог модов — не поломка: ядро скажет «0 модов», игра запустится.
mods_dir="$java_dir/run/mods"
if [ -z "$mods" ] && [ -d "$mods_dir" ] && [ -z "$(find "$mods_dir" -mindepth 1 -maxdepth 1 2>/dev/null | head -1)" ]; then
    echo "run-client: модов нет — запускаю без них."
    echo "            положите мод в ${mods_dir#$root/} или соберите пример:"
    echo "            WRKMINE_STDLIB=... wrkmine build examples/hello-block/mod --out build/example"
fi

logs_dir="$java_dir/run/logs"
mkdir -p "$logs_dir" 2>/dev/null || true

echo "run-client: $target через java/gradlew"
echo "  java:   $java_bin ($java_major)"
echo "  агент:  ${agent_jar#$root/}"
echo "  версия: $version${mods:+   моды: $mods}"
echo "  мир:    $mc_home"
echo "  логи:   ${logs_dir#$root/}"

# Прокидываем только то, о чём договорились: версия и каталог модов. Остальное —
# забота Gradle-задачи, иначе свойства разъедутся с её ожиданиями.
gradle_args=(--no-daemon "$target" "-Pversion=$version" "-PminecraftHome=$mc_home")
[ -n "$mods" ] && gradle_args+=("-Pmods=$mods")

# ── запуск: единственный источник правды — Gradle-задача ──────────────────
( cd "$java_dir" && ./gradlew "${gradle_args[@]}" )
status=$?

echo
if [ -d "$logs_dir" ]; then
    newest=$(ls -1t "$logs_dir"/* 2>/dev/null | head -1)
    if [ -n "$newest" ]; then
        echo "run-client: последние строки ${newest#$root/}"
        tail -n "$log_lines" "$newest"
    else
        echo "run-client: в ${logs_dir#$root/} пока нет логов"
    fi
fi
exit "$status"
