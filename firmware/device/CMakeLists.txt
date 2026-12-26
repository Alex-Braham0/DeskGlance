cmake_minimum_required(VERSION 3.16.0)
# Which look to build in, set for each version in platformio.ini. Each is firmware/lib/ms_<design>, and named in src/design.h
set(DESIGNS glass desktop)
if(NOT DESIGN IN_LIST DESIGNS)
  message(FATAL_ERROR "Unknown design \"${DESIGN}\". Choose one of: ${DESIGNS}")
endif()
set(LIBRARIES "${CMAKE_CURRENT_LIST_DIR}/../libraries")
if(NOT EXISTS "${LIBRARIES}/espressif__mdns" OR NOT EXISTS "${LIBRARIES}/ArduinoJson")
  message(FATAL_ERROR "Two libraries are missing. Fetch them once, from the project folder: .venv/Scripts/python firmware/tools/get_libraries.py")
endif()
list(APPEND EXTRA_COMPONENT_DIRS "${LIBRARIES}/espressif__mdns")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_BINARY_DIR}/dependencies.lock")  # differs per chip
idf_build_set_property(COMPILE_DEFINITIONS "MBEDTLS_USER_CONFIG_FILE=\"${CMAKE_CURRENT_LIST_DIR}/crypto_smaller.h\"" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Oz" APPEND)  # smaller still than -Os. The design's drawing file has its own setting
set(PROJECT_VER "0.1.0")  # shown on the Wi-Fi and updates page. Change it for every release
if(TRIAL)
  string(APPEND PROJECT_VER "-trial")  # site/make.py refuses to publish it
endif()
project(deskglance)
