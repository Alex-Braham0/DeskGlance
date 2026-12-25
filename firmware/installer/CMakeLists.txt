cmake_minimum_required(VERSION 3.16.0)

# Where the page finds the list of versions. Files are found relative to it. It is built in for good: once an installer is
# published, never change this, the account's name or the repository's. The simulated builds use a local test server (src/CMakeLists.txt).
set(LIST_ADDRESS "https://alex-braham0.github.io/DeskGlance/list.json")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_BINARY_DIR}/dependencies.lock")
idf_build_set_property(COMPILE_DEFINITIONS "MBEDTLS_USER_CONFIG_FILE=\"${CMAKE_CURRENT_LIST_DIR}/../device/crypto_smaller.h\"" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Oz" APPEND)
set(PROJECT_VER "1")
project(deskglance-installer)
