set(LIB "${CMAKE_CURRENT_LIST_DIR}/../../lib")
set(LOOK "${LIB}/ms_${DESIGN}/src")
file(GLOB SHARED "${LIB}/ms_core/src/*.cpp" "${LIB}/ms_claude/src/*.cpp" "${LOOK}/*.cpp")
idf_build_get_property(chip IDF_TARGET)
if(chip STREQUAL "esp32c3")  # the simulated clock
  set(HARDWARE virtual.cpp)
  set(NEEDS esp_eth)
else()
  set(HARDWARE panel.cpp wifi.cpp)
  set(NEEDS esp_wifi esp_driver_spi esp_driver_gpio esp_driver_ledc)
endif()
if(TRIAL)
  list(APPEND HARDWARE "${CMAKE_CURRENT_LIST_DIR}/../../installer/src/saved.cpp")  # reads the factory's Wi-Fi details, changing nothing
endif()
idf_component_register(
  SRCS main.cpp about.cpp plain.cpp web.cpp update.cpp ${HARDWARE} ${SHARED}
  INCLUDE_DIRS "." "${LIB}/ms_core/src" "${LIB}/ms_claude/src" "${LOOK}" "${CMAKE_CURRENT_LIST_DIR}/../../libraries/ArduinoJson"
  REQUIRES ${NEEDS} esp_app_format bootloader_support esp_http_server esp_netif esp_event nvs_flash app_update esp_timer lwip espressif__mdns)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++17 -Wall -Wextra -Wno-missing-field-initializers -Wno-parentheses)
target_compile_definitions(${COMPONENT_LIB} PRIVATE ARDUINOJSON_USE_DOUBLE=0 ARDUINOJSON_ENABLE_STD_STRING=1 DESIGN_${DESIGN}=1)
if(chip STREQUAL "esp32c3")
  target_compile_definitions(${COMPONENT_LIB} PRIVATE VIRTUAL_CLOCK=1)
  target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=adc_hal_self_calibration")
endif()
if(TRIAL)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE TRIAL=1)
endif()
set_source_files_properties("${LOOK}/${DESIGN}_draw.cpp" PROPERTIES COMPILE_OPTIONS "-O2;-mno-save-restore;-fno-tree-loop-distribute-patterns")  # the drawing needs speed more than size
