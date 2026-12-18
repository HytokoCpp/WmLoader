// SPDX-FileCopyrightText: 2026 Hytoko_cpp
// SPDX-License-Identifier: PolyForm-Strict-1.0.0
// Сгенерировано tools/gen_commands.py из api/commands.tsv — не править.
#pragma once

#include <cstdint>

namespace wml {
namespace commands {

inline constexpr const char* kSourceDigest = "951ca1b6b42e0b8eded966518d5b4ad48cbd4d026699235d9db9d1f4f2762012";

struct Descriptor {
    std::uint32_t id;
    const char* name;
    std::uint32_t argc;
};

inline constexpr Descriptor kDescriptors[] = {
    {1, "wml.echo", 2},
    {2, "wml.snapshot_get", 1},
    {3, "wml.snapshot_tick", 0},
    {4, "wml.mod_count", 0},
    {5, "wml.event_count", 0},
    {6, "wml.generation", 0},
};
inline constexpr std::uint32_t kCount = 6;

}  // namespace commands
}  // namespace wml
