# Официальная ванильная установка внутри проекта (tools/fetch-vanilla.sh).
# Модифицированные сборки не используются; путь можно переопределить -DWMLOADER_MC_HOME=….
if(NOT DEFINED WMLOADER_MC_HOME)
  set(WMLOADER_MC_HOME "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/26.3")
endif()

# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0

# Интеграционные тесты WmLoader (отчёт WMLO-5, §4).
#
# Тесты не требуют Minecraft и Java: они собирают фикстуры компилятором WrkMine (если он есть
# на машине), проверяют `.wmMeta`, грузят собранную библиотеку через dlopen и зовут экспорты.
# Если компилятора нет — тест помечается SKIP (код 77), а не валит сборку.

add_executable(wmlo_abi_probe integration/abi_probe.cpp)
target_link_libraries(wmlo_abi_probe PRIVATE ${CMAKE_DL_LIBS})

add_executable(wmlo_meta_check integration/meta_check.cpp)

add_executable(wmlo_meta_fixture integration/meta_fixture.cpp)

find_program(WMLOADER_BASH NAMES bash REQUIRED)

add_test(NAME integration.pipeline
         COMMAND ${WMLOADER_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/integration/run.sh
                 --wrkmine "${WMLOADER_WRKMINE_BIN}"
                 --stdlib "${WMLOADER_WRKMINE_STDLIB}"
                 --abi-probe $<TARGET_FILE:wmlo_abi_probe>
                 --meta-check $<TARGET_FILE:wmlo_meta_check>
                 --mods "${CMAKE_CURRENT_SOURCE_DIR}/mods"
                 --work "${CMAKE_CURRENT_BINARY_DIR}/integration-work")
set_tests_properties(integration.pipeline PROPERTIES
  LABELS "integration"
  TIMEOUT 600
  SKIP_RETURN_CODE 77)

add_test(NAME integration.meta_checker
         COMMAND ${WMLOADER_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/integration/meta_check.sh
                 --fixture $<TARGET_FILE:wmlo_meta_fixture>
                 --meta-check $<TARGET_FILE:wmlo_meta_check>
                 --work "${CMAKE_CURRENT_BINARY_DIR}/integration-work")
set_tests_properties(integration.meta_checker PROPERTIES
  LABELS "integration"
  TIMEOUT 300
  SKIP_RETURN_CODE 77)

# Проверка публичного C-API ядра: появляется сама, как только WMLO-3 объявит цель wmloader.
if(TARGET wmloader)
  add_executable(wmlo_native_api integration/native_api.cpp)
  target_link_libraries(wmlo_native_api PRIVATE wmloader)
  target_include_directories(wmlo_native_api PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../native/include")
  add_test(NAME integration.native_api COMMAND wmlo_native_api)
  set_tests_properties(integration.native_api PROPERTIES LABELS "integration" TIMEOUT 60)
else()
  message(STATUS "wmloader: тест integration.native_api пропущен — цели wmloader ещё нет")
endif()

# Пример из examples/mod грузится настоящим ядром (нужны и цель wmloader, и компилятор).
if(TARGET wmloader)
  add_executable(wmlo_example_load integration/example_load.cpp)
  target_link_libraries(wmlo_example_load PRIVATE wmloader)
  add_test(NAME integration.example
           COMMAND ${WMLOADER_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/integration/example_load.sh
                   --wrkmine "${WMLOADER_WRKMINE_BIN}"
                   --stdlib "${WMLOADER_WRKMINE_STDLIB}"
                   --loader $<TARGET_FILE:wmlo_example_load>
                   --examples "${CMAKE_CURRENT_SOURCE_DIR}/../examples"
                   --work "${CMAKE_CURRENT_BINARY_DIR}/example-work")
  set_tests_properties(integration.example PROPERTIES
    LABELS "integration" TIMEOUT 300 SKIP_RETURN_CODE 77)
endif()

# Сверка BLAKE3 с официальными векторами WrkMine: обе вендоренные реализации сразу.
set(WMLO_BLAKE3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../native/third_party/blake3")
set(WMLO_WRKMINE_BLAKE3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../native/third_party/wrkmine_blake3")
set(WMLOADER_BLAKE3_VECTORS "${WMLOADER_WRKMINE_ROOT}/tests/vectors/blake3-test-vectors.txt"
    CACHE FILEPATH "Файл официальных векторов BLAKE3 (WrkMine)")

if(EXISTS "${WMLO_BLAKE3_DIR}/blake3.c" AND EXISTS "${WMLO_WRKMINE_BLAKE3_DIR}/blake3.cpp")
  add_executable(wmlo_blake3_vectors integration/blake3_vectors.cpp
    ${WMLO_BLAKE3_DIR}/blake3.c
    ${WMLO_BLAKE3_DIR}/blake3_dispatch.c
    ${WMLO_BLAKE3_DIR}/blake3_portable.c
    ${WMLO_WRKMINE_BLAKE3_DIR}/blake3.cpp)
  target_include_directories(wmlo_blake3_vectors PRIVATE ${WMLO_BLAKE3_DIR})
  target_compile_definitions(wmlo_blake3_vectors PRIVATE
    BLAKE3_USE_NEON=0 BLAKE3_NO_SSE2 BLAKE3_NO_SSE41 BLAKE3_NO_AVX2 BLAKE3_NO_AVX512)
  if(EXISTS "${WMLOADER_BLAKE3_VECTORS}")
    add_test(NAME integration.blake3
             COMMAND wmlo_blake3_vectors "${WMLOADER_BLAKE3_VECTORS}")
    set_tests_properties(integration.blake3 PROPERTIES LABELS "integration" TIMEOUT 300)
  else()
    message(STATUS "wmloader: векторы BLAKE3 не найдены (${WMLOADER_BLAKE3_VECTORS}) — тест пропущен")
  endif()
endif()

# T12: генератор профиля запуска — сборка профиля и все проверки P1–P11 без запуска игры.
add_test(NAME integration.profile
         COMMAND ${WMLOADER_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/integration/profile_check.sh
                 --wmprofile $<TARGET_FILE:wmprofile>
                 --minecraft-home "${WMLOADER_MC_HOME}"
                 --loader-jar "${WMLOADER_JAVA_JAR}"
                 --agent-jar "${CMAKE_BINARY_DIR}/java/wmloader-agent.jar"
                 --work "${CMAKE_CURRENT_BINARY_DIR}/profile-work")
set_tests_properties(integration.profile PROPERTIES
  LABELS "profile" TIMEOUT 600 SKIP_RETURN_CODE 77)

# Установка и удаление загрузчика в песочнице (в лаунчер ничего не пишется).
add_test(NAME integration.install
         COMMAND ${WMLOADER_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/integration/install_check.sh
                 --wmprofile $<TARGET_FILE:wmprofile>
                 --minecraft-home "${WMLOADER_MC_HOME}"
                 --loader-jar "${WMLOADER_JAVA_JAR}"
                 --agent-jar "${CMAKE_BINARY_DIR}/java/wmloader-agent.jar"
                 --work "${CMAKE_CURRENT_BINARY_DIR}/install-work")
set_tests_properties(integration.install PROPERTIES
  LABELS "profile" TIMEOUT 300 SKIP_RETURN_CODE 77)

# Стенд производительности (без окна и без Java-клиента): нужен только с ядром.
if(TARGET wmloader)
  add_executable(wmlo_bench bench/main.cpp)
  target_link_libraries(wmlo_bench PRIVATE wmloader)
  target_include_directories(wmlo_bench PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../native/include")
endif()
