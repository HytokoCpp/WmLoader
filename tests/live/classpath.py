#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
"""Печатает то, что run.sh берёт из version json лаунчера, без сторонних библиотек.

    classpath.py <version.json> <libraries-dir> [--format=classpath|asset-index|main-class|arg=<name>]

Зачем отдельный файл: classpath из 114 библиотек и набор game-аргументов — данные версии,
а не код теста; парсер должен совпадать с тем, что делает лаунчер (порядок, path, natives).
"""

import json
import os
import sys


def load(path):
    with open(path, "r", encoding="utf-8") as handle:
        return json.load(handle)


def artifact_paths(version, libraries_dir):
    paths = []
    for library in version.get("libraries", []):
        downloads = library.get("downloads") or {}
        artifact = downloads.get("artifact")
        if not artifact or "path" not in artifact:
            continue
        candidate = os.path.join(libraries_dir, artifact["path"])
        if os.path.isfile(candidate):
            paths.append(candidate)
    return paths


def main(argv):
    if len(argv) < 3:
        print(__doc__, file=sys.stderr)
        return 2
    version = load(argv[1])
    libraries_dir = argv[2]
    what = "classpath"
    for extra in argv[3:]:
        if extra.startswith("--format="):
            what = extra.split("=", 1)[1]

    if what == "classpath":
        print(":".join(artifact_paths(version, libraries_dir)))
    elif what == "asset-index":
        print((version.get("assetIndex") or {}).get("id", ""))
    elif what == "main-class":
        print(version.get("mainClass", "net.minecraft.client.main.Main"))
    elif what == "game-args":
        # Плейсхолдеры, которые зависят от пользователя, run.sh подставляет сам;
        # здесь только статические аргументы версии.
        values = []
        for entry in (version.get("arguments") or {}).get("game", []):
            if isinstance(entry, str):
                values.append(entry)
            elif isinstance(entry, dict) and "value" in entry and "rules" not in entry:
                value = entry["value"]
                values.extend(value if isinstance(value, list) else [value])
        print(" ".join(values))
    else:
        print("неизвестный формат: " + what, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
