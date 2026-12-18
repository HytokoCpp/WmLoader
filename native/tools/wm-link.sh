#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Генератор шаблона `.wmLink` для мода со СВОИМ типом события.
#
# Штатный пакет `org.wmloader.api` объявляет `subscribe(handler: (GameEvent) -> void)`,
# поэтому мод с собственным payload-типом не может передать туда свой обработчик.
# Обходной путь без языковых доработок: тот же C-символ моста (`wml_subscribe2`),
# но объявленный в .wmLink самого мода — с типом обработчика под свой payload.
#
#   tools/wm-link.sh --event com.wml.local/LocalPayload \
#                    [--pkg com.wml.local] [--type WmLocal] [--out <каталог|файл>] \
#                    [--loader /path/to/libwmloader.dylib]
#
# Без --pkg пакет берётся из --event; без --out файл печатается в stdout;
# без --loader путь к ядру остаётся плейсхолдером @WMLOADER_LIB@ (его подставляет
# установщик загрузчика).
set -u

event=""
pkg=""
out=""
loader="@WMLOADER_LIB@"
type_name="WmLocal"

while [ $# -gt 0 ]; do
    case "$1" in
        --event) event=${2:-}; shift 2 ;;
        --pkg) pkg=${2:-}; shift 2 ;;
        --out) out=${2:-}; shift 2 ;;
        --loader) loader=${2:-}; shift 2 ;;
        --type) type_name=${2:-WmLocal}; shift 2 ;;
        -h|--help)
            sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'
            exit 0 ;;
        *) echo "неизвестный аргумент: $1" >&2; exit 2 ;;
    esac
done

if [ -z "$event" ]; then
    echo "нужен --event <пакет>/<Тип>, например --event com.wml.local/LocalPayload" >&2
    exit 2
fi
case "$event" in
    */*) ;;
    *) echo "--event должен быть вида <пакет>/<Тип>" >&2; exit 2 ;;
esac

event_pkg=${event%%/*}
event_type=${event##*/}
[ -n "$pkg" ] || pkg=$event_pkg

generate() {
    cat <<EOF
pkg $pkg
// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0

// Сгенерировано tools/wm-link.sh для события $event.
// Это локальный мост: тот же C-символ ядра (\`wml_subscribe2\`), но обработчик
// объявлен с типом payload'а этого мода — так мод со своим типом события может
// подписаться без языковых доработок.
// Когда в штатном \`org.wmloader.api/Wm\` появится обобщённый \`subscribe\`,
// замените этот блок на \`use org.wmloader.api -> Wm\`.

native $type_name from "$loader" 1.0 @abi(c) {
    pub fun subscribe(eventId: i32, prio: i32, handler: ($event_type) -> void) -> i32 @native("wml_subscribe2") !io
    pub fun unsubscribe(eventId: i32, handler: ($event_type) -> void) -> i32 @native("wml_unsubscribe2") !io
    pub fun registerEvent(eventId: i32, typeName: str) -> i32 @native("wml_register_event2") !io
    pub fun setTickEvent(eventId: i32) -> i32 @native("wml_set_tick_event") !io
    pub fun query(key: i32) -> i64 @native("wml_query_v") !io
    pub fun queryF64(key: i32) -> f64 @native("wml_query_f64_v") !io
    pub fun submit(desc: i32, a: i64, b: i64) -> i32 @native("wml_submit3") !io
    pub fun takeResult(seq: i64) -> i64 @native("wml_take_result_v") !io
    pub fun takeStatus(seq: i64) -> i32 @native("wml_take_status_v") !io
    pub fun unload(modId: str) -> i32 @native("wml_unload_mod2") !io
    pub fun log(level: i32, text: str) -> void @native("wml_log2") !io
}
EOF
}

# WrkMine требует, чтобы имя файла совпадало с именем объявленного типа
# (<Тип>.wmLink). Если --out указывает на каталог (или оканчивается на «/»),
# имя файла соберём из --type (по умолчанию WmLocal).
if [ -n "$out" ]; then
    case "$out" in
        */) out="${out}${type_name}.wmLink" ;;
        *)
            if [ -d "$out" ]; then
                out="${out%/}/${type_name}.wmLink"
            fi ;;
    esac
fi

if [ -n "$out" ]; then
    mkdir -p "$(dirname "$out")"
    generate >"$out"
    echo "сгенерировано: $out (событие $event, пакет $pkg)" >&2
else
    generate
fi
