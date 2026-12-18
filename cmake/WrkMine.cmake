# SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
# SPDX-License-Identifier: LicenseRef-WmLoader-1.0

# Компилятор модов WrkMine: путь, версия, stdlib.
#
# WmLoader не линкует wrkcore (см. отчёт WMLO-5 §1.2): в релизе компилятор вызывается
# как отдельный процесс. Здесь мы только находим бинарник и запоминаем его версию.
#
# Переопределение пути, по убыванию приоритета:
#   -DWMLOADER_WRKMINE_BIN=/path/to/wrkmine
#   $WRKMINE_BIN
#   $WRKMINE_ROOT/build/wrkmine
#   ${WMLOADER_WRKMINE_ROOT}/build/wrkmine

set(WMLOADER_WRKMINE_ROOT "" CACHE PATH "Корень дерева WrkMine (исходники исходников)")
set(WMLOADER_WRKMINE_BIN "" CACHE FILEPATH "Готовый бинарник wrkmine")
set(WMLOADER_WRKMINE_STDLIB "" CACHE PATH "Корень stdlib WrkMine (передаётся через WRKMINE_STDLIB)")

if(NOT WMLOADER_WRKMINE_BIN)
  if(DEFINED ENV{WRKMINE_BIN} AND NOT "$ENV{WRKMINE_BIN}" STREQUAL "")
    set(WMLOADER_WRKMINE_BIN "$ENV{WRKMINE_BIN}")
  elseif(WMLOADER_WRKMINE_ROOT)
    set(WMLOADER_WRKMINE_BIN "${WMLOADER_WRKMINE_ROOT}/build/wrkmine")
  elseif(DEFINED ENV{WRKMINE_ROOT} AND NOT "$ENV{WRKMINE_ROOT}" STREQUAL "")
    set(WMLOADER_WRKMINE_BIN "$ENV{WRKMINE_ROOT}/build/wrkmine")
    set(WMLOADER_WRKMINE_ROOT "$ENV{WRKMINE_ROOT}")
  else()
    # Пути машины в репозиторий не попадают: локальные значения — в git-ignored
    # cmake/local-paths.cmake (см. cmake/local-paths.cmake.example).
    include("${CMAKE_CURRENT_LIST_DIR}/local-paths.cmake" OPTIONAL)
    if(DEFINED WMLOADER_WRKMINE_ROOT AND WMLOADER_WRKMINE_ROOT)
      set(WMLOADER_WRKMINE_BIN "${WMLOADER_WRKMINE_ROOT}/build/wrkmine")
    endif()
  endif()
endif()

get_filename_component(_wmlo_wrkmine_dir "${WMLOADER_WRKMINE_BIN}" DIRECTORY)

if(NOT WMLOADER_WRKMINE_STDLIB)
  if(DEFINED ENV{WRKMINE_STDLIB} AND NOT "$ENV{WRKMINE_STDLIB}" STREQUAL "")
    set(WMLOADER_WRKMINE_STDLIB "$ENV{WRKMINE_STDLIB}")
  elseif(WMLOADER_WRKMINE_ROOT AND EXISTS "${WMLOADER_WRKMINE_ROOT}/stdlib")
    set(WMLOADER_WRKMINE_STDLIB "${WMLOADER_WRKMINE_ROOT}/stdlib")
  elseif(EXISTS "${_wmlo_wrkmine_dir}/stdlib")
    set(WMLOADER_WRKMINE_STDLIB "${_wmlo_wrkmine_dir}/stdlib")
  else()
    set(WMLOADER_WRKMINE_STDLIB "${_wmlo_wrkmine_dir}/../stdlib")
  endif()
endif()

set(WMLOADER_WRKMINE_FOUND FALSE)
set(WMLOADER_WRKMINE_VERSION "")

if(EXISTS "${WMLOADER_WRKMINE_BIN}")
  execute_process(COMMAND "${WMLOADER_WRKMINE_BIN}" --version
                  OUTPUT_VARIABLE _wmlo_version_out
                  ERROR_VARIABLE _wmlo_version_err
                  RESULT_VARIABLE _wmlo_version_rc
                  TIMEOUT 20)
  string(STRIP "${_wmlo_version_out}${_wmlo_version_err}" _wmlo_version_text)
  if(_wmlo_version_rc EQUAL 0 AND _wmlo_version_text MATCHES "[Ww]rk[Mm]ine +v?([0-9]+\\.[0-9]+\\.[0-9]+)")
    set(WMLOADER_WRKMINE_VERSION "${CMAKE_MATCH_1}")
    set(WMLOADER_WRKMINE_FOUND TRUE)
    message(STATUS "wmloader: wrkmine ${WMLOADER_WRKMINE_VERSION} — ${WMLOADER_WRKMINE_BIN}")
    if(WMLOADER_WRKMINE_VERSION MATCHES "^(0\\.4|1\\.)")
      # 0.4.x — WMTA/2, 1.x — WMTA/3 (имя мода в шапке); обе поддерживаются.
    else()
      message(WARNING "wmloader: ожидается wrkmine 0.4.x или 1.x, найден "
                      "${WMLOADER_WRKMINE_VERSION} — интеграционные тесты могут не пройти")
    endif()
  else()
    message(WARNING "wmloader: `wrkmine --version` не ответил (rc=${_wmlo_version_rc}): "
                    "${_wmlo_version_text}")
  endif()
else()
  message(STATUS "wmloader: wrkmine не найден по пути ${WMLOADER_WRKMINE_BIN}; "
                 "интеграционные тесты будут помечены SKIP. "
                 "Задайте -DWMLOADER_WRKMINE_BIN=/path/to/wrkmine")
endif()

if(WMLOADER_WRKMINE_STDLIB AND EXISTS "${WMLOADER_WRKMINE_STDLIB}")
  message(STATUS "wmloader: stdlib WrkMine — ${WMLOADER_WRKMINE_STDLIB}")
elseif(WMLOADER_WRKMINE_FOUND)
  message(WARNING "wmloader: stdlib WrkMine не найден (${WMLOADER_WRKMINE_STDLIB}); "
                  "моды с use std.* не соберутся")
endif()
