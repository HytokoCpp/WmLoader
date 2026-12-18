# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0

cmake_minimum_required(VERSION 3.24)
project(wmloader VERSION 0.1.0 LANGUAGES C CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Тип сборки" FORCE)
endif()

option(WMLOADER_BUILD_TESTS "Собрать интеграционные тесты (§4 отчёта WMLO-5)" ON)
option(WMLOADER_BUILD_JAVA "Собрать Java-часть (владелец — поток WMLO-4)" OFF)
option(WMLOADER_LINK_WRKCORE "Dev/CI: линковать libwrkcore.a для сверки парсеров WMTA/2" OFF)

# Компилятор модов: путь к wrkmine, его версия и корень stdlib (см. отчёт WMLO-5 §1.6).
include(WrkMine)
# Java-часть: заготовка сборки чужого потока (см. отчёт WMLO-5 §1.4).
include(Java)

# Нативное ядро объявляет поток WMLO-3 в native/CMakeLists.txt (цель wmloader).
# Демо-бинарь wml_smoke к общей сборке не нужен и по умолчанию выключен: он живёт
# в дереве WMLO-3 и собирается отдельно, а здесь только мешал бы конфигурации,
# пока его исходники ещё не готовы.
# По умолчанию OFF: дерево native/ ещё в работе у потока WMLO-3 (на 18.12.2026
# src/mod/loader.cpp не компилируется). Как только оно позеленеет — поставить ON
# и убрать эту оговорку: тест integration.native_api подхватится сам.
option(WMLOADER_BUILD_NATIVE "Собрать нативное ядро из native/ (поток WMLO-3)" OFF)
if(WMLOADER_BUILD_NATIVE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/native/CMakeLists.txt")
  if(NOT DEFINED WML_BUILD_SMOKE)
    set(WML_BUILD_SMOKE OFF CACHE BOOL "Собрать демо wml_smoke (поток WMLO-3)")
  endif()
  add_subdirectory(native)
elseif(WMLOADER_BUILD_NATIVE AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/native/CMakeLists.txt")
  message(STATUS "wmloader: native/CMakeLists.txt отсутствует — цель wmloader не объявлена "
                 "(её пишет поток WMLO-3); тесты собираются без ядра")
else()
  message(STATUS "wmloader: WMLOADER_BUILD_NATIVE=OFF — ядро не собирается "
                 "(включается -DWMLOADER_BUILD_NATIVE=ON, когда native/ позеленеет)")
endif()

if(WMLOADER_LINK_WRKCORE)
  message(STATUS "wmloader: WMLOADER_LINK_WRKCORE=ON (dev-режим, в поставку не входит)")
endif()

include(GNUInstallDirs)
include(Packaging)

# Генератор профиля запуска: собственный код, без LLVM и без Java.
add_executable(wmprofile
  tools/wmprofile/main.cpp
  tools/wmprofile/json.cpp
  tools/wmprofile/sha1.cpp
  tools/wmprofile/minecraft.cpp
  tools/wmprofile/profile.cpp
  tools/wmprofile/check.cpp
  tools/wmprofile/install.cpp)
target_include_directories(wmprofile PRIVATE tools/wmprofile)
target_compile_options(wmprofile PRIVATE -Wall -Wextra -Wno-unused-parameter)
install(TARGETS wmprofile RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

if(WMLOADER_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
