#!/usr/bin/env python3
"""Генератор таблицы команд WmLoader из api/commands.tsv.

    python3 tools/gen_commands.py            # перезаписать generated/
    python3 tools/gen_commands.py --check    # код 1, если generated/ устарел
"""
import hashlib
import pathlib
import sys

SPDX = (
    "// SPDX-FileCopyrightText: 2026 Hytoko_cpp\n"
    "// SPDX-License-Identifier: PolyForm-Strict-1.0.0\n"
)

here = pathlib.Path(__file__).resolve().parent.parent
source = here / "api" / "commands.tsv"
cpp_out = here / "generated" / "include" / "wmloader" / "commands.gen.h"
java_out = here / "generated" / "java" / "WmlCommands.java"
snapshot_source = here / "api" / "snapshot.tsv"
snapshot_cpp_out = here / "generated" / "include" / "wmloader" / "snapshot.gen.h"
snapshot_java_out = here / "generated" / "java" / "WmlSnapshot.java"


def parse():
    rows = []
    for line in source.read_text(encoding="utf-8").splitlines():
        text = line.strip()
        if not text or text.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) != 5:
            raise SystemExit(f"строка таблицы команд неверного вида: {line!r}")
        ident, name, argc, args, reply = (part.strip() for part in parts)
        rows.append(
            dict(id=int(ident), name=name, argc=int(argc), args=args, reply=reply)
        )
    ids = [row["id"] for row in rows]
    if len(set(ids)) != len(ids):
        raise SystemExit("в commands.tsv повторяются id")
    return rows


def digest() -> str:
    return hashlib.sha256(source.read_bytes()).hexdigest()


def render_cpp(rows):
    lines = [
        SPDX.rstrip("\n"),
        "// Сгенерировано tools/gen_commands.py из api/commands.tsv — не править.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace wml {",
        "namespace commands {",
        "",
        f'inline constexpr const char* kSourceDigest = "{digest()}";',
        "",
        "struct Descriptor {",
        "    std::uint32_t id;",
        "    const char* name;",
        "    std::uint32_t argc;",
        "};",
        "",
        "inline constexpr Descriptor kDescriptors[] = {",
    ]
    for row in rows:
        lines.append(
            f'    {{{row["id"]}, "{row["name"]}", {row["argc"]}}},'
        )
    lines += [
        "};",
        f"inline constexpr std::uint32_t kCount = {len(rows)};",
        "",
        "}  // namespace commands",
        "}  // namespace wml",
        "",
    ]
    return "\n".join(lines)


def render_java(rows):
    lines = [
        SPDX.rstrip("\n"),
        "// Сгенерировано tools/gen_commands.py из api/commands.tsv — не править.",
        "package org.wmloader.core;",
        "",
        "public final class WmlCommands {",
        f'    public static final String SOURCE_DIGEST = "{digest()}";',
    ]
    for row in rows:
        const = row["name"].upper().replace(".", "_")
        lines.append(f"    public static final int {const} = {row['id']};")
    lines += [
        "",
        "    public static final int COUNT = " + str(len(rows)) + ";",
        "",
        "    private WmlCommands() {}",
        "}",
        "",
    ]
    return "\n".join(lines)


def parse_snapshot():
    rows = []
    for line in snapshot_source.read_text(encoding="utf-8").splitlines():
        text = line.strip()
        if not text or text.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) != 4:
            raise SystemExit(f"строка снимка неверного вида: {line!r}")
        key, name, kind, description = (part.strip() for part in parts)
        rows.append(dict(key=int(key), name=name, kind=kind, description=description))
    if len({row["key"] for row in rows}) != len(rows):
        raise SystemExit("в snapshot.tsv повторяются ключи")
    return rows


def snapshot_digest() -> str:
    return hashlib.sha256(snapshot_source.read_bytes()).hexdigest()


def render_snapshot_cpp(rows):
    lines = [
        SPDX.rstrip("\n"),
        "// Сгенерировано tools/gen_commands.py из api/snapshot.tsv — не править.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace wml {",
        "namespace snapshot {",
        "",
        f'inline constexpr const char* kSourceDigest = "{snapshot_digest()}";',
        "",
    ]
    for row in rows:
        const = "k" + "".join(part.capitalize() for part in row["name"].split("_"))
        lines.append(f"inline constexpr std::uint32_t {const} = {row['key']};  // {row['description']}")
    lines += [
        f"inline constexpr std::uint32_t kFieldCount = {len(rows)};",
        "",
        "}  // namespace snapshot",
        "}  // namespace wml",
        "",
    ]
    return "\n".join(lines)


def render_snapshot_java(rows):
    lines = [
        SPDX.rstrip("\n"),
        "// Сгенерировано tools/gen_commands.py из api/snapshot.tsv — не править.",
        "package org.wmloader.core;",
        "",
        "/** Ключи снимка мира: значения совпадают с wml::snapshot в ядре. */",
        "public final class WmlSnapshot {",
        f'    public static final String SOURCE_DIGEST = "{snapshot_digest()}";',
    ]
    for row in rows:
        const = row["name"].upper()
        lines.append(f"    public static final int {const} = {row['key']};  // {row['description']}")
    lines += [
        f"    public static final int FIELD_COUNT = {len(rows)};",
        "",
        "    private WmlSnapshot() {}",
        "}",
        "",
    ]
    return "\n".join(lines)


def main(argv):
    rows = parse()
    cpp = render_cpp(rows)
    java = render_java(rows)
    if "--check" in argv:
        stale = []
        if not cpp_out.exists() or cpp_out.read_text(encoding="utf-8") != cpp:
            stale.append(str(cpp_out))
        if not java_out.exists() or java_out.read_text(encoding="utf-8") != java:
            stale.append(str(java_out))
        snapshot_rows = parse_snapshot()
        snapshot_cpp = render_snapshot_cpp(snapshot_rows)
        snapshot_java = render_snapshot_java(snapshot_rows)
        if not snapshot_cpp_out.exists() or snapshot_cpp_out.read_text(encoding="utf-8") != snapshot_cpp:
            stale.append(str(snapshot_cpp_out))
        if not snapshot_java_out.exists() or snapshot_java_out.read_text(encoding="utf-8") != snapshot_java:
            stale.append(str(snapshot_java_out))
        if stale:
            print("устарели: " + ", ".join(stale))
            return 1
        print(f"generated/ актуален ({len(rows)} команд)")
        return 0
    cpp_out.parent.mkdir(parents=True, exist_ok=True)
    java_out.parent.mkdir(parents=True, exist_ok=True)
    cpp_out.write_text(cpp, encoding="utf-8")
    java_out.write_text(java, encoding="utf-8")
    snapshot_rows = parse_snapshot()
    snapshot_cpp_out.parent.mkdir(parents=True, exist_ok=True)
    snapshot_java_out.parent.mkdir(parents=True, exist_ok=True)
    snapshot_cpp_out.write_text(render_snapshot_cpp(snapshot_rows), encoding="utf-8")
    snapshot_java_out.write_text(render_snapshot_java(snapshot_rows), encoding="utf-8")
    print(f"обновлено: {cpp_out.relative_to(here)}, {java_out.relative_to(here)}, "
          f"{snapshot_cpp_out.relative_to(here)}, {snapshot_java_out.relative_to(here)} "
          f"({len(rows)} команд, {len(snapshot_rows)} полей снимка)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
