#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: LicenseRef-PolyForm-Strict-1.0.0
#
# Ванильная установка Minecraft внутри проекта — чтобы не трогать пользовательский
# ~/Library/Application Support/minecraft и не лезть в модифицированные сборки.
#
#   tools/fetch-vanilla.sh                    версия 26.3 (по умолчанию) в runtime/26.3
#   tools/fetch-vanilla.sh --version 26.4.1   другая версия
#   tools/fetch-vanilla.sh --no-assets        без ресурсов (клиент запустится, но без звука/языков)
#   tools/fetch-vanilla.sh --assets-from DIR  взять assets из готового каталога (только чтение)
#
# Источник — официальный piston-meta Mojang. Каждый файл сверяется по sha1 из version json.
# Раскладка: runtime/<id>/{client.jar,server.jar,libraries/,assets/,<id>.json}.
# runtime/ — в .gitignore (гигабайты в репозитории не нужны).

set -u

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root" || exit 2

version="26.3"
assets=1
assets_from=""
while [ $# -gt 0 ]; do
    case "$1" in
        --version) version="${2:-}"; shift 2 ;;
        --no-assets) assets=0; shift ;;
        --assets-from) assets_from="${2:-}"; assets=0; shift 2 ;;
        -h|--help) sed -n '2,18p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "fetch-vanilla: неизвестный аргумент $1" >&2; exit 2 ;;
    esac
done
[ -n "$version" ] || { echo "fetch-vanilla: пустая версия" >&2; exit 2; }

target="runtime/$version"
mkdir -p "$target/libraries" "$target/assets/indexes" || exit 2

step() { echo "== $*"; }
die() { echo "fetch-vanilla: $*" >&2; exit 1; }

command -v curl >/dev/null 2>&1 || die "нужен curl"
command -v python3 >/dev/null 2>&1 || die "нужен python3 (разбор version json)"

manifest="$target/version_manifest_v2.json"
if [ ! -s "$manifest" ]; then
    step "манифест версий с piston-meta"
    curl -fsSL "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json" -o "$manifest" ||
        die "не удалось скачать манифест версий"
fi

url=$(python3 - "$manifest" "$version" <<'PY'
import json, sys
manifest, version = sys.argv[1], sys.argv[2]
data = json.load(open(manifest))
for entry in data["versions"]:
    if entry["id"] == version:
        print(entry["url"])
        break
else:
    sys.exit(3)
PY
) || die "версия $version не найдена в манифесте Mojang (есть ли такой официальный релиз?)"

version_json="$target/$version.json"
[ -s "$version_json" ] || curl -fsSL "$url" -o "$version_json" || die "не скачался version json"
step "version json: $version_json"

# Скачиваем и сверяем: client.jar, server.jar (если есть), библиотеки, индекс ресурсов.
python3 - "$version_json" "$target" "$assets" <<'PY'
import hashlib, json, os, subprocess, sys

version_json, target, assets_wanted = sys.argv[1], sys.argv[2], sys.argv[3] == "1"
data = json.load(open(version_json))
failures, downloaded, checked = [], 0, 0

def sha1(path):
    digest = hashlib.sha1()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()

def fetch(url, path, expected):
    global downloaded, checked
    if not url:
        return
    if not os.path.exists(path):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        result = subprocess.run(["curl", "-fsSL", url, "-o", path])
        if result.returncode != 0:
            failures.append(f"не скачался {url}")
            return
        downloaded += 1
    actual = sha1(path)
    checked += 1
    if expected and actual != expected:
        failures.append(f"sha1 не совпал: {path}\n  ожидался {expected}\n  фактический {actual}")

downloads = data.get("downloads", {})
for kind in ("client", "server"):
    entry = downloads.get(kind)
    if entry:
        name = "client.jar" if kind == "client" else "server.jar"
        fetch(entry.get("url"), os.path.join(target, name), entry.get("sha1"))

libraries = data.get("libraries", [])
for library in libraries:
    artifact = library.get("downloads", {}).get("artifact")
    if not artifact or not artifact.get("path"):
        continue
    fetch(artifact.get("url"), os.path.join(target, "libraries", artifact["path"]), artifact.get("sha1"))

index = data.get("assetIndex")
if assets_wanted and index:
    fetch(index.get("url"), os.path.join(target, "assets", "indexes", index["id"] + ".json"),
          index.get("sha1"))

print(f"файлов скачано: {downloaded}, проверено по sha1: {checked}")
if failures:
    print("ОШИБКИ:")
    for failure in failures:
        print("  -", failure)
    sys.exit(1)
PY
[ $? -eq 0 ] || die "часть файлов не прошла проверку sha1"

if [ -n "$assets_from" ]; then
    if [ -d "$assets_from" ]; then
        ln -sfn "$(cd "$assets_from" && pwd)" "$target/assets-host"
        step "assets: взяты из $assets_from (только чтение, ссылка $target/assets-host)"
    else
        die "--assets-from: нет каталога $assets_from"
    fi
elif [ "$assets" -eq 1 ]; then
    step "объекты ресурсов (сотни МБ) — это надолго"
    python3 - "$version_json" "$target" <<'PY'
import hashlib, json, os, subprocess, sys

version_json, target = sys.argv[1], sys.argv[2]
data = json.load(open(version_json))
index_id = data.get("assetIndex", {}).get("id")
if not index_id:
    sys.exit(0)
index_path = os.path.join(target, "assets", "indexes", index_id + ".json")
if not os.path.exists(index_path):
    print("индекс ресурсов не скачан — пропуск объектов")
    sys.exit(0)
index = json.load(open(index_path))
objects = index.get("objects", {})
missing = 0
done = 0
for name, entry in objects.items():
    digest = entry["hash"]
    path = os.path.join(target, "assets", "objects", digest[:2], digest)
    if os.path.exists(path):
        continue
    os.makedirs(os.path.dirname(path), exist_ok=True)
    url = f"https://resources.download.minecraft.net/{digest[:2]}/{digest}"
    if subprocess.run(["curl", "-fsSL", url, "-o", path]).returncode != 0:
        missing += 1
        continue
    done += 1
    if done % 200 == 0:
        print(f"  объектов: {done}")
print(f"объектов скачано: {done}, ошибок: {missing}")
PY
fi

cat >"$target/README.md" <<EOF
# Ванильная установка $version

Скачано \`tools/fetch-vanilla.sh\` с официального piston-meta Mojang, каждый файл сверен по
sha1 из version json. Каталог \`runtime/\` в \`.gitignore\`: в репозиторий он не попадает.

- \`client.jar\`, \`server.jar\` — официальные бинарники версии;
- \`libraries/\` — библиотеки из version json;
- \`assets/\` — индекс ресурсов (и объекты, если качали);
- \`$version.json\` — манифест версии, из него \`wmprofile\` строит профиль запуска.

Запуск с загрузчиком: \`tools/run-client.sh --mc-home runtime/$version\` (клиент) или
\`--server\` (dedicated-сервер без окна).
EOF

step "готово: $target ($(du -sh "$target" | awk '{print $1}'))"
