// SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
// SPDX-License-Identifier: LicenseRef-WmLoader-1.0

#pragma once

#include <cstdint>
#include <string>

namespace wmprofile {

// SHA-1 нужен ровно для одного: сверить jar/библиотеки с `sha1` из профиля версии.
// Реализация самостоятельная (FIPS 180-1), без зависимостей.
std::string sha1Hex(const std::string& bytes);
bool sha1File(const std::string& path, std::string& hex, std::string& error);

}  // namespace wmprofile
