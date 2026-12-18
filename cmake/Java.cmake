# SPDX-FileCopyrightText: 2026 Bogdan Hytokovich
# SPDX-License-Identifier: LicenseRef-WmLoader-1.0

# Java-часть WmLoader.
#
# Владелец java/** — поток WMLO-4: там свои исходники, свой build.sh (javac + ASM из
# java/lib/asm) и работающий офлайн-сценарий. Здесь только обёртка, чтобы вся сборка шла
# одной командой и артефакты оказывались в одном месте:
#   -DWMLOADER_BUILD_JAVA=ON   собрать java-часть (по умолчанию OFF)
#   порядок выбора сборщика: java/build.sh → gradlew → javac по java/**/src/main/java
#
# ASM: вендоренный офлайн-комплект в third_party/asm (9.11.1) и передаётся в java/build.sh
# через ASM_DIR; у потока WMLO-4 есть своя рабочая копия в java/lib/asm — обе версии
# одинаковые, так что расхождение исключено.

set(WMLOADER_JAVA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/java")
set(WMLOADER_ASM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/asm" CACHE PATH
    "Каталог с jar-ами ASM (по умолчанию вендоренный third_party/asm)")
set(WMLOADER_JAVA_JAR "${CMAKE_BINARY_DIR}/java/wmloader.jar" CACHE FILEPATH
    "Итоговый jar ядра Java-бустера")

if(NOT EXISTS "${WMLOADER_ASM_DIR}" AND EXISTS "${WMLOADER_JAVA_DIR}/lib/asm")
  set(WMLOADER_ASM_DIR "${WMLOADER_JAVA_DIR}/lib/asm")
endif()
file(GLOB WMLOADER_ASM_JARS "${WMLOADER_ASM_DIR}/asm*.jar")
list(LENGTH WMLOADER_ASM_JARS _wmlo_asm_count)
if(_wmlo_asm_count GREATER 0)
  message(STATUS "wmloader: ASM — ${_wmlo_asm_count} jar(ов) в ${WMLOADER_ASM_DIR}")
else()
  message(STATUS "wmloader: ASM не найден ни в third_party/asm, ни в java/lib/asm")
endif()

if(WMLOADER_BUILD_JAVA)
  if(NOT EXISTS "${WMLOADER_JAVA_DIR}")
    message(WARNING "wmloader: WMLOADER_BUILD_JAVA=ON, но java/ ещё нет (поток WMLO-4) — пропуск")
  elseif(EXISTS "${WMLOADER_JAVA_DIR}/build.sh")
    add_custom_target(wmloader_jar ALL
      COMMAND ${CMAKE_COMMAND} -E echo "wmloader: Java-часть — java/build.sh (WMLO-4)"
      COMMAND ${CMAKE_COMMAND} -E env "ASM_DIR=${WMLOADER_ASM_DIR}" ${WMLOADER_JAVA_DIR}/build.sh
      COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/java"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WMLOADER_JAVA_DIR}/wmloader.jar"
              "${WMLOADER_JAVA_JAR}"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
              "${WMLOADER_JAVA_DIR}/wmloader-agent.jar"
              "${CMAKE_BINARY_DIR}/java/wmloader-agent.jar"
      COMMENT "wmloader: Java-часть через java/build.sh" VERBATIM)
  elseif(EXISTS "${WMLOADER_JAVA_DIR}/gradlew")
    add_custom_target(wmloader_jar ALL
      COMMAND "${WMLOADER_JAVA_DIR}/gradlew" -p "${WMLOADER_JAVA_DIR}" :bootstrap:shadowJar
      COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/java"
      COMMAND ${CMAKE_COMMAND} -E copy "${WMLOADER_JAVA_DIR}/bootstrap/build/libs/wmloader.jar"
              "${WMLOADER_JAVA_JAR}"
      COMMENT "wmloader: Java-часть через Gradle" VERBATIM)
  else()
    find_package(Java 25 COMPONENTS Development REQUIRED)
    file(GLOB_RECURSE _wmlo_java_sources "${WMLOADER_JAVA_DIR}/*/src/main/java/*.java")
    list(LENGTH _wmlo_java_sources _wmlo_java_count)
    if(_wmlo_java_count EQUAL 0)
      message(WARNING "wmloader: в java/ нет ни build.sh, ни gradlew, ни исходников — пропуск")
    else()
      set(_wmlo_manifest "${CMAKE_BINARY_DIR}/java/MANIFEST.MF")
      set(_wmlo_classes "${CMAKE_BINARY_DIR}/java/classes")
      file(WRITE "${_wmlo_manifest}"
        "Manifest-Version: 1.0\n"
        "Premain-Class: net.wmloader.bootstrap.WmPremain\n"
        "Agent-Class: net.wmloader.bootstrap.WmPremain\n"
        "Can-Retransform-Classes: true\n"
        "Main-Class: net.wmloader.bootstrap.WmBootstrap\n\n")
      string(REPLACE ";" ":" _wmlo_asm_cp "${WMLOADER_ASM_JARS}")
      add_custom_target(wmloader_jar ALL
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${_wmlo_classes}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_wmlo_classes}"
        COMMAND ${Java_JAVAC_EXECUTABLE} --release 25 -encoding UTF-8
                -cp "${_wmlo_asm_cp}" -d "${_wmlo_classes}" ${_wmlo_java_sources}
        COMMAND ${Java_JAR_EXECUTABLE} --create --file "${WMLOADER_JAVA_JAR}"
                --manifest "${_wmlo_manifest}" -C "${_wmlo_classes}" .
        COMMENT "wmloader: Java-часть через javac (фолбэк)" VERBATIM)
    endif()
  endif()
else()
  add_custom_target(wmloader_jar
    COMMAND ${CMAKE_COMMAND} -E echo
            "wmloader: Java-часть не собиралась (WMLOADER_BUILD_JAVA=OFF; владелец — WMLO-4)"
    VERBATIM)
endif()
