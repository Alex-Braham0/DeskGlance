#pragma once
// How the chip is doing, for the screen's own page. There is no cable to ask it any other way. Only for the chip, not the PC.
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <cstdint>
#include <cstdio>
#include <string>

namespace ms::health {

inline const char* lastStart() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "switched on";
    case ESP_RST_SW: return "restarted on purpose";
    case ESP_RST_PANIC: return "crashed";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "got stuck";
    case ESP_RST_BROWNOUT: return "power dipped";
    default: return "unknown";
  }
}

// Memory in bytes. "piece" is the largest single one, as memory can be free but in bits too small to use.
inline std::string json(const std::string& more = "") {
  char s[176];
  snprintf(s, sizeof s, "{\"up\":%u,\"start\":\"%s\",\"free\":%u,\"lowest\":%u,\"piece\":%u", unsigned(esp_timer_get_time() / 1000000), lastStart(),
           unsigned(esp_get_free_heap_size()), unsigned(esp_get_minimum_free_heap_size()), unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
  return s + more + "}";
}

}  // namespace ms::health
