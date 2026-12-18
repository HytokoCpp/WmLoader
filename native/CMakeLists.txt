# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0

# Нативное ядро WmLoader. Собирается в libwmloader.dylib (+ wml_smoke для проверки).
#
#   cmake -G Ninja -S WmLoader/native -B /tmp/wmlo3-build/native
#   cmake --build /tmp/wmlo3-build/native
#
# Внешние зависимости: нет. BLAKE3 — upstream (third_party/blake3) и копия
# WrkMine (third_party/wrkmine_blake3). Компилятор WrkMine в сборку не входит:
# ядро вызывает его подпроцессом (`wrkmine build`).
cmake_minimum_required(VERSION 3.20)
project(wmloader LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(WML_BUILD_SMOKE "Собрать wml_smoke (демо/проверка)" ON)

set(WML_BLAKE3_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/blake3)
set(WML_WRKMINE_BLAKE3_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/wrkmine_blake3)

add_library(wmloader SHARED
  src/wml_internal.cpp
  src/meta/wmta2.cpp
  src/abi/signature.cpp
  src/abi/layout.cpp
  src/abi/call.cpp
  src/mod/loader.cpp
  src/mod/deps.cpp
  src/ring/ring.cpp
  src/event/bus.cpp
  src/fault/guard.cpp
  src/world/snapshot.cpp
  src/host/api.cpp
  ${WML_BLAKE3_DIR}/blake3.c
  ${WML_BLAKE3_DIR}/blake3_dispatch.c
  ${WML_BLAKE3_DIR}/blake3_portable.c
  ${WML_WRKMINE_BLAKE3_DIR}/blake3.cpp
)

target_include_directories(wmloader
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/generated/include ${WML_BLAKE3_DIR}
)

# Переносимый BLAKE3: SIMD-ветки выключены, NEON тоже (файлы не входят в сборку).
target_compile_definitions(wmloader PRIVATE
  BLAKE3_USE_NEON=0
  BLAKE3_NO_SSE2
  BLAKE3_NO_SSE41
  BLAKE3_NO_AVX2
  BLAKE3_NO_AVX512
)

target_compile_options(wmloader PRIVATE -Wall -Wextra -Wno-unused-parameter)
set_target_properties(wmloader PROPERTIES
  OUTPUT_NAME wmloader
  BUILD_RPATH "@loader_path"
  INSTALL_RPATH "@loader_path"
)
target_link_libraries(wmloader PRIVATE ${CMAKE_DL_LIBS})

if(WML_BUILD_SMOKE)
  add_executable(wml_smoke tools/wml_smoke/main.cpp)
  target_link_libraries(wml_smoke PRIVATE wmloader ${CMAKE_DL_LIBS})
  target_include_directories(wml_smoke PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_compile_options(wml_smoke PRIVATE -Wall -Wextra)
endif()
