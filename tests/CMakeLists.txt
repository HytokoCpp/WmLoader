# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: LicenseRef-WmLoader-1.0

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
