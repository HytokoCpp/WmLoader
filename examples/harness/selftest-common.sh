#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Общая часть selftest.sh примеров: поиск компилятора WrkMine, сборка нативного
# ядра и хоста-харнесса. Подключается через `source`:
#
#   source "$(dirname "$0")/../harness/selftest-common.sh"
#   wml_prepare "имя-примера"      # рабочий каталог, компилятор, ядро, хост
#   wml_build_mod <src-dir> <out-dir>
#
# Переменные окружения (все необязательные):
#   WRKMINE_BIN           путь к компилятору (по умолчанию ~/Documents/wrk-tags/v1.1.4/build/wrkmine)
#   WRKMINE_STDLIB        каталог stdlib WrkMine
#   WMLOADER_CORE_BUILD   каталог сборки ядра (по умолчанию $TMPDIR/wmlo-examples-core)
#   WMLOADER_WORK         рабочий каталог примера (по умолчанию $TMPDIR/wmlo-example-<имя>)

set -u

wml_repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)

wml_die() {
    echo "FAIL $*" >&2
    exit 1
}

wml_ok() {
    echo "ok   $*"
}

# Подготовка: рабочий каталог, компилятор, собранное ядро и хост.
wml_prepare() {
    local name=$1 tmp
    tmp=${TMPDIR:-/tmp}
    tmp=${tmp%/}
    wml_work=${WMLOADER_WORK:-$tmp/wmlo-example-$name}
    wml_core=${WMLOADER_CORE_BUILD:-$tmp/wmlo-examples-core}
    mkdir -p "$wml_work" || wml_die "нет рабочего каталога $wml_work"

    # По умолчанию — компилятор из тега (стабильный контракт), рабочее дерево WrkMine
    # берётся только если тега нет.
    local candidates="${WRKMINE_BIN:-} $HOME/Documents/wrk-tags/v1.1.4/build/wrkmine \
$HOME/Documents/wrk-tags/v1.1.2/bin/wrkmine $HOME/Documents/WrkMine/build/wrkmine"
    wml_wrkmine=""
    for candidate in $candidates; do
        if [ -n "$candidate" ] && [ -x "$candidate" ]; then
            wml_wrkmine=$candidate
            break
        fi
    done
    if [ -z "$wml_wrkmine" ] && command -v wrkmine >/dev/null 2>&1; then
        wml_wrkmine=$(command -v wrkmine)
    fi
    [ -n "$wml_wrkmine" ] || wml_die "компилятор WrkMine не найден — задайте WRKMINE_BIN"

    # stdlib по умолчанию — из установки WrkMine (если есть), иначе рядом с бинарём тега.
    wml_stdlib=${WRKMINE_STDLIB:-}
    if [ -z "$wml_stdlib" ] && [ -d "$HOME/Documents/WrkMine/stdlib" ]; then
        wml_stdlib="$HOME/Documents/WrkMine/stdlib"
    fi
    if [ -z "$wml_stdlib" ]; then
        wml_stdlib=$(cd "$(dirname "$wml_wrkmine")/.." && pwd)/stdlib
    fi
    if [ -d "$wml_stdlib" ]; then
        export WRKMINE_STDLIB="$wml_stdlib"
    else
        unset WRKMINE_STDLIB
    fi

    echo "== wrkmine: $wml_wrkmine"
    "$wml_wrkmine" --version 2>&1 | head -1 | sed 's/^/   /'
    echo "== рабочая копия: $wml_work"

    wml_ensure_core
    wml_build_host
}

# Ядро собирается один раз на машину и дальше только досборкой: selftest не
# должен зависеть от того, настроен ли у кого-то ещё /tmp/wmlo5-build.
wml_ensure_core() {
    local native_lib="$wml_core/native/libwmloader.dylib"
    if [ ! -f "$wml_core/CMakeCache.txt" ]; then
        echo "== конфигурация ядра: $wml_core"
        cmake -G Ninja -S "$wml_repo" -B "$wml_core" \
              -DWMLOADER_BUILD_NATIVE=ON \
              -DWMLOADER_BUILD_TESTS=OFF \
              -DWMLOADER_BUILD_JAVA=OFF \
              -DWMLOADER_WRKMINE_BIN="$wml_wrkmine" \
              -DWMLOADER_WRKMINE_STDLIB="$wml_stdlib" \
              >"$wml_work/core-configure.log" 2>&1 ||
            wml_die "cmake не сконфигурировал ядро — см. $wml_work/core-configure.log"
    fi
    cmake --build "$wml_core" --target wmloader >"$wml_work/core-build.log" 2>&1 ||
        wml_die "ядро не собралось — см. $wml_work/core-build.log"
    [ -f "$native_lib" ] || wml_die "нет $native_lib после сборки"
    wml_core_lib=$native_lib
    wml_ok "ядро собрано: $native_lib"
}

wml_build_host() {
    wml_host="$wml_work/wmlo_example_host"
    local source="$wml_repo/examples/harness/wmlo_example_host.cpp"
    if [ ! -x "$wml_host" ] || [ "$source" -nt "$wml_host" ]; then
        c++ -std=c++17 -O1 -I"$wml_repo/native/include" "$source" \
            -L"$(dirname "$wml_core_lib")" -lwmloader \
            -Wl,-rpath,"$(dirname "$wml_core_lib")" -o "$wml_host" ||
            wml_die "хост-харнесс не собрался"
    fi
    wml_ok "хост собран: $wml_host"
}

# Пакет `org.wmloader.api` из store — для примеров, которые зовут мост ядра через
# официальный API. Компилятор обязан быть >= 1.1.2: в мете старого пакета нет
# native-обёрток `wm$…$Wm$…`, и вызов моста из мода тогда обрывается.
wml_ensure_api_store() {
    wml_store="$wml_work/store"
    local versioned="$wml_store/org.wmloader.api/1.0.0"
    if [ -f "$versioned/WmLoaderApi.wmMeta" ]; then
        export WRKMINE_STORE="$wml_store"
        wml_ok "пакет org.wmloader.api уже в store: $wml_store"
        return 0
    fi
    local src="$wml_work/api-src"
    rm -rf "$src"
    cp -R "$wml_repo/native/api/org.wmloader.api" "$src" ||
        wml_die "не скопировался пакет org.wmloader.api"
    sed -i '' "s|@WMLOADER_LIB@|$wml_core_lib|g" "$src/org/wmloader/api/Wm.wmLink" ||
        wml_die "не подставился путь к ядру в Wm.wmLink"
    if ! "$wml_wrkmine" build "$src" --out "$wml_work/api-out" >"$wml_work/api-build.log" 2>&1; then
        cat "$wml_work/api-build.log" >&2
        wml_die "пакет org.wmloader.api не собрался"
    fi
    mkdir -p "$versioned"
    cp "$wml_work/api-out/WmLoaderApi.wmMeta" "$wml_work/api-out/libWmLoaderApi.dylib" \
        "$versioned/" || wml_die "пакет org.wmloader.api не лёг в store"
    export WRKMINE_STORE="$wml_store"
    wml_ok "пакет org.wmloader.api собран в store ($("$wml_wrkmine" --version | head -1))"
}

# Копия исходников мода в рабочий каталог с подстановкой абсолютного пути к ядру
# вместо `@WMLOADER_LIB@` в `.wmLink` (в репозитории путь машины не хранится —
# его подставляет установщик загрузчика, здесь это делает selftest).
wml_stage_mod() {
    rm -rf "$wml_work/src"
    cp -R "$1" "$wml_work/src" || wml_die "не скопировались исходники мода"
    local link
    for link in $(find "$wml_work/src" -name "*.wmLink"); do
        sed -i '' "s|@WMLOADER_LIB@|$wml_core_lib|g" "$link" ||
            wml_die "не подставился путь к ядру в $link"
    done
    wml_mod_src="$wml_work/src"
    wml_ok "исходники подготовлены: путь к ядру подставлен в .wmLink"
}

# wml_build_mod <каталог с .wmMod> <каталог вывода>
wml_build_mod() {
    local src=$1 out=$2
    rm -rf "$out"
    if ! "$wml_wrkmine" build "$src" --out "$out" >"$wml_work/wrkmine.log" 2>&1; then
        cat "$wml_work/wrkmine.log" >&2
        wml_die "wrkmine build $src упал"
    fi
    sed 's/^/   /' "$wml_work/wrkmine.log"
    wml_ok "мод собран: $src"
}
