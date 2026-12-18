// BLAKE3 (unkeyed, 32-byte output), implemented in-tree; no external dependency.
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace wm {

using Hash32 = std::array<std::uint8_t, 32>;

Hash32 blake3(const std::uint8_t* data, std::size_t size);
Hash32 blake3(const std::string& text);
std::string hex(const Hash32& hash);

// Official test vectors: empty input and "abc".
bool blake3SelfTest(std::string& failure);

}  // namespace wm
