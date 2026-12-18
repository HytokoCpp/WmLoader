# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
#
# Раскладка дистрибутива WmLoader (отчёт WMLO-5 §1.5).
#
# В поставку входят только собственный код и документы загрузчика:
#   bin/wmprofile, lib/libwmloader.dylib, share/wmloader/wmloader.jar(+agent)
# Компилятор WrkMine и его stdlib НЕ поставляются: это предусловие машины, проверяемое
# загрузчиком на старте (wrkmine --version + WRKMINE_STDLIB). См. README.

include(GNUInstallDirs)

install(FILES LICENSE NOTICE AI-NOTICE.md llms.txt README.md
        DESTINATION "${CMAKE_INSTALL_DOCDIR}")

if(TARGET wmloader)
  install(TARGETS wmloader LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}")
endif()

# jar-ы появляются только после сборки цели wmloader_jar, поэтому на этапе configure
# их может ещё не быть: ставим OPTIONAL и не завязываемся на EXISTS.
install(FILES "${WMLOADER_JAVA_JAR}"
              "${CMAKE_BINARY_DIR}/java/wmloader-agent.jar"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/wmloader" OPTIONAL)

# Профили загрузчика (schema 1) — их ставит `wmprofile install` в <home>/profiles.
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/java/profiles/"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/wmloader/profiles"
        FILES_MATCHING PATTERN "*.json")

# Пакет моста org.wmloader.api (собирается tools/build-api.sh компилятором из тега).
install(DIRECTORY "${CMAKE_BINARY_DIR}/api/org.wmloader.api/"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/wmloader/api/org.wmloader.api"
        OPTIONAL)

# Пример мода — полезен рядом с дистрибутивом: показывает, как выглядит настоящий мод.
install(DIRECTORY examples/mod DESTINATION "${CMAKE_INSTALL_DATADIR}/wmloader/examples")
install(FILES examples/README.md DESTINATION "${CMAKE_INSTALL_DATADIR}/wmloader/examples")
