set(LIB "${CMAKE_CURRENT_LIST_DIR}/../../lib")
idf_build_get_property(chip IDF_TARGET)
if(chip STREQUAL "esp32c3")  # the simulated chip
  set(HARDWARE virtual.cpp)
  set(LIST_ADDRESS "http://127.0.0.1:8099/list.json")  # so that tests never need the internet
  set(NEEDS esp_eth)
else()
  set(HARDWARE panel.cpp wifi.cpp)
  set(NEEDS esp_wifi esp_driver_spi esp_driver_gpio esp_driver_ledc)
endif()
idf_component_register(
  SRCS main.cpp about.cpp web.cpp change.cpp saved.cpp screen.cpp ${HARDWARE} "${LIB}/ms_core/src/joining.cpp" "${LIB}/ms_core/src/text.cpp"
  INCLUDE_DIRS "." "${LIB}/ms_core/src"
  REQUIRES ${NEEDS} esp_app_format bootloader_support spi_flash mbedtls esp_http_server esp_netif esp_event nvs_flash app_update esp_timer lwip)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++17 -Wall -Wextra -Wno-missing-field-initializers -Wno-parentheses)
target_compile_definitions(${COMPONENT_LIB} PRIVATE "LIST_ADDRESS=\"${LIST_ADDRESS}\"")
if(REHEARSAL)
  target_compile_definitions(${COMPONENT_LIB} PRIVATE REHEARSAL=1)
endif()
if(chip STREQUAL "esp32c3")
  target_compile_definitions(${COMPONENT_LIB} PRIVATE VIRTUAL=1)
  target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=adc_hal_self_calibration")
endif()
