#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# T12: генератор профиля запуска. Собирает профиль для установленной версии Minecraft и
# прогоняет все проверки P1–P11 (--strict --jvm-check) без запуска игры. Плюс отдельно
# проверяет режим classloader — он живёт только в нашем launch.sh, но профиль обязан быть валидным.
set -u

wmprofile=""
minecraft_home=""
loader_jar=""
agent_jar=""
work=""

usage() {
    echo "usage: profile_check.sh --wmprofile <bin> --minecraft-home <dir> --loader-jar <jar>"
    echo "                       [--agent-jar <jar>] --work <dir>"
    exit 2
}

while [ $# -gt 0 ]; do
    case "$1" in
        --wmprofile) wmprofile="$2"; shift 2 ;;
        --minecraft-home) minecraft_home="$2"; shift 2 ;;
        --loader-jar) loader_jar="$2"; shift 2 ;;
        --agent-jar) agent_jar="$2"; shift 2 ;;
        --work) work="$2"; shift 2 ;;
        *) usage ;;
    esac
done

[ -n "$wmprofile" ] && [ -n "$minecraft_home" ] && [ -n "$work" ] || usage
# Раскладки две: обычный .minecraft (versions/) и каталог версии (runtime/26.3).
if [ ! -d "$minecraft_home/versions" ] &&
   [ ! -f "$minecraft_home/$(basename "$minecraft_home").json" ]; then
    echo "SKIP: установленного Minecraft нет ($minecraft_home)"
    exit 77
fi
if [ -z "$loader_jar" ] || [ ! -f "$loader_jar" ]; then
    echo "SKIP: нет jar загрузчика (--loader-jar): ${loader_jar:-не задан}; соберите -DWMLOADER_BUILD_JAVA=ON"
    exit 77
fi
[ -n "$agent_jar" ] && [ -f "$agent_jar" ] || agent_jar="$loader_jar"

# Все ссылки в песочнице делаем от абсолютного пути, иначе они повиснут.
minecraft_home=$(cd "$minecraft_home" 2>/dev/null && pwd) || minecraft_home="${minecraft_home}"

pass=0
fail=0
ok() { echo "ok   $1"; pass=$((pass + 1)); }
bad() { echo "FAIL $1"; shift; printf '     %s\n' "$@" 2>/dev/null; fail=$((fail + 1)); }

rm -rf "$work/profile" && mkdir -p "$work/profile" || exit 1

echo "== T12: генерация профиля (автовыбор версии)"
if ! out=$("$wmprofile" generate --minecraft-home "$minecraft_home" \
        --loader-jar "$loader_jar" --agent-jar "$agent_jar" \
        --out "$work/profile" --target both --prism-home "$work/profile/prism" 2>&1); then
    bad "wmprofile generate упал" "$out"
    echo "profile: $pass ok, $fail fail"
    exit 1
fi
printf '%s\n' "$out" | sed 's/^/     /'
profile_json=$(printf '%s\n' "$out" | sed -n 's/^  + \(.*\.json\)$/\1/p' | head -1)
if [ -z "$profile_json" ] || [ ! -f "$profile_json" ]; then
    bad "генератор не назвал профиль" "$out"
    echo "profile: $pass ok, $fail fail"
    exit 1
fi
ok "профиль собран: $profile_json"

prism_pack=$(printf '%s\n' "$out" | sed -n 's/^  + \(.*mmc-pack\.json\)$/\1/p' | head -1)
if [ -n "$prism_pack" ] && [ -f "$prism_pack" ]; then
    prism_instance=$(dirname "$prism_pack")
    ok "Prism-инстанс собран: $prism_instance"
else
    bad "нет Prism-инстанса" "${prism_pack:-генератор не назвал mmc-pack.json}"
    prism_instance=""
fi

echo
echo "== P1–P11 (--strict --jvm-check), режим agent"
if out=$("$wmprofile" check "$profile_json" --minecraft-home "$minecraft_home" --strict \
        --jvm-check ${prism_instance:+--prism-instance "$prism_instance"} 2>&1); then
    printf '%s\n' "$out" | grep -E '^(ok|warn|SKIP|FAIL)' | sed 's/^/     /'
    ok "все проверки пройдены (предупреждения допустимы)"
else
    bad "проверки профиля не пройдены" "$out"
fi
if printf '%s\n' "$out" | grep -q 'FAIL'; then
    bad "в отчёте есть FAIL" "$out"
else
    ok "FAIL-ов в отчёте нет"
fi

echo
echo "== режим classloader: профиль тоже валиден"
if ! out=$("$wmprofile" generate --minecraft-home "$minecraft_home" \
        --loader-jar "$loader_jar" --agent-jar "$agent_jar" --mode classloader \
        --out "$work/profile-cl" --target standard 2>&1); then
    bad "генерация в режиме classloader упала" "$out"
else
    cl_json=$(printf '%s\n' "$out" | sed -n 's/^  + \(.*\.json\)$/\1/p' | head -1)
    if out=$("$wmprofile" check "$cl_json" --minecraft-home "$minecraft_home" --strict 2>&1); then
        ok "режим classloader: проверки пройдены"
    else
        bad "режим classloader: проверки не пройдены" "$out"
    fi
fi

echo
echo "== версия — параметр, а не константа"
if out=$("$wmprofile" versions --minecraft-home "$minecraft_home" --json 2>&1); then
    count=$(printf '%s\n' "$out" | grep -c '"id"')
    printf '%s\n' "$out" | grep -q '"missing_libraries"' &&
        ok "wmprofile versions видит $count установленных версий"
else
    bad "wmprofile versions упал" "$out"
fi

echo
echo "profile: $pass ok, $fail fail"
[ "$fail" -eq 0 ]
