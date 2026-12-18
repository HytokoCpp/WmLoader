#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Установка и удаление: `wmprofile install` раскладывает артефакты, конфиг и профиль в
# домашний каталог загрузчика, `uninstall --purge` убирает всё до пустого каталога.
# Работает в песочнице: minecraft-home — временный каталог со ссылками на настоящие
# versions/ и libraries, в лаунчер ничего не пишется (--no-launcher-install).
set -u

wmprofile=""
minecraft_home=""
loader_jar=""
agent_jar=""
work=""

usage() {
    echo "usage: install_check.sh --wmprofile <bin> --minecraft-home <dir> --loader-jar <jar>"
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
if [ ! -d "$minecraft_home/versions" ] &&
   [ ! -f "$minecraft_home/$(basename "$minecraft_home").json" ]; then
    echo "SKIP: установленного Minecraft нет ($minecraft_home)"
    exit 77
fi
if [ -z "$loader_jar" ] || [ ! -f "$loader_jar" ]; then
    echo "SKIP: нет jar загрузчика; соберите -DWMLOADER_BUILD_JAVA=ON"
    exit 77
fi
[ -n "$agent_jar" ] && [ -f "$agent_jar" ] || agent_jar="$loader_jar"

# Все ссылки в песочнице делаем от абсолютного пути, иначе они повиснут.
minecraft_home=$(cd "$minecraft_home" 2>/dev/null && pwd) || minecraft_home="${minecraft_home}"

pass=0
fail=0
ok() { echo "ok   $1"; pass=$((pass + 1)); }
bad() { echo "FAIL $1"; shift; printf '%s\n' "$@" 2>/dev/null; fail=$((fail + 1)); }

sandbox="$work/minecraft"
home="$work/loader-home"
rm -rf "$work" && mkdir -p "$sandbox" || exit 1
if [ -d "$minecraft_home/versions" ]; then
    ln -s "$minecraft_home/versions" "$sandbox/versions"
else
    # Плоская раскладка runtime/<id>: json и client.jar лежат прямо в каталоге версии.
    id=$(basename "$minecraft_home")
    [ -f "$minecraft_home/$id.json" ] && ln -s "$minecraft_home/$id.json" "$sandbox/$id.json"
    [ -f "$minecraft_home/client.jar" ] && ln -s "$minecraft_home/client.jar" "$sandbox/client.jar"
fi
[ -d "$minecraft_home/libraries" ] && ln -s "$minecraft_home/libraries" "$sandbox/libraries"
[ -d "$minecraft_home/assets" ] && ln -s "$minecraft_home/assets" "$sandbox/assets"

echo "== dry-run ничего не создаёт"
if out=$("$wmprofile" install --dry-run --minecraft-home "$sandbox" --home "$home" \
        --loader-jar "$loader_jar" --agent-jar "$agent_jar" 2>&1); then
    printf '%s\n' "$out" | grep -q '\[dry-run\]' && ok "dry-run печатает план"
else
    bad "dry-run упал" "$out"
fi
if [ -e "$home" ]; then bad "dry-run создал каталог $home"; else ok "dry-run не создал ни одного файла"; fi

echo
echo "== установка"
if ! out=$("$wmprofile" install --minecraft-home "$sandbox" --home "$home" \
        --no-launcher-install --loader-jar "$loader_jar" --agent-jar "$agent_jar" 2>&1); then
    bad "install упал" "$out"
    echo "install: $pass ok, $fail fail"
    exit 1
fi
printf '%s\n' "$out" | sed 's/^/     /'
for expected in wmloader.jar wmloader.json installed.json; do
    if [ -f "$home/$expected" ]; then ok "есть $expected"; else bad "нет $expected"; fi
done
profile_count=$(find "$home/profiles" -name '*.json' 2>/dev/null | wc -l | tr -d ' ')
if [ "$profile_count" -ge 1 ]; then ok "профиль скопирован в profiles/"; else bad "нет профиля в profiles/"; fi
loader_profile=$(find "$home/profiles" -name '*.json' 2>/dev/null | head -1)
if [ -n "$loader_profile" ] && grep -q '"schema": 1' "$loader_profile"; then
    ok "в profiles/ лежит профиль загрузчика (schema 1), а не лаунчерный"
else
    bad "в profiles/ не профиль загрузчика" "$(head -5 "$loader_profile" 2>/dev/null)"
fi
profile_line=$(grep '"profile"' "$home/wmloader.json" 2>/dev/null | head -1)
case "$profile_line" in
    *'"minecraft-'*) ok "конфиг ссылается на профиль загрузчика ($profile_line)" ;;
    *) bad "конфиг ссылается не на профиль загрузчика" "${profile_line:-нет строки profile}" ;;
esac
if grep -q '"contentProviders"' "$home/wmloader.json" 2>/dev/null; then
    ok "wmloader.json содержит ожидаемые ключи"
else
    bad "wmloader.json без contentProviders" "$(cat "$home/wmloader.json" 2>/dev/null)"
fi
launcher_profile=$(find "$home/versions" -name '*.json' 2>/dev/null | head -1)
if [ -n "$launcher_profile" ] && grep -q 'org.wmloader:wmloader' "$launcher_profile"; then
    ok "в лаунчерном профиле есть наша библиотека"
else
    bad "в лаунчерном профиле нет библиотеки org.wmloader" "${launcher_profile:-нет профиля}"
fi

echo
echo "== launch-скрипт: пути существуют и --dry-run проходит"
launch_script=$(find "$home" -maxdepth 1 -name 'launch-*.sh' 2>/dev/null | head -1)
if [ -n "$launch_script" ] && [ -x "$launch_script" ]; then
    ok "launch-скрипт создан: $(basename "$launch_script")"
    if grep -q '<out>/game' "$launch_script" 2>/dev/null || grep -q '/game/wmloader/wmloader.jar' "$launch_script"; then
        bad "в launch-скрипте старый путь агента <out>/game/..." "$(grep -n 'wmloader.jar' "$launch_script" | head -3)"
    else
        ok "путь к агенту не из устаревшей раскладки"
    fi
    if out=$("$launch_script" --dry-run 2>&1); then
        if printf '%s\n' "$out" | grep -q 'раскладка на месте'; then
            ok "launch --dry-run: все файлы на месте"
        else
            bad "launch --dry-run не подтвердил раскладку" "$out"
        fi
        if printf '%s\n' "$out" | grep -q -- '-javaagent:'; then
            ok "в команде есть -javaagent"
        else
            bad "в команде нет -javaagent" "$out"
        fi
    else
        bad "launch --dry-run упал" "$out"
    fi
else
    bad "launch-скрипт не создан" "$(ls "$home" 2>/dev/null | head -5)"
fi

echo
echo "== установка с Prism: компонент и инстанс в отдельном prism-home"
prism_home="$work/prism"
if out=$("$wmprofile" install --minecraft-home "$sandbox" --home "$home" \
        --no-launcher-install --prism --prism-home "$prism_home" \
        --loader-jar "$loader_jar" --agent-jar "$agent_jar" 2>&1); then
    component=$(find "$prism_home/meta/org.wmloader" -name '*.json' 2>/dev/null | head -1)
    pack=$(find "$prism_home/instances" -name 'mmc-pack.json' 2>/dev/null | head -1)
    if [ -n "$component" ] && grep -q '"order": 100' "$component"; then
        ok "компонент Prism записан: $component"
    else
        bad "нет компонента Prism" "$(find "$prism_home" -maxdepth 3 2>/dev/null | head -5)"
    fi
    if [ -n "$pack" ] && grep -q 'org.wmloader' "$pack"; then
        ok "инстанс Prism ссылается на наш компонент"
    else
        bad "нет mmc-pack.json с нашим компонентом"
    fi
    if grep -q 'javaagent' "$component" 2>/dev/null; then
        ok "в компоненте есть -javaagent"
    else
        bad "в компоненте нет -javaagent"
    fi
else
    bad "установка с --prism упала" "$out"
fi

echo
echo "== повторная установка не перезаписывает конфиг без --force"
if out=$("$wmprofile" install --minecraft-home "$sandbox" --home "$home" \
        --no-launcher-install --loader-jar "$loader_jar" --agent-jar "$agent_jar" 2>&1); then
    if printf '%s\n' "$out" | grep -q 'уже существует'; then
        ok "конфиг защищён от перезаписи"
    else
        bad "повторная установка молча перезаписала конфиг" "$out"
    fi
else
    bad "повторная установка упала" "$out"
fi

echo
echo "== удаление"
if out=$("$wmprofile" uninstall --home "$home" --purge 2>&1); then
    printf '%s\n' "$out" | tail -2 | sed 's/^/     /'
    if [ -e "$home" ]; then
        bad "после uninstall --purge остались файлы" "$(find "$home" | head -5)"
    else
        ok "uninstall --purge убрал всё"
    fi
else
    bad "uninstall упал" "$out"
fi

echo
echo "install: $pass ok, $fail fail"
[ "$fail" -eq 0 ]
